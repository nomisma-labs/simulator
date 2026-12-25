// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../replay_fixture.h"

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;
import nom.sim_feed_handler;

namespace
{
    using namespace nom;
    using namespace std::chrono_literals;

    template <typename Traits> struct startup_probe
    {
        struct context_mixin
        {
            std::function<void()> during_start;
        };

        void on_request(event::app_start)
        {
            if (const auto& probe = nom::ctx(this).during_start)
                probe();
        }
    };

    struct sim_replay : assembly<sim_replay, config_owner, instrument_store, observer, sim_feeder, startup_probe>
    {
        struct config : replay_settings
        {
            sim_feeder_config sim_feeder;

            std::expected<void, std::string> validate() const
            {
                return sim_feeder.validate();
            }
        };
    };

    struct capture : capture_files
    {
        sim_replay::config simulation;

        capture()
        {
            for (const auto& instr : simulation.instruments)
                simulation.sim_feeder.feeds.emplace(instr.symbol, folder.string());
        }
    };
} // namespace

TEST_CASE_METHOD(capture, "The simulation feeder delivers records only to the registered exchange")
{
    std::ofstream(folder / "btc.dat") << "42 btc\n";
    std::ofstream(folder / "eth.dat") << "43 eth\n";
    relay<sim_replay> app(simulation);
    auto& ctx = app.ctx();
    std::vector<std::string> seen;
    const auto receive = [&](instrument_ptr instr, const event::market_data& data)
    {
        ctx.records.push_back(data.recv_ts);
        seen.push_back(std::format("{} {} {}", instr->symbol.name, clock::ts(data.recv_ts), data.payload));
    };

    CHECK_THROWS_AS(ctx.register_feed(exchange::okx_spot, {}), std::invalid_argument);
    ctx.register_feed(exchange::okx_spot, receive);
    CHECK_THROWS_AS(ctx.register_feed(exchange::okx_spot, receive), std::logic_error);
    app.request(event::app_start{});
    CHECK_FALSE(ctx.start_time);
    CHECK(seen.empty());
    ctx.run_feeder();
    CHECK(ctx.start_time);
    app.request(event::app_start{});
    ctx.run_feeder();
    CHECK(seen == std::vector<std::string>{"BTC-USDT 42 btc", "ETH-USDT 43 eth"});
}

TEST_CASE_METHOD(capture, "Simulation replay stays idle until downstream startup completes")
{
    std::ofstream(folder / "btc.dat") << "42 btc\n";
    std::ofstream{folder / "eth.dat"};
    relay<sim_replay> app(simulation);
    auto& ctx = app.ctx();
    ctx.register_feed(exchange::okx_spot,
                      [&](instrument_ptr, const event::market_data& data) { ctx.records.push_back(data.recv_ts); });
    bool reached = false;
    ctx.during_start = [&]
    {
        reached = true;
        ctx.run_feeder();
        CHECK_FALSE(ctx.start_time);
        CHECK(ctx.records.empty());
    };

    app.request(event::app_start{});
    REQUIRE(reached);
    CHECK_FALSE(ctx.start_time);
    ctx.run_feeder();
    CHECK(ctx.start_time);
    CHECK(ctx.records == std::vector{clock::from_ts(42)});
    CHECK(ctx.last_recv_ts == clock::from_ts(42));
}

TEST_CASE_METHOD(capture_files, "Replay starts once after startup and cannot reenter during delivery")
{
    std::ofstream(folder / "btc.dat") << "42 first\n10042 second\n";
    sim_replay::config config;
    config.sim_feeder.feeds.emplace(config.instruments.front().symbol, folder.string());
    const bool paced = GENERATE(false, true);
    if (paced)
        config.sim_feeder.run_speed = cfg_double{1.0};

    relay<sim_replay> app(config);
    auto& ctx = app.ctx();
    ctx.run_feeder();
    REQUIRE_FALSE(ctx.start_time);
    ctx.during_start = [&ctx] { ctx.run_feeder(); };
    const auto receive = [&ctx](instrument_ptr, const event::market_data& record)
    {
        ctx.records.push_back(record.recv_ts);
        ctx.run_feeder();
    };
    CHECK_THROWS_AS(ctx.register_feed(exchange::okx_spot, {}), std::invalid_argument);
    ctx.register_feed(exchange::okx_spot, receive);
    CHECK_THROWS_AS(ctx.register_feed(exchange::okx_spot, receive), std::logic_error);

    app.request(event::app_start{});
    REQUIRE_FALSE(ctx.start_time);
    ctx.during_start = {};
    app.request(event::app_start{});
    REQUIRE_FALSE(ctx.start_time);
    ctx.run_feeder();
    app.request(event::app_start{});
    ctx.run_feeder();
    CHECK(ctx.records == std::vector{clock::from_ts(42), clock::from_ts(10042)});
    CHECK(ctx.last_recv_ts == clock::from_ts(10042));
}

