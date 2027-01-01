// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <json_config/nlohmann_json.h>

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;

namespace
{
    using namespace nom;
    using namespace std::chrono_literals;

    struct captures
    {
        std::filesystem::path folder =
            std::filesystem::temp_directory_path() / std::format("nom_delayed_feeds_{}", clock::ts());

        captures()
        {
            REQUIRE(std::filesystem::create_directory(folder));
            std::filesystem::create_directory(folder / "meta");
            std::ofstream(folder / "meta/index.json")
                << R"({"files":[{"symbol":"BTC-USDT","path":"okx.dat"},{"symbol":"BTC-USD","path":"coinbase.dat"}]})";
        }

        ~captures()
        {
            std::error_code error;
            std::filesystem::remove_all(folder, error);
        }
    };

    template <typename Traits> struct delivery_probe
    {
        struct context_mixin
        {
            std::vector<std::pair<inst_id, clock::time_point>> deliveries;
            clock::time_point before_flush{};
        };

        void on_response(const event::trade&)
        {
            auto& ctx = nom::ctx(this);
            // The next exchange advances time before publishing its own instrument.
            CHECK(ctx.feed_instrument() == ctx.current_instrument());
            CHECK(ctx.feed_recv_ts() == ctx.current_time());
            ctx.deliveries.emplace_back(ctx.current_instrument()->id, ctx.current_time());
        }

        void on_response(const event::finish_ob_update&)
        {
            auto& ctx = nom::ctx(this);
            ctx.deliveries.emplace_back(ctx.current_instrument()->id, ctx.current_time());
        }

        void on_response(const event::sim::feed_finished& finish)
        {
            auto& ctx = nom::ctx(this);
            ctx.before_flush = ctx.current_time();
            CHECK(ctx.deliveries.size() == 1);
            relay<Traits>::pass_response(this, finish);
        }
    };

    struct replay : assembly<replay,
                             config_owner,
                             sim::time_service,
                             instrument_store,
                             delivery_probe,
                             sim::ob_builder,
                             sim::feed_delay_channel,
                             sim::feed_handler>
    {
        struct config
        {
            cfg_vector<instrument> instruments{{{}, symbol{"okx_spot.BTC-USDT"}, {0.1}, {1e-8}, {1e-5}},
                                               {{}, symbol{"coinbase_spot.BTC-USD"}, {0.01}, {1e-8}, {1e-8}}};
            sim::feed_handler_config sim_feed_handler;

            std::expected<void, std::string> validate() const
            {
                return sim_feed_handler.validate(instruments);
            }
        };

        struct custom_traits : event_suppressors, sim::feed_handler_traits, ob::builder_traits
        {
            using supported_feeds = nom::sim::supported_feeds<exchange::okx_spot, exchange::coinbase_spot>;
            static constexpr bool emit_ob_level_updates = true;
            using suppressed_requests = type_list<event::app_start, event::app_stop>;
            using suppressed_responses = type_list<event::ticker>;
        };
    };
} // namespace

TEST_CASE_METHOD(captures, "An exchange update releases an earlier trade and replay completion drains the last book")
{
    init_logger(main_logger);
    replay::config config;
    auto& feeds = config.sim_feed_handler.feeds;
    feeds[exchange::okx_spot].config = {{"okx_spot.BTC-USDT", folder.string()}};
    feeds[exchange::coinbase_spot].config = {{"coinbase_spot.BTC-USD", folder.string()}};
    std::ofstream(folder / "okx.dat")
        << R"(7200012000 {"arg":{"channel":"trades"},"data":[{"ts":"7200010","tradeId":"a","side":"buy","px":"3","sz":"1"}]})"
        << '\n';

    const clock::time_point start{2h};
    auto exchange_time = start + 14ms;
    SECTION("The snapshot carries its exchange time")
    {
        std::ofstream(folder / "coinbase.dat")
            << R"(7200016000 {"type":"snapshot","time":"1970-01-01T02:00:00.014000Z","bids":[["3","1"]],"asks":[]})"
            << '\n';
    }
    SECTION("A snapshot without an exchange time uses its receive time")
    {
        exchange_time = start + 16ms;
        std::ofstream(folder / "coinbase.dat")
            << R"(7200016000 {"type":"snapshot","bids":[["3","1"]],"asks":[]})" << '\n';
    }

    relay<replay> app(config);
    app.request(event::app_start{});
    app.ctx().run_feeder();
    app.request(event::app_stop{});

    const auto& ctx = app.ctx();
    CHECK(ctx.before_flush == exchange_time);
    CHECK(ctx.deliveries == std::vector{std::pair{inst_id{0}, start + 12ms}, std::pair{inst_id{1}, start + 16ms}});
    CHECK(ctx.get_sim_ob(inst_id{1}).bids.size() == 1);
}
