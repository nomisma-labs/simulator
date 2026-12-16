// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.simulator;

using namespace std::chrono_literals;
using nom::sim::event_scheduler;
using nom::sim::timer;

static_assert(std::is_nothrow_default_constructible_v<timer>);
static_assert(std::is_nothrow_move_constructible_v<timer>);
static_assert(std::is_nothrow_move_assignable_v<timer>);
static_assert(!std::is_copy_constructible_v<timer>);
static_assert(!std::is_copy_assignable_v<timer>);
static_assert(!std::is_constructible_v<timer, std::nullptr_t>);
static_assert(!std::is_constructible_v<timer, event_scheduler&&>);

constexpr auto start = timer::clock::time_point{100us};

TEST_CASE("A default timer is detached until it acquires an event")
{
    event_scheduler scheduler;
    timer alarm;
    CHECK_FALSE(alarm.is_attached());
    CHECK(alarm.name() == "<detached timer>");
    alarm.detach();
    CHECK_FALSE(alarm.is_attached());
    CHECK(scheduler.size() == 0);

    alarm.attach(scheduler);
    REQUIRE(alarm.is_attached());
    CHECK_FALSE(alarm.is_armed());
    CHECK(alarm.name().starts_with("timer:"));
    CHECK(scheduler.size() == 1);
}

TEST_CASE("Detaching an armed timer releases its callback and deadline before reattachment")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer alarm(scheduler, "first");
    std::optional<bool> attached_on_release;
    const auto on_release = [&](void*) { attached_on_release = alarm.is_attached(); };
    alarm.set_callback([guard = std::shared_ptr<void>(nullptr, on_release)] { FAIL("Detached timer fired"); });
    alarm.arm_after(1us);
    alarm.detach();
    REQUIRE(attached_on_release.has_value());
    CHECK_FALSE(*attached_on_release);
    CHECK_FALSE(alarm.is_attached());
    CHECK(alarm.name() == "<detached timer>");
    alarm.detach();
    CHECK(scheduler.size() == 0);
    CHECK_FALSE(scheduler.update_time(start + 2us));

    alarm.attach(scheduler, "second");
    CHECK(alarm.name() == "second");
    CHECK_FALSE(alarm.is_armed());
    alarm.arm_after(1us);
    CHECK_THROWS_AS(scheduler.update_time(start + 4us), std::runtime_error);
}

TEST_CASE("Replacing an attachment preserves the old event until the new one is ready")
{
    event_scheduler first;
    event_scheduler second;
    timer alarm(first, "first");
    alarm.arm_after(1us);

    constexpr auto capacity = std::numeric_limits<event_scheduler::slot_id>::max() + 1u;
    const auto spare = second.create_event();
    for (unsigned i = 1; i < capacity; ++i)
        second.create_event();

    CHECK_THROWS_AS(alarm.attach(second, "second"), std::runtime_error);
    CHECK(alarm.is_armed());
    CHECK(alarm.name() == "first");
    CHECK(first.size() == 1);
    CHECK(second.size() == capacity);

    REQUIRE(second.delete_event(spare));
    alarm.attach(second, "second");
    CHECK(first.size() == 0);
    CHECK(second.size() == capacity);
    CHECK(alarm.is_attached());
    CHECK_FALSE(alarm.is_armed());
    CHECK(alarm.name() == "second");
}

TEST_CASE("A simulated timer keeps its name across moves and stream insertion")
{
    event_scheduler scheduler;
    timer source(scheduler, "heartbeat"), destination(scheduler);
    timer moved(std::move(source));
    CHECK(moved.name() == "heartbeat");
    destination = std::move(moved);
    CHECK(destination.name() == "heartbeat");
    std::ostringstream out;
    out << destination << ' ' << source << ' ' << moved;
    CHECK(out.str() == "heartbeat <detached timer> <detached timer>");
}

