// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <json_config/config.h>

#include "../feed_handler_fixture.h"

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;
import nom.sim_feed_handler;
import nom.simulator;

namespace
{
    using namespace nom;

    // A parent can provide registration without a file reader or a particular router type.
    template <typename Traits> struct registration_probe
    {
        struct context_mixin
        {
            std::map<exchange, std::function<void(instrument_ptr, const event::market_data&)>> routes;
            std::vector<std::tuple<inst_id, inst_id, clock::time_point, clock::time_point>> deliveries;

            void register_feed(exchange target, const auto& deliver)
            {
                auto& log = nom::ctx<Traits>(this).cfg().log;
                if (log.fail_on == target)
                    throw std::runtime_error("registration failed");
                log.initialized.push_back(target);
                routes.emplace(target, deliver);
            }
        };

        void on_response(const event::trade&)
        {
            auto& ctx = nom::ctx(this);
            ctx.deliveries.emplace_back(
                ctx.feed_instrument()->id, ctx.current_instrument()->id, ctx.feed_recv_ts(), ctx.current_time());
        }

        void on_response(const auto&)
        {
        }
    };

    struct sim_probe_app : assembly<sim_probe_app,
                                    config_owner,
                                    instrument_store,
                                    registration_probe,
                                    sim::time_service,
                                    sim::feed_delay_channel,
                                    feed_handler>
    {
        using config = probe_config;

        struct custom_traits : event_suppressors, feed_handler_traits
        {
            using supported_feeds =
                sim_supported_feeds<exchange::okx_spot, exchange::okx_perp, exchange::coinbase_spot>;
            using suppressed_requests = type_list<event::app_start, event::app_stop>;
        };
    };

    TEST_CASE("Simulated children register once with the parent during construction")
    {
        init_logger(main_logger);
        feed_log log;
        sim_probe_app::config config{{}, log};
        config.feed_handler.feeds[exchange::okx_spot] = {};
        config.feed_handler.feeds[exchange::okx_perp] = {};

        SECTION("starting the same assembly again keeps its registrations")
        {
            relay<sim_probe_app> app(config);
            CHECK(log.initialized == std::vector{exchange::okx_spot, exchange::okx_perp});
            app.request(event::app_start{});
            app.request(event::app_stop{});
            app.request(event::app_start{});
            CHECK(log.initialized == std::vector{exchange::okx_spot, exchange::okx_perp});
        }
        SECTION("an invalid section identifies the exchange before registration")
        {
            config.feed_handler.feeds[exchange::okx_spot].config = 42;
            CHECK_THROWS_WITH(relay<sim_probe_app>{config},
                              Catch::Matchers::ContainsSubstring("/feed_handler/okx_spot:"));
            CHECK(log.initialized.empty());
        }
        SECTION("the second registration fails")
        {
            log.fail_on = exchange::okx_perp;
            CHECK_THROWS_WITH(relay<sim_probe_app>{config}, "registration failed");
            CHECK(log.initialized == std::vector{exchange::okx_spot});
        }
    }

    TEST_CASE("Advancing exchange time delivers pending trades before publishing the next feed context")
    {
        using namespace std::chrono_literals;
        init_logger(main_logger);
        feed_log log;
        sim_probe_app::config config{{}, log};
        config.feed_handler.feeds[exchange::okx_spot] = {};
        config.feed_handler.feeds[exchange::okx_perp] = {};
        relay<sim_probe_app> app(config);
        auto& ctx = app.ctx();
        const auto start = clock::hour_point{1h};
        app.respond(event::sim::feed_started{start});
        const auto spot = instrument_ptr{ctx.get_instrument(symbol{"okx_spot.BTC-USDT"})};
        const auto perp = instrument_ptr{ctx.get_instrument(symbol{"okx_perp.BTC-USDT-SWAP"})};

        ctx.routes.at(exchange::okx_spot)(spot, {start + 12ms, R"({"arg":{"channel":"trades"},"data":[
            {"ts":"3600010","tradeId":"a","side":"buy","px":"3","sz":"1"}]})"});
        CHECK(ctx.current_time() == start + 10ms);
        CHECK(ctx.feed_instrument() == spot);
        CHECK(ctx.feed_recv_ts() == start + 12ms);
        CHECK(ctx.deliveries.empty());

        ctx.routes.at(exchange::okx_perp)(perp, {start + 16ms, R"({"arg":{"channel":"trades"},"data":[
            {"ts":"3600014","tradeId":"b","side":"sell","px":"4","sz":"2"}]})"});
        CHECK(ctx.current_time() == start + 14ms);
        REQUIRE(ctx.deliveries.size() == 1);
        CHECK(ctx.deliveries.front() == std::tuple{spot->id, spot->id, start + 12ms, start + 12ms});
        CHECK(ctx.feed_instrument() == perp);
        CHECK(ctx.feed_recv_ts() == start + 16ms);
        CHECK(ctx.current_instrument() == spot);
        app.respond(event::sim::feed_finished{start + 16ms});
        REQUIRE(ctx.deliveries.size() == 2);
        CHECK(ctx.deliveries.back() == std::tuple{perp->id, perp->id, start + 16ms, start + 16ms});
    }

    TEST_CASE("Coinbase spot snapshots use the record's receive time only when the exchange omits its time")
    {
        using namespace std::chrono_literals;
        init_logger(main_logger);
        feed_log log;
        sim_probe_app::config config{{}, log};
        const symbol btc{"coinbase_spot.BTC-USD"};
        config.instruments[1].symbol = btc;
        config.feed_handler.feeds[exchange::coinbase_spot] = {};
        relay<sim_probe_app> app(config);
        auto& ctx = app.ctx();
        const auto start = clock::hour_point{1h};
        app.respond(event::sim::feed_started{start});
        const auto instr = instrument_ptr{ctx.get_instrument(btc)};
        const auto& receive = ctx.routes.at(exchange::coinbase_spot);

        receive(instr,
                {start + 12ms, R"({"type":"snapshot","time":"1970-01-01T01:00:00.010000Z","bids":[],"asks":[]})"});
        CHECK(ctx.current_time() == start + 10ms);
        CHECK(ctx.feed_recv_ts() == start + 12ms);

        receive(instr, {start + 16ms, R"({"type":"snapshot","bids":[],"asks":[]})"});
        CHECK(ctx.current_time() == start + 16ms);
        app.respond(event::sim::feed_finished{start + 16ms});
    }
} // namespace
