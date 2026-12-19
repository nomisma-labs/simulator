// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.feed_handler;
import nom.simulator;

using namespace std::chrono_literals;
using nom::event::sim::feed_finished;
using nom::event::sim::feed_started;
using time_point = nom::clock::time_point;

namespace
{
    struct feed_update : nom::distinct_event_tag
    {
    };

    struct feed_fragment
    {
    };

    struct row
    {
        time_point orig_ts;
    };

    template <typename Traits> struct observer
    {
        struct context_mixin
        {
            row& feed_data() noexcept
            {
                return current;
            }

            row current;
            std::vector<time_point> times;
        };

        void on_response(const feed_update&)
        {
            auto& ctx = nom::ctx(this);
            ctx.times.push_back(ctx.current_time());
        }

        void on_response(const feed_fragment&)
        {
            auto& ctx = nom::ctx(this);
            ctx.times.push_back(ctx.current_time());
        }
    };

    struct simulation : nom::assembly<simulation, nom::sim::time_service, observer, nom::sim::time_originator>
    {
    };

    template <typename Traits> struct timer_node
    {
        explicit timer_node(const nom::sim::timer::callback& fn) : alarm(nom::ctx(this).create_timer("alarm"))
        {
            alarm.set_callback(fn);
            alarm.arm_after(1us);
        }

        nom::sim::timer alarm;
    };

    struct timed_simulation : nom::assembly<timed_simulation, nom::sim::time_service, timer_node>
    {
    };

    constexpr auto start = nom::clock::hour_point{1h};
} // namespace

TEST_CASE("The time service generates distinct names for timers with omitted or empty names")
{
    nom::relay<simulation> app;
    auto first = app.ctx().create_timer();
    auto second = app.ctx().create_timer("");
    CHECK(first.name().starts_with("timer:"));
    CHECK(second.name().starts_with("timer:"));
    CHECK(first.name() != second.name());
}

TEST_CASE("Only feed_started initializes the clock and a duplicate leaves pending timers intact")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    auto alarm = ctx.create_timer();
    time_point fired_at{};
    alarm.set_callback([&] { fired_at = ctx.current_time(); });
    alarm.arm_after(5us);

    CHECK_THROWS_AS(ctx.update_time(start), std::runtime_error);
    CHECK(ctx.current_time() == time_point{});
    app.respond(feed_started{start});
    CHECK(ctx.current_time() == start);
    ctx.update_time(start + 2us);
    CHECK_THROWS_AS(app.respond(feed_started{start + 1h}), std::runtime_error);
    CHECK(ctx.current_time() == start + 2us);
    ctx.update_time(start);
    CHECK(ctx.current_time() == start + 2us);
    CHECK(fired_at == time_point{});
    REQUIRE(alarm.is_armed());
    ctx.update_time(start + 6us);
    CHECK(fired_at == start + 5us);
}

TEST_CASE("Relative timers follow the feed clock even when no timer has fired")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    static_assert(std::same_as<decltype(ctx.create_timer()), nom::sim::timer>);
    CHECK(ctx.current_time() == time_point{});
    app.respond(feed_started{start});
    const auto now = start + 100us;
    ctx.update_time(now);
    REQUIRE(ctx.current_time() == now);

    auto alarm = ctx.create_timer("alarm");
    CHECK(alarm.name() == "alarm");
    time_point fired_at{};
    alarm.set_callback([&] { fired_at = ctx.current_time(); });
    REQUIRE(alarm.arm_after(5us) == now + 5us);
    ctx.update_time(now + 1us);
    CHECK(fired_at == time_point{});
    ctx.update_time(now + 10us);
    CHECK(fired_at == now + 5us);
    CHECK(ctx.current_time() == now + 10us);
    CHECK(alarm.arm_after(1us) == now + 11us);
}

TEST_CASE("The time service runs all earlier timers at their deadlines, including a self-rearm")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    auto pulse = ctx.create_timer("pulse");
    auto alarm = ctx.create_timer();
    std::vector<time_point> times;
    pulse.set_callback(
        [&]
        {
            times.push_back(ctx.current_time());
            if (times.size() == 1)
                pulse.arm_after(4us);
        });
    alarm.set_callback([&] { times.push_back(ctx.current_time()); });
    pulse.arm_after(1us);
    alarm.arm_at(start + 3us);

    app.respond(feed_started{start});
    CHECK(times.empty());
    ctx.update_time(start + 10us);
    CHECK(times == std::vector<time_point>{start + 1us, start + 3us, start + 5us});
    CHECK(ctx.current_time() == start + 10us);
}

TEST_CASE("feed_finished runs timers through the final receive time and leaves later timers armed")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    app.respond(feed_started{start});
    auto alarm = ctx.create_timer();
    auto later = ctx.create_timer();
    std::vector<time_point> times;
    alarm.set_callback(
        [&]
        {
            times.push_back(ctx.current_time());
            if (times.size() == 1)
                alarm.arm_after(2us);
            else if (times.size() == 2)
                alarm.arm_after(0us);
        });
    alarm.arm_after(3us);
    later.arm_after(6us);
    app.respond(feed_finished{start + 5us});
    CHECK(times == std::vector<time_point>{start + 3us, start + 5us, start + 5us});
    CHECK(ctx.current_time() == start + 6us);
    CHECK(later.is_armed());
}