TEST_CASE("A simulated timer owns one event and retains its callback across cancellation and expiry")
{
    event_scheduler scheduler;
    {
        timer alarm(scheduler, "alarm");
        CHECK(scheduler.size() == 1);
        CHECK_FALSE(alarm.is_armed());
        unsigned calls{};
        alarm.set_callback(
            [&]
            {
                CHECK_FALSE(alarm.is_armed());
                ++calls;
            });
        CHECK(alarm.arm_after(5us) == timer::clock::time_point{});
        REQUIRE(alarm.is_armed());
        scheduler.set_start_time(start);
        CHECK(scheduler.next_due_time() == start + 5us);
        REQUIRE(alarm.cancel());
        CHECK_FALSE(alarm.cancel());
        CHECK_FALSE(alarm.is_armed());
        CHECK(scheduler.size() == 1);

        CHECK(alarm.arm_at(start + 3us) == start + 3us);
        CHECK_FALSE(scheduler.update_time(start + 3us));
        CHECK(calls == 0);
        REQUIRE(scheduler.update_time(start + 4us));
        CHECK(calls == 1);
        CHECK(alarm.arm_after(1us) == start + 4us);
        REQUIRE(scheduler.update_time(start + 5us));
        CHECK(calls == 2);
    }
    CHECK(scheduler.size() == 0);
}

TEST_CASE("Only the last active deadline survives cancellation, rearming and destruction before startup")
{
    event_scheduler scheduler;
    timer alarm(scheduler), cancelled(scheduler);
    unsigned calls{};
    alarm.set_callback([&] { ++calls; });
    alarm.arm_at(start + 1us);
    CHECK(alarm.arm_after(4us) == timer::clock::time_point{});
    cancelled.set_callback([] { FAIL("Cancelled timer fired"); });
    cancelled.arm_after(0us);
    REQUIRE(cancelled.cancel());
    {
        timer discarded(scheduler);
        discarded.set_callback([] { FAIL("Destroyed timer fired"); });
        discarded.arm_at(start);
    }

    CHECK(scheduler.size() == 2);
    scheduler.set_start_time(start);
    CHECK_FALSE(cancelled.is_armed());
    CHECK_FALSE(scheduler.update_time(start + 4us));
    REQUIRE(scheduler.update_time(start + 5us));
    CHECK(calls == 1);
    CHECK_FALSE(scheduler.update_time(start + 5us));
}

TEST_CASE("A timer can postpone one peer and cancel another at their shared deadline")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer first(scheduler), postponed(scheduler), cancelled(scheduler);
    std::string calls;
    first.set_callback(
        [&]
        {
            calls += 'A';
            CHECK_FALSE(first.is_armed());
            CHECK(cancelled.cancel());
            CHECK(postponed.arm_after(2us) == start + 7us);
        });
    postponed.set_callback([&] { calls += 'B'; });
    cancelled.set_callback([&] { calls += 'C'; });
    cancelled.arm_after(5us);
    postponed.arm_after(5us);
    first.arm_at(start + 5us);

    REQUIRE(scheduler.update_time(start + 8us));
    CHECK(calls == "A");
    CHECK_FALSE(cancelled.is_armed());
    REQUIRE(postponed.is_armed());
    CHECK_FALSE(scheduler.update_time(start + 7us));
    REQUIRE(scheduler.update_time(start + 8us));
    CHECK(calls == "AB");
    CHECK_FALSE(scheduler.update_time(start + 8us));
}

TEST_CASE("Replacing a callback keeps the deadline and rearming replaces only the deadline")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer alarm(scheduler);
    unsigned calls{};
    auto capture = std::make_shared<int>(1);
    const std::weak_ptr<int> weak = capture;
    alarm.set_callback([capture] {});
    capture.reset();
    alarm.arm_after(5us);
    CHECK_FALSE(weak.expired());
    alarm.set_callback([&] { ++calls; });
    CHECK(weak.expired());
    CHECK(scheduler.next_due_time() == start + 5us);
    CHECK(alarm.arm_at(start - 1us) == start);
    CHECK(calls == 0);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(calls == 1);
    CHECK_FALSE(scheduler.update_time(start + 6us));
}

TEST_CASE("A callback can be installed or cleared independently of an armed deadline")
{
    event_scheduler scheduler;
    timer alarm(scheduler);
    unsigned calls{};
    alarm.arm_at(start);
    alarm.set_callback([&] { ++calls; });
    scheduler.set_start_time(start);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(calls == 1);

    alarm.arm_after(1us);
    alarm.set_callback({});
    REQUIRE(alarm.is_armed());
    CHECK_THROWS_AS(scheduler.update_time(start + 2us), std::runtime_error);
    CHECK_FALSE(alarm.is_armed());
    CHECK(calls == 1);
}

