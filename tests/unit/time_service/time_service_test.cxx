// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.simulator;

using namespace std::chrono_literals;
using time_point = nom::clock::time_point;

namespace
{
    struct feed_update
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
    };

    struct simulation : nom::assembly<simulation, nom::sim::time_service, observer, nom::sim::orig_time_catcher>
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

    constexpr auto start = time_point{100us};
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

TEST_CASE("Relative timers follow the feed clock even when no timer has fired")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    static_assert(std::same_as<decltype(ctx.create_timer()), nom::sim::timer>);
    CHECK(ctx.current_time() == time_point{});
    ctx.update_time(start);
    ctx.update_time(time_point{200us});
    REQUIRE(ctx.current_time() == time_point{200us});

    auto alarm = ctx.create_timer("alarm");
    CHECK(alarm.name() == "alarm");
    time_point fired_at{};
    alarm.set_callback([&] { fired_at = ctx.current_time(); });
    REQUIRE(alarm.arm_after(5us) == time_point{205us});
    ctx.update_time(time_point{201us});
    CHECK(fired_at == time_point{});
    ctx.update_time(time_point{210us});
    CHECK(fired_at == time_point{205us});
    CHECK(ctx.current_time() == time_point{210us});
    CHECK(alarm.arm_after(1us) == time_point{211us});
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

    ctx.update_time(start);
    CHECK(times.empty());
    ctx.update_time(start + 10us);
    CHECK(times == std::vector<time_point>{start + 1us, start + 3us, start + 5us});
    CHECK(ctx.current_time() == start + 10us);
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
    alarm.arm_after(5us);
    CHECK_THROWS_AS(ctx.update_time(time_point::max() - 5us), std::runtime_error);
    CHECK(ctx.current_time() == time_point{});
    REQUIRE(alarm.is_armed());
    ctx.update_time(start);
    ctx.update_time(start + 6us);
    CHECK(fired_at == start + 5us);
}

TEST_CASE("A callback failure stops the advance at its deadline and leaves later timers runnable")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    ctx.update_time(start);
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
    app.ctx().update_time(start);
    bool fired{};
    auto alarm = app.ctx().create_timer();
    alarm.set_callback([&] { fired = true; });
    alarm.arm_after(1us);
    other.ctx().update_time(start);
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
        app.ctx().update_time(start);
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
    ctx.update_time(start);
    ctx.update_time(start + 3us);
    CHECK(fired_at == start + 2us);
}