TEST_CASE("feed_finished advances one tick past the final receive time even without timers")
{
    nom::relay<simulation> app;
    app.respond(feed_started{start});
    app.respond(feed_finished{start + 7us});
    CHECK(app.ctx().current_time() == start + 8us);
}

TEST_CASE("feed_finished cannot overflow the clock at the maximum timestamp")
{
    nom::relay<simulation> app;
    app.respond(feed_started{start});
    app.respond(feed_finished{time_point::max()});
    CHECK(app.ctx().current_time() == time_point::max());
}

TEST_CASE("Only tagged feed notifications advance the clock")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    app.respond(feed_started{start});
    ctx.feed_data().orig_ts = start + 1us;
    app.respond(feed_update{});
    ctx.feed_data().orig_ts = start + 2us;
    app.respond(feed_fragment{});
    app.respond(feed_update{});
    CHECK(ctx.times == std::vector<time_point>{start + 1us, start + 1us, start + 2us});
}

TEST_CASE("Feed rows at the deadline and late rows pass through before the timer fires")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    const auto send_row = [&](time_point ts)
    {
        ctx.feed_data().orig_ts = ts;
        app.respond(feed_update{});
    };
    auto alarm = ctx.create_timer();
    const auto due = start + 5us;
    time_point fired_at{};
    alarm.set_callback(
        [&]
        {
            fired_at = ctx.current_time();
            CHECK(ctx.times == std::vector<time_point>{start, due, due, due});
        });
    alarm.arm_after(5us);

    app.respond(feed_started{start});
    send_row(start);
    send_row(due);
    send_row(due);
    send_row(start + 2us);
    CHECK(ctx.current_time() == due);
    CHECK(ctx.feed_data().orig_ts == start + 2us);
    CHECK(alarm.is_armed());
    CHECK(fired_at == time_point{});

    send_row(due + 1us);
    CHECK(fired_at == due);
    CHECK(ctx.times == std::vector<time_point>{start, due, due, due, due + 1us});
}

TEST_CASE("A failed start leaves the clock unset and the pending timer available for retry")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    auto alarm = ctx.create_timer();
    time_point fired_at{};
    alarm.set_callback([&] { fired_at = ctx.current_time(); });
    alarm.arm_after(1h);
    CHECK_THROWS_AS(app.respond(feed_started{nom::clock::hour_start(time_point::max())}), std::runtime_error);
    CHECK(ctx.current_time() == time_point{});
    REQUIRE(alarm.is_armed());
    app.respond(feed_started{start});
    ctx.update_time(start + 1h + 1us);
    CHECK(fired_at == start + 1h);
}

TEST_CASE("A callback failure stops the advance at its deadline and leaves later timers runnable")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    app.respond(feed_started{start});
    auto first = ctx.create_timer();
    auto second = ctx.create_timer();
    time_point fired_at{};
    first.set_callback([] { throw std::logic_error("timer callback"); });
    second.set_callback([&] { fired_at = ctx.current_time(); });
    first.arm_after(1us);
    second.arm_after(2us);

    CHECK_THROWS_AS(ctx.update_time(start + 3us), std::logic_error);
    CHECK(ctx.current_time() == start + 1us);
    CHECK_FALSE(first.is_armed());
    CHECK(second.is_armed());
    ctx.update_time(start + 3us);
    CHECK(fired_at == start + 2us);
    CHECK(ctx.current_time() == start + 3us);
}

TEST_CASE("Advancing one simulation leaves the other simulation's clock and timers unchanged")
{
    nom::relay<simulation> app;
    nom::relay<simulation> other;
    app.respond(feed_started{start});
    bool fired{};
    auto alarm = app.ctx().create_timer();
    alarm.set_callback([&] { fired = true; });
    alarm.arm_after(1us);
    other.respond(feed_started{start});
    other.ctx().update_time(start + 2us);
    CHECK(app.ctx().current_time() == start);
    CHECK(alarm.is_armed());
    CHECK_FALSE(fired);
    app.ctx().update_time(start + 2us);
    CHECK(fired);
}

TEST_CASE("A node can arm a timer during construction and release it during relay teardown")
{
    bool released{};
    const auto on_release = [&](void*) { released = true; };
    {
        nom::relay<timed_simulation> app([guard = std::shared_ptr<void>(nullptr, on_release)]
                                         { FAIL("Timer fired during teardown"); });
        app.respond(feed_started{start});
        app.ctx().update_time(start + 1us);
        CHECK_FALSE(released);
    }
    CHECK(released);
}

TEST_CASE("A timer detached before relay teardown can be reused with another simulation")
{
    nom::relay<simulation> second;
    nom::sim::timer alarm;
    {
        nom::relay<simulation> first;
        alarm = first.ctx().create_timer("first");
        alarm.set_callback([] { FAIL("The first simulation's timer fired"); });
        alarm.arm_after(1us);
        alarm.detach();
    }
    CHECK_FALSE(alarm.is_attached());

    auto& ctx = second.ctx();
    alarm = ctx.create_timer("second");
    REQUIRE(alarm.is_attached());
    CHECK(alarm.name() == "second");
    time_point fired_at{};
    alarm.set_callback([&] { fired_at = ctx.current_time(); });
    alarm.arm_after(2us);
    second.respond(feed_started{start});
    ctx.update_time(start + 3us);
    CHECK(fired_at == start + 2us);
}