TEST_CASE("A simulated timer can rearm, replace its callback and destroy itself during dispatch")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    auto pulse = std::make_unique<timer>(scheduler);
    std::string calls;
    pulse->set_callback(
        [&]
        {
            calls += 'A';
            pulse->arm_after(1us);
            pulse->set_callback(
                [&]
                {
                    calls += 'B';
                    pulse->arm_after(1us);
                    pulse.reset();
                });
        });
    pulse->arm_after(0us);
    REQUIRE(scheduler.update_time(start + 3us));
    REQUIRE(pulse->is_armed());
    REQUIRE(scheduler.update_time(start + 3us));
    CHECK_FALSE(pulse);
    CHECK(scheduler.size() == 0);
    CHECK_FALSE(scheduler.update_time(start + 3us));
    CHECK(calls == "AB");
}

TEST_CASE("Destroying an armed timer releases its callback and suppresses delivery")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    unsigned calls{};
    std::weak_ptr<int> weak;
    {
        timer alarm(scheduler);
        auto capture = std::make_shared<int>(1);
        weak = capture;
        alarm.set_callback([&, capture] { calls += *capture; });
        alarm.arm_after(0us);
    }
    CHECK(weak.expired());
    CHECK(scheduler.size() == 0);
    CHECK_FALSE(scheduler.update_time(start + 1us));
    CHECK(calls == 0);
}

TEST_CASE("Callback captures see a detached timer with its original name during destruction")
{
    event_scheduler scheduler;
    std::optional<bool> attached_on_release;
    std::string name_on_release;
    {
        timer alarm(scheduler, "alarm");
        const auto on_release = [&](void*)
        {
            attached_on_release = alarm.is_attached();
            name_on_release = alarm.name();
        };
        alarm.set_callback([guard = std::shared_ptr<void>(nullptr, on_release)] {});
        alarm.arm_after(1us);
        REQUIRE(alarm.is_armed());
    }
    REQUIRE(attached_on_release.has_value());
    CHECK_FALSE(*attached_on_release);
    CHECK(name_on_release == "alarm");
}

TEST_CASE("Omitted and empty timer names identify the current event across reattachment")
{
    event_scheduler scheduler;
    const auto check_name = [&](timer& alarm)
    {
        constexpr std::string_view prefix{"timer:"};
        const std::string name{alarm.name()};
        REQUIRE(name.starts_with(prefix));
        const auto id = std::stoull(name.substr(prefix.size()));
        CHECK(name == "timer:" + std::to_string(id));
        alarm.arm_after(1us);
        REQUIRE(scheduler.cancel(id));
        CHECK_FALSE(alarm.is_armed());
    };

    timer first(scheduler), second(scheduler, "");
    check_name(first);
    check_name(second);
    const std::string original{first.name()};
    first.detach();
    first.attach(scheduler, "");
    check_name(first);
    CHECK(first.name() != original);
    second.attach(scheduler);
    check_name(second);
}

TEST_CASE("Moving an armed timer detaches the source and allows it to acquire an independent event")
{
    event_scheduler scheduler;
    timer source(scheduler);
    unsigned calls{};
    source.set_callback([&] { ++calls; });
    source.arm_at(start);
    timer destination(std::move(source));
    CHECK_FALSE(source.is_attached());

    source.attach(scheduler, "peer");
    source.set_callback([&] { calls += 10; });
    source.arm_after(1us);
    CHECK(scheduler.size() == 2);
    REQUIRE(destination.is_armed());
    scheduler.set_start_time(start);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(calls == 1);
    REQUIRE(scheduler.update_time(start + 2us));
    CHECK(calls == 11);
}

TEST_CASE("Move assignment releases the destination event and transfers the source scheduler")
{
    event_scheduler first;
    event_scheduler second;
    first.set_start_time(start);
    second.set_start_time(start);
    timer source(first), destination(second);
    std::string calls;
    source.set_callback([&] { calls += 'A'; });
    destination.set_callback([&] { calls += 'B'; });
    source.arm_after(1us);
    destination.arm_after(0us);
    destination = std::move(source);
    CHECK_FALSE(source.is_attached());
    CHECK(second.size() == 0);
    CHECK_FALSE(second.update_time(start + 2us));
    auto* alias = &destination;
    destination = std::move(*alias);
    REQUIRE(destination.is_armed());
    REQUIRE(first.update_time(start + 2us));
    CHECK(calls == "A");
    source = std::move(destination);
    source.arm_after(1us);
    REQUIRE(source.cancel());
    CHECK(first.size() == 1);
}

