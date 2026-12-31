// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include "../replay_fixture.h"

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.sim_feed_handler;
import nom.simulator;

namespace
{
    using namespace nom;
    using namespace std::chrono_literals;

    template <typename Traits> struct book_probe
    {
        struct context_mixin
        {
            std::vector<std::pair<inst_id, clock::time_point>> deliveries;
            bool interrupt_delivery{};
        };

        void on_response(const event::finish_ob_update&)
        {
            auto& ctx = nom::ctx(this);
            CHECK(ctx.feed_instrument() == ctx.current_instrument());
            CHECK(ctx.feed_recv_ts() == ctx.current_time());
            CHECK(ctx.curr_native_ob() == ctx.curr_sim_ob());
            ctx.deliveries.emplace_back(ctx.current_instrument()->id, ctx.current_time());
            ctx.run_feeder();
            if (ctx.interrupt_delivery)
                throw std::runtime_error("delivery failed");
        }
    };

    struct replay : assembly<replay,
                             config_owner,
                             sim::time_service,
                             instrument_store,
                             book_probe,
                             ob::sim_ob_builder,
                             sim::feed_delay_channel,
                             sim_feed_handler>
    {
        struct config : replay_settings
        {
            sim_feed_handler_config sim_feed_handler;

            std::expected<void, std::string> validate() const
            {
                return sim_feed_handler.validate(instruments);
            }
        };

        struct custom_traits : event_suppressors, ob::builder_traits
        {
            static constexpr bool emit_ob_level_updates = true;
            using suppressed_requests = type_list<event::app_start, event::app_stop>;
            using suppressed_responses = type_list<event::trade, event::ticker>;
        };
    };

    template <typename Context>
    concept feed_registry = requires(Context& ctx) { ctx.register_feed(exchange::okx_spot, {}); };
    static_assert(!feed_registry<relay<replay>::context>);
} // namespace

TEST_CASE_METHOD(capture_files, "The next symbol advances time before replacing the previous feed context")
{
    init_logger(main_logger);
    replay::config config;
    for (const auto& instr : config.instruments)
        config.sim_feed_handler.feeds[instr.symbol.exchange].emplace(instr.symbol, folder.string());

    const clock::time_point first{2h + 12ms}, second{2h + 16ms};
    std::ofstream(folder / "btc.dat")
        << clock::ts(first)
        << R"( {"arg":{"channel":"books"},"action":"snapshot","data":[{"ts":"7200010","bids":[["3","1"]],"asks":[]}]})"
        << '\n';
    std::ofstream(folder / "eth.dat")
        << clock::ts(second)
        << R"( {"arg":{"channel":"books"},"action":"snapshot","data":[{"ts":"7200014","bids":[],"asks":[["5","2"]]}]})"
        << '\n';

    relay<replay> app(config);
    auto& ctx = app.ctx();
    ctx.run_feeder();
    app.request(event::app_start{});
    CHECK(ctx.deliveries.empty());

    constexpr inst_id btc{0}, eth{1};
    SECTION("running the feeder from a book delivery does not reenter replay")
    {
        ctx.run_feeder();
        ctx.run_feeder();
        app.request(event::app_stop{});

        CHECK(ctx.deliveries == std::vector{std::pair{btc, first}, std::pair{eth, second}});
        CHECK(ctx.get_native_ob(btc).bids.size() == 1);
        CHECK(ctx.get_native_ob(eth).asks.size() == 1);
    }
    SECTION("an interrupted delivery cannot restart the replay")
    {
        ctx.interrupt_delivery = true;
        CHECK_THROWS_WITH(ctx.run_feeder(), "delivery failed");
        ctx.interrupt_delivery = false;
        app.request(event::app_start{});
        ctx.run_feeder();
        CHECK(ctx.deliveries == std::vector{std::pair{btc, first}});
    }
}

TEST_CASE("Simulated subscriptions must belong to their exchange and match a configured instrument")
{
    replay::config config;
    auto& feeds = config.sim_feed_handler.feeds;
    const auto& btc = config.instruments.front().symbol;
    feeds[exchange::okx_spot].emplace(btc, "capture");
    REQUIRE(config.validate());

    SECTION("a known symbol under another exchange")
    {
        feeds[exchange::okx_perp].emplace(btc, "capture");
        CHECK_FALSE(config.validate());
    }
    SECTION("an unknown instrument under the right exchange")
    {
        feeds[exchange::okx_spot].emplace(symbol{"okx_spot.UNKNOWN"}, "capture");
        CHECK_FALSE(config.validate());
    }
}