TEST_CASE_METHOD(capture_files, "Interrupted startup or delivery cannot restart a simulation")
{
    std::ofstream(folder / "btc.dat") << "42 first\n43 second\n";
    sim_replay::config config;
    config.sim_feeder.feeds.emplace(config.instruments.front().symbol, folder.string());
    relay<sim_replay> app(config);
    auto& ctx = app.ctx();
    ctx.register_feed(exchange::okx_spot,
                      [&ctx](instrument_ptr, const event::market_data& record)
                      {
                          ctx.records.push_back(record.recv_ts);
                          throw std::runtime_error("delivery failed");
                      });
    SECTION("startup")
    {
        ctx.during_start = [] { throw std::runtime_error("startup failed"); };
        CHECK_THROWS_WITH(app.request(event::app_start{}), "startup failed");
        ctx.during_start = {};
        CHECK_FALSE(ctx.start_time);
    }
    SECTION("delivery")
    {
        app.request(event::app_start{});
        CHECK_THROWS_WITH(ctx.run_feeder(), "delivery failed");
        CHECK(ctx.records == std::vector{clock::from_ts(42)});
    }
    app.request(event::app_start{});
    ctx.run_feeder();
    CHECK_FALSE(ctx.last_recv_ts);
}

TEST_CASE_METHOD(capture, "Simulation startup checks registrations and reads the first record of every stream")
{
    std::ofstream(folder / "btc.dat") << "42 btc\n";
    std::ofstream(folder / "eth.dat") << "invalid timestamp\n";
    relay<sim_replay> app(simulation);
    auto& ctx = app.ctx();
    const auto receive = [](instrument_ptr, const event::market_data&) { FAIL("Unexpected delivery"); };

    SECTION("missing exchange")
    {
        ctx.register_feed(exchange::deribit_perp, receive);
        CHECK_THROWS_WITH(app.request(event::app_start{}), "No simulated feed for okx_spot");
    }
    SECTION("invalid first record in the second stream")
    {
        ctx.register_feed(exchange::okx_spot, receive);
        CHECK_THROWS_WITH(app.request(event::app_start{}), Catch::Matchers::ContainsSubstring("expected a timestamp"));
    }
    ctx.run_feeder();
    CHECK_FALSE(ctx.start_time);
}

TEST_CASE_METHOD(capture, "Simulation replay preserves ties and includes records at the cutoff")
{
    simulation.sim_feeder.stop_after = "1m";
    const auto cutoff = clock::from_ts(42) + 1min;
    relay<sim_replay> app(simulation);
    auto& ctx = app.ctx();
    std::ofstream(folder / "btc.dat") << "42 btc\n42 btc2\n"
                                      << clock::ts(cutoff) << " last\n"
                                      << clock::ts(cutoff + 1us) << " after\n";
    std::ofstream(folder / "eth.dat") << "42 eth\n48 next\n" << clock::ts(cutoff + 2us) << " after\n";
    std::vector<std::string> seen;
    ctx.register_feed(exchange::okx_spot,
                      [&](instrument_ptr, const event::market_data& data)
                      {
                          REQUIRE(ctx.start_time);
                          REQUIRE_FALSE(ctx.last_recv_ts);
                          ctx.records.push_back(data.recv_ts);
                          seen.emplace_back(data.payload);
                      });

    ctx.run_feeder();
    CHECK_FALSE(ctx.start_time);
    app.request(event::app_start{});
    CHECK_FALSE(ctx.start_time);
    CHECK(seen.empty());
    ctx.run_feeder();
    CHECK(ctx.last_recv_ts == cutoff);
    ctx.run_feeder();
    CHECK(seen == std::vector<std::string>{"btc", "btc2", "eth", "next", "last"});
}

TEST_CASE_METHOD(capture, "The earliest stream sets the simulation cutoff even when another stream opens first")
{
    const clock::time_point first{12h + 10s - 1us};
    std::ofstream(folder / "btc.dat") << clock::ts(first + 2h + 1us) << " late\n";
    std::ofstream(folder / "eth.dat") << clock::ts(first) << " first\n";
    simulation.sim_feeder.stop_after = "2h";
    relay<sim_replay> app(simulation);
    auto& ctx = app.ctx();
    ctx.register_feed(exchange::okx_spot,
                      [&](instrument_ptr, const event::market_data& data) { ctx.records.push_back(data.recv_ts); });
    app.request(event::app_start{});
    CHECK_FALSE(ctx.start_time);
    ctx.run_feeder();
    CHECK(ctx.start_time == clock::hour_point{11h});
    ctx.run_feeder();
    CHECK(ctx.records == std::vector{first});
    CHECK(ctx.last_recv_ts == first);
}

TEST_CASE_METHOD(capture, "Simulation startup fails when all configured streams are empty")
{
    std::ofstream{folder / "btc.dat"};
    std::ofstream{folder / "eth.dat"};
    simulation.sim_feeder.stop_after = "1m";
    relay<sim_replay> app(simulation);
    app.ctx().register_feed(exchange::okx_spot, [](instrument_ptr, const event::market_data&) { FAIL("Empty feed"); });
    CHECK_THROWS_WITH(app.request(event::app_start{}), "sim_feeder: all configured streams are empty");
    CHECK_FALSE(app.ctx().start_time);
    CHECK_FALSE(app.ctx().last_recv_ts);
}