TEST_CASE("Move assignment between timers on one scheduler keeps only the source callback and deadline")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer source(scheduler), destination(scheduler);
    std::string calls;
    source.set_callback([&] { calls += 'A'; });
    destination.set_callback([&] { calls += 'B'; });
    source.arm_after(3us);
    destination.arm_after(1us);

    destination = std::move(source);
    CHECK(scheduler.size() == 1);
    CHECK_FALSE(source.is_attached());
    REQUIRE(destination.is_armed());
    CHECK_FALSE(scheduler.update_time(start + 3us));
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(calls == "A");
    CHECK_FALSE(destination.is_armed());
}

TEST_CASE("Releasing the old callback during move assignment can cancel the incoming wait")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    bool cancelled{};
    timer source(scheduler), destination(scheduler);
    const auto on_release = [&](void*) { cancelled = destination.cancel(); };
    destination.set_callback([guard = std::shared_ptr<void>(nullptr, on_release)] {});
    source.set_callback([] { FAIL("Cancelled wait fired"); });
    source.arm_after(1us);

    destination = std::move(source);
    CHECK(cancelled);
    CHECK_FALSE(destination.is_armed());
    CHECK_FALSE(scheduler.update_time(start + 2us));
}

TEST_CASE("Assigning a moved-from timer releases the destination wait")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer source(scheduler);
    source.set_callback([] { FAIL("Released wait fired"); });
    source.arm_after(0us);
    timer destination(std::move(source));
    REQUIRE(destination.is_armed());

    destination = std::move(source);
    CHECK(scheduler.size() == 0);
    CHECK_FALSE(destination.is_attached());
    CHECK_FALSE(scheduler.update_time(start + 1us));
}

TEST_CASE("Moving a timer inside its callback preserves the rearm and mutable callback state")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    std::optional<timer> source(std::in_place, scheduler), destination;
    unsigned observed{};
    source->set_callback(
        [&, count = 0u]() mutable
        {
            observed = ++count;
            if (count == 1)
            {
                REQUIRE(source.has_value());
                source->arm_after(2us);
                destination.emplace(std::move(*source));
                source.reset();
            }
        });
    source->arm_after(1us);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(observed == 1);
    REQUIRE(destination.has_value());
    REQUIRE(destination->is_armed());
    CHECK(scheduler.size() == 1);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(scheduler.current_time() == start + 3us);
    CHECK(observed == 2);
    CHECK_FALSE(destination->is_armed());
}

TEST_CASE("Detaching and reattaching during dispatch discards the rearm and keeps the new callback")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer alarm(scheduler);
    std::string calls;
    alarm.set_callback(
        [&]
        {
            calls += 'A';
            alarm.arm_after(1us);
            alarm.detach();
            alarm.attach(scheduler);
            alarm.set_callback([&] { calls += 'B'; });
            alarm.arm_after(3us);
        });
    alarm.arm_at(start);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(scheduler.size() == 1);
    CHECK_FALSE(scheduler.update_time(start + 3us));
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(calls == "AB");
    CHECK_FALSE(scheduler.update_time(start + 4us));
}

TEST_CASE("A callback exception preserves an explicit rearm and the callback's mutable state")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer alarm(scheduler);
    unsigned observed{};
    alarm.set_callback(
        [&, count = 0u]() mutable
        {
            observed = ++count;
            if (count == 1)
            {
                alarm.arm_after(2us);
                throw std::logic_error("timer callback");
            }
        });
    alarm.arm_after(1us);
    CHECK_THROWS_AS(scheduler.update_time(start + 4us), std::logic_error);
    CHECK(observed == 1);
    REQUIRE(alarm.is_armed());
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(scheduler.current_time() == start + 3us);
    CHECK(observed == 2);
    CHECK_FALSE(alarm.is_armed());
}

TEST_CASE("Invalid deadlines preserve the current wait and callback exceptions propagate")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    timer alarm(scheduler);
    alarm.set_callback([] { throw std::logic_error("timer callback"); });
    alarm.arm_after(2us);
    CHECK_THROWS_AS(alarm.arm_after(-1us), std::runtime_error);
    CHECK_THROWS_AS(alarm.arm_after(timer::clock::duration::max()), std::runtime_error);
    CHECK_THROWS_AS(alarm.arm_after(timer::clock::time_point::max() - start), std::runtime_error);
    CHECK_THROWS_AS(alarm.arm_at(timer::clock::time_point::max()), std::runtime_error);
    REQUIRE(alarm.is_armed());
    CHECK(scheduler.next_due_time() == start + 2us);
    CHECK_THROWS_AS(scheduler.update_time(start + 3us), std::logic_error);
    CHECK_FALSE(alarm.is_armed());
}
