// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

import std;
import nom.core;
import nom.simulator;

using namespace std::chrono_literals;
using nom::sim::event_scheduler;
using slot_id = event_scheduler::slot_id;
using time_point = nom::clock::time_point;

constexpr auto start = time_point{100us};
constexpr auto no_deadline = time_point::max();

TEST_CASE("The event scheduler requires a nonzero start time and never moves backwards")
{
    event_scheduler scheduler;
    CHECK(scheduler.current_time() == time_point{});
    CHECK(scheduler.next_due_time() == no_deadline);
    CHECK_FALSE(scheduler.update_time(time_point{-1us}));
    CHECK_THROWS_AS(scheduler.update_time(time_point{}), std::runtime_error);
    CHECK_THROWS_AS(scheduler.update_time(start), std::runtime_error);
    CHECK_THROWS_AS(scheduler.set_start_time(time_point{}), std::runtime_error);

    scheduler.set_start_time(start);
    CHECK_THROWS_AS(scheduler.set_start_time(start + 1us), std::runtime_error);
    CHECK_FALSE(scheduler.update_time(start - 1us));
    CHECK(scheduler.current_time() == start);
    CHECK_FALSE(scheduler.update_time(start));
    CHECK_FALSE(scheduler.update_time(start + 1us));
    CHECK(scheduler.current_time() == start + 1us);
}

TEST_CASE("Startup rejects negative timestamps and the maximum time point")
{
    event_scheduler scheduler;
    REQUIRE_THROWS_AS(scheduler.set_start_time(time_point{-1us}), std::runtime_error);
    REQUIRE_THROWS_AS(scheduler.set_start_time(time_point::max()), std::runtime_error);
    CHECK(scheduler.current_time() == time_point{});
    scheduler.set_start_time(start);
    CHECK(scheduler.current_time() == start);
}

TEST_CASE("Startup resolves relative delays and preserves future absolute deadlines")
{
    event_scheduler scheduler;
    const auto relative = scheduler.create_event();
    const auto absolute = scheduler.create_event();
    std::vector<time_point> times;
    const auto record = [&] { times.push_back(scheduler.current_time()); };
    scheduler.set_callback(relative, record);
    scheduler.set_callback(absolute, record);
    REQUIRE(scheduler.arm_after(relative, 5us) == time_point{});
    CHECK(scheduler.get_event(relative).due_time == time_point{-5us});
    REQUIRE(scheduler.arm_at(absolute, start + 2us) == start + 2us);
    CHECK(scheduler.get_event(absolute).due_time == start + 2us);
    CHECK(scheduler.get_event(absolute).is_armed());
    CHECK(scheduler.next_due_time() == no_deadline);
    CHECK_THROWS_AS(scheduler.update_time(start), std::runtime_error);

    scheduler.set_start_time(start);
    CHECK(scheduler.get_event(relative).due_time == start + 5us);
    CHECK(scheduler.get_event(absolute).due_time == start + 2us);
    CHECK(scheduler.next_due_time() == start + 2us);

    CHECK_FALSE(scheduler.update_time(start + 2us));
    CHECK(times.empty());
    REQUIRE(scheduler.update_time(start + 6us));
    CHECK(times == std::vector<time_point>{start + 2us});
    CHECK_FALSE(scheduler.get_event(absolute).is_armed());
    CHECK(scheduler.get_event(relative).is_armed());
    CHECK(scheduler.current_time() == start + 2us);
    CHECK(scheduler.next_due_time() == start + 5us);
    REQUIRE(scheduler.update_time(start + 6us));
    CHECK(times == std::vector<time_point>{start + 2us, start + 5us});
    CHECK_FALSE(scheduler.update_time(start + 6us));
    CHECK(scheduler.current_time() == start + 6us);
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Startup uses only the latest deadline of each armed event and clamps overdue events")
{
    event_scheduler scheduler;
    const auto overdue = scheduler.create_event();
    const auto removed = scheduler.create_event();
    const auto early = scheduler.create_event();
    const auto later = scheduler.create_event();
    std::string order;
    scheduler.set_callback(overdue, [&] { order += 'A'; });
    scheduler.set_callback(early, [&] { order += 'B'; });
    scheduler.set_callback(later, [&] { order += 'C'; });

    scheduler.arm_after(overdue, 5us);
    REQUIRE(scheduler.arm_at(overdue, start - 1us) == start - 1us);
    scheduler.arm_at(removed, start);
    REQUIRE(scheduler.delete_event(removed));
    REQUIRE(scheduler.arm_at(early, time_point{-2us}) == time_point{});
    scheduler.arm_at(later, start + 6us);
    scheduler.arm_after(later, 3us);

    scheduler.set_start_time(start);
    CHECK(scheduler.get_event(overdue).due_time == start);
    CHECK(scheduler.get_event(early).due_time == start);
    REQUIRE(scheduler.next_due_time() == start);
    REQUIRE(scheduler.update_time(start + 4us));
    REQUIRE(scheduler.next_due_time() == start);
    REQUIRE(scheduler.update_time(start + 4us));
    REQUIRE(scheduler.next_due_time() == start + 3us);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(order == "ABC");
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("An overdue event fires at the current simulation time before later deadlines")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto later = scheduler.create_event();
    const auto overdue = scheduler.create_event();
    time_point fired_at{};
    scheduler.set_callback(overdue, [&] { fired_at = scheduler.current_time(); });
    scheduler.arm_after(later, 10us);
    const auto now = start + 5us;
    REQUIRE_FALSE(scheduler.update_time(now));

    REQUIRE(scheduler.arm_at(overdue, start + 1us) == now);
    CHECK(scheduler.next_due_time() == now);
    REQUIRE(scheduler.update_time(now + 1us));
    CHECK(fired_at == now);
    CHECK(scheduler.current_time() == now);
    CHECK(scheduler.next_due_time() == start + 10us);
}

TEST_CASE("Rearming a parked event replaces its delay and fires only once")
{
    event_scheduler scheduler;
    const auto id = scheduler.create_event();
    CHECK_FALSE(scheduler.get_event(id).is_armed());
    unsigned calls{};
    scheduler.set_callback(id, [&] { ++calls; });
    REQUIRE(scheduler.arm_after(id, 0us) == time_point{});
    CHECK(scheduler.get_event(id).is_armed());
    REQUIRE(scheduler.arm_after(id, 2us) == time_point{});
    CHECK_THROWS_AS(scheduler.arm_after(id, -1us), std::runtime_error);
    CHECK(scheduler.get_event(id).due_time == time_point{-2us});
    REQUIRE(scheduler.arm_after(id, 0us) == time_point{});
    CHECK(scheduler.get_event(id).due_time == time_point{});
    scheduler.set_start_time(start);
    CHECK(scheduler.next_due_time() == start);
    CHECK_FALSE(scheduler.update_time(start));
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(calls == 1);
    CHECK(scheduler.current_time() == start);
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Rearming an event moves its deadline before or after a peer")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto peer = scheduler.create_event();
    std::string order;
    scheduler.set_callback(id, [&] { order += 'A'; });
    scheduler.set_callback(peer, [&] { order += 'P'; });
    scheduler.arm_after(peer, 4us);
    scheduler.arm_at(id, start + 5us);
    REQUIRE(scheduler.arm_after(id, 1us) == start + 1us);
    CHECK(scheduler.get_event(id).due_time == start + 1us);
    CHECK(scheduler.next_due_time() == start + 1us);
    CHECK_THROWS_AS(scheduler.arm_after(id, -1us), std::runtime_error);
    CHECK_THROWS_AS(scheduler.arm_at(id, no_deadline), std::runtime_error);
    CHECK(scheduler.next_due_time() == start + 1us);
    REQUIRE(scheduler.arm_at(id, start + 8us) == start + 8us);
    CHECK(scheduler.get_event(id).due_time == start + 8us);
    CHECK(scheduler.next_due_time() == start + 4us);
    REQUIRE(scheduler.update_time(start + 9us));
    REQUIRE(scheduler.next_due_time() == start + 8us);
    REQUIRE(scheduler.update_time(start + 9us));
    CHECK(order == "PA");
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Cancellation keeps the event and its callback available for subsequent arms")
{
    event_scheduler scheduler;
    const auto id = scheduler.create_event();
    unsigned calls{};
    scheduler.set_callback(id, [&] { ++calls; });
    CHECK_FALSE(scheduler.cancel(id));
    scheduler.arm_after(id, 1us);
    REQUIRE(scheduler.cancel(id));
    scheduler.set_start_time(start);
    CHECK(scheduler.next_due_time() == no_deadline);
    scheduler.arm_after(id, 5us);
    CHECK_FALSE(scheduler.update_time(start + 5us));
    REQUIRE(scheduler.cancel(id));
    CHECK_FALSE(scheduler.cancel(id));
    CHECK(scheduler.get_event(id).is_allocated());
    CHECK_FALSE(scheduler.get_event(id).is_armed());
    CHECK_FALSE(scheduler.update_time(start + 6us));
    CHECK(calls == 0);
    REQUIRE(scheduler.arm_after(id, 1us) == start + 7us);
    REQUIRE(scheduler.update_time(start + 8us));
    CHECK(calls == 1);
    CHECK(scheduler.get_event(id).is_allocated());
    CHECK_FALSE(scheduler.get_event(id).is_armed());
}

TEST_CASE("Scheduler size counts allocated events across cancellation, deletion and slot reuse")
{
    std::size_t size_on_release{};
    event_scheduler scheduler;
    CHECK(scheduler.size() == 0);
    CHECK_FALSE(scheduler.delete_event(0));
    CHECK(scheduler.size() == 0);

    const auto first = scheduler.create_event();
    std::ignore = scheduler.create_event();
    scheduler.arm_after(first, 1us);
    REQUIRE(scheduler.cancel(first));
    CHECK(scheduler.size() == 2);

    const auto on_release = [&](void*) { size_on_release = scheduler.size(); };
    scheduler.set_callback(first, [guard = std::shared_ptr<void>(nullptr, on_release)] {});
    REQUIRE(scheduler.delete_event(first));
    CHECK(size_on_release == 1);
    CHECK_FALSE(scheduler.delete_event(first));
    CHECK(scheduler.size() == 1);
    CHECK(scheduler.create_event() != first);
    CHECK(scheduler.size() == 2);
}

TEST_CASE("A stale ID cannot access or modify a replacement before or after startup")
{
    event_scheduler scheduler;
    const auto reject = [&](event_scheduler::event_id id)
    {
        CHECK_THROWS_AS(scheduler.get_event(id), std::runtime_error);
        CHECK_THROWS_AS(scheduler.set_callback(id, [] {}), std::runtime_error);
        CHECK_THROWS_AS(scheduler.arm_at(id, start), std::runtime_error);
        CHECK_THROWS_AS(scheduler.arm_after(id, 1us), std::runtime_error);
        CHECK_FALSE(scheduler.cancel(id));
        CHECK_FALSE(scheduler.delete_event(id));
    };

    const auto old = scheduler.create_event();
    const auto peer = scheduler.create_event();
    REQUIRE((old >> 16) != 0);
    CHECK((peer >> 16) == (old >> 16) + 1);
    REQUIRE(scheduler.delete_event(old));
    reject(0);
    reject(old);

    const auto replacement = scheduler.create_event();
    REQUIRE(static_cast<slot_id>(replacement) == static_cast<slot_id>(old));
    REQUIRE((replacement >> 16) == (peer >> 16) + 1);
    CHECK(scheduler.get_event(replacement).id == replacement);
    unsigned calls{};
    scheduler.set_callback(replacement, [&] { ++calls; });
    scheduler.arm_after(replacement, 3us);
    reject(old);
    scheduler.set_start_time(start);
    reject(old);
    CHECK(scheduler.size() == 2);
    REQUIRE(scheduler.next_due_time() == start + 3us);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(calls == 1);
}

TEST_CASE("Deleting an armed middle event preserves other IDs and deadlines")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto first = scheduler.create_event();
    const auto middle = scheduler.create_event();
    const auto last = scheduler.create_event();
    std::string order;
    scheduler.set_callback(first, [&] { order += 'A'; });
    scheduler.set_callback(middle, [&] { order += 'B'; });
    scheduler.set_callback(last, [&] { order += 'C'; });
    scheduler.arm_after(first, 3us);
    scheduler.arm_after(middle, 1us);
    scheduler.arm_after(last, 2us);
    REQUIRE(scheduler.delete_event(middle));
    CHECK_FALSE(scheduler.delete_event(middle));
    CHECK_FALSE(scheduler.cancel(middle));
    CHECK(scheduler.next_due_time() == start + 2us);

    CHECK_THROWS_AS(scheduler.get_event(middle), std::runtime_error);
    const auto extra = scheduler.create_event();
    CHECK(extra != middle);
    CHECK(static_cast<slot_id>(extra) == static_cast<slot_id>(middle));
    CHECK(scheduler.get_event(extra).is_allocated());
    CHECK_FALSE(scheduler.get_event(extra).fn);
    CHECK_FALSE(scheduler.get_event(extra).is_armed());
    CHECK(scheduler.get_event(first).due_time == start + 3us);
    CHECK(scheduler.get_event(last).due_time == start + 2us);
    REQUIRE(scheduler.update_time(start + 4us));
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(order == "CA");
    CHECK(scheduler.next_due_time() == no_deadline);
    CHECK(scheduler.delete_event(extra));
}

TEST_CASE("Equal deadlines fire in ascending order of slot ID after reuse and rearming")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto removed = scheduler.create_event();
    const auto b = scheduler.create_event();
    const auto c = scheduler.create_event();
    REQUIRE(scheduler.delete_event(removed));
    const auto a = scheduler.create_event();
    REQUIRE(a > c);
    std::string order;
    scheduler.set_callback(a, [&] { order += 'A'; });
    scheduler.set_callback(b, [&] { order += 'B'; });
    scheduler.set_callback(c, [&] { order += 'C'; });
    scheduler.arm_after(a, 1s);
    scheduler.arm_at(c, start + 1s);
    scheduler.arm_after(b, 1s);
    REQUIRE(scheduler.cancel(a));
    scheduler.arm_after(a, 1s);
    REQUIRE(scheduler.arm_at(a, start + 1s) == start + 1s);

    CHECK_FALSE(scheduler.update_time(start + 1s));
    CHECK(order.empty());
    REQUIRE(scheduler.update_time(start + 2s));
    CHECK(order == "A");
    CHECK(scheduler.next_due_time() == start + 1s);
    REQUIRE(scheduler.update_time(start + 2s));
    CHECK(order == "AB");
    REQUIRE(scheduler.update_time(start + 2s));
    CHECK(order == "ABC");
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("A callback can rearm itself and postpone a peer due at the same time")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto pulse = scheduler.create_event();
    const auto peer = scheduler.create_event();
    std::vector<time_point> times;
    scheduler.set_callback(pulse,
                           [&]
                           {
                               times.push_back(scheduler.current_time());
                               if (times.size() == 1)
                               {
                                   scheduler.arm_after(peer, 3us);
                                   scheduler.arm_after(pulse, 2us);
                               }
                           });
    scheduler.set_callback(peer, [&] { times.push_back(scheduler.current_time()); });
    scheduler.arm_after(pulse, 5us);
    scheduler.arm_after(peer, 5us);
    REQUIRE(scheduler.update_time(start + 9us));
    REQUIRE(scheduler.next_due_time() == start + 7us);
    REQUIRE(scheduler.update_time(start + 9us));
    REQUIRE(scheduler.next_due_time() == start + 8us);
    REQUIRE(scheduler.update_time(start + 9us));
    CHECK(times == std::vector<time_point>{start + 5us, start + 7us, start + 8us});
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("A missing callback consumes its deadline and leaves the next event runnable")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto failed = scheduler.create_event();
    const auto next = scheduler.create_event();
    time_point fired_at{};
    scheduler.set_callback(next, [&] { fired_at = scheduler.current_time(); });
    scheduler.arm_after(failed, 1us);
    scheduler.arm_after(next, 3us);
    CHECK_THROWS_MATCHES(scheduler.update_time(start + 4us),
                         std::runtime_error,
                         Catch::Matchers::Message("Event " + std::to_string(failed) + " has no callback"));
    CHECK(scheduler.current_time() == start + 1us);
    CHECK(scheduler.next_due_time() == start + 3us);

    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(fired_at == start + 3us);
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Overflow at initialization leaves all parked delays unchanged for retry")
{
    event_scheduler scheduler;
    const auto first = scheduler.create_event();
    const auto last = scheduler.create_event();
    std::string order;
    scheduler.set_callback(first, [&] { order += 'A'; });
    scheduler.set_callback(last, [&] { order += 'B'; });
    scheduler.arm_after(first, 1us);
    scheduler.arm_after(last, 5us);
    CHECK_THROWS_AS(scheduler.update_time(start), std::runtime_error);
    CHECK_THROWS_AS(scheduler.set_start_time(no_deadline - 4us), std::runtime_error);
    CHECK(scheduler.current_time() == time_point{});
    CHECK(scheduler.next_due_time() == no_deadline);
    CHECK(scheduler.get_event(first).due_time == time_point{-1us});
    CHECK(scheduler.get_event(last).due_time == time_point{-5us});

    scheduler.set_start_time(start);
    REQUIRE(scheduler.next_due_time() == start + 1us);
    REQUIRE(scheduler.update_time(start + 6us));
    REQUIRE(scheduler.next_due_time() == start + 5us);
    REQUIRE(scheduler.update_time(start + 6us));
    CHECK(order == "AB");
    CHECK_FALSE(scheduler.update_time(start + 6us));
}

TEST_CASE("The no-deadline sentinel cannot be armed or reached by overflowing a delay")
{
    event_scheduler scheduler;
    const auto id = scheduler.create_event();
    scheduler.arm_after(id, 2us);
    CHECK_THROWS_AS(scheduler.arm_at(id, no_deadline), std::runtime_error);
    CHECK_THROWS_AS(scheduler.set_start_time(no_deadline - 2us), std::runtime_error);
    REQUIRE(scheduler.cancel(id));
    scheduler.arm_at(id, no_deadline - 1us);
    scheduler.set_start_time(no_deadline - 2us);
    CHECK(scheduler.next_due_time() == no_deadline - 1us);
    CHECK_THROWS_AS(scheduler.arm_at(id, no_deadline), std::runtime_error);
    CHECK_THROWS_AS(scheduler.arm_after(id, 2us), std::runtime_error);
    CHECK_THROWS_AS(scheduler.arm_after(id, 3us), std::runtime_error);
    scheduler.set_callback(id, [] {});
    REQUIRE(scheduler.arm_after(id, 1us) == no_deadline - 1us);
    REQUIRE(scheduler.update_time(no_deadline));
    CHECK(scheduler.current_time() == no_deadline - 1us);
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Filling the event slots during a callback preserves its mutable state across rearms")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    unsigned observed{};
    scheduler.set_callback(id,
                           [&, count = 0u]() mutable
                           {
                               if (++count == 1)
                               {
                                   for (std::size_t i = 1; i < event_scheduler::max_events; ++i)
                                       std::ignore = scheduler.create_event();
                                   scheduler.arm_after(id, 1us);
                                   return;
                               }
                               observed = count;
                           });
    scheduler.arm_after(id, 1us);
    REQUIRE(scheduler.update_time(start + 3us));
    REQUIRE(scheduler.next_due_time() == start + 2us);
    REQUIRE(scheduler.update_time(start + 3us));
    CHECK(observed == 2);
}

TEST_CASE("A mutable capture keeps its address across dispatch and exception recovery")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    std::array<std::uintptr_t, 3> addresses{};
    scheduler.set_callback(id,
                           [&, count = 0u]() mutable
                           {
                               addresses.at(count) = reinterpret_cast<std::uintptr_t>(&count);
                               if (++count == 2)
                                   throw std::logic_error("second call");
                           });

    // Vary the call depth so stack reuse is less likely to hide a relocated capture.
    const auto dispatch = [&] { return scheduler.update_time(start + 4us); };
    scheduler.arm_after(id, 1us);
    REQUIRE(dispatch());
    scheduler.arm_after(id, 1us);
    CHECK_THROWS_AS(scheduler.update_time(start + 4us), std::logic_error);
    scheduler.arm_after(id, 1us);
    REQUIRE(dispatch());
    CHECK(addresses[0] == addresses[1]);
    CHECK(addresses[1] == addresses[2]);
}

TEST_CASE("A callback may replace itself or delete its event without restoring the old callback")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    std::string order;
    const auto replacement = [&]
    {
        order += 'B';
        REQUIRE(scheduler.delete_event(id));
        const auto next = scheduler.create_event();
        scheduler.arm_after(next, 1us);
    };
    scheduler.set_callback(id,
                           [&]
                           {
                               order += 'A';
                               scheduler.set_callback(id, replacement);
                               scheduler.arm_after(id, 1us);
                           });
    scheduler.arm_after(id, 1us);
    REQUIRE(scheduler.update_time(start + 4us));
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(order == "AB");
    CHECK_THROWS_AS(scheduler.update_time(start + 4us), std::runtime_error);
    CHECK(order == "AB");
}

TEST_CASE("Exhausting the slot space cannot overwrite a live event")
{
    event_scheduler scheduler;
    constexpr auto max_slot_id = event_scheduler::max_events - 1;
    constexpr auto invalid = std::numeric_limits<event_scheduler::event_id>::max();
    CHECK_FALSE(scheduler.delete_event(invalid));
    CHECK_FALSE(scheduler.cancel(invalid));
    CHECK_THROWS_AS(scheduler.set_callback(invalid, [] {}), std::runtime_error);
    const auto first = scheduler.create_event();
    const auto second = scheduler.create_event();
    for (unsigned i = 2; i < max_slot_id; ++i)
        std::ignore = scheduler.create_event();
    const auto last = scheduler.create_event();
    CHECK(static_cast<slot_id>(last) == max_slot_id);
    CHECK_THROWS_AS(scheduler.create_event(), std::runtime_error);
    CHECK(scheduler.size() == max_slot_id + 1u);
    REQUIRE(scheduler.delete_event(last));
    REQUIRE(scheduler.delete_event(second));
    CHECK_THROWS_AS(scheduler.arm_after(last, 1us), std::runtime_error);
    const auto lowest = scheduler.create_event();
    const auto reused = scheduler.create_event();
    CHECK(static_cast<slot_id>(lowest) == 1);
    CHECK(static_cast<slot_id>(reused) == max_slot_id);
    CHECK(reused != last);
    CHECK_THROWS_AS(scheduler.create_event(), std::runtime_error);
    CHECK(scheduler.delete_event(first));
    scheduler.arm_after(reused, 1us);
    scheduler.set_start_time(start);
    REQUIRE(scheduler.next_due_time() == start + 1us);
    CHECK_FALSE(scheduler.cancel(last));
    CHECK(scheduler.cancel(reused));
}

TEST_CASE("Recursive dispatch is rejected and preserves the rearmed event")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    unsigned calls{};
    scheduler.set_callback(id,
                           [&]
                           {
                               if (++calls == 1)
                               {
                                   scheduler.arm_after(id, 2us);
                                   CHECK_THROWS_AS(scheduler.update_time(start + 4us), std::runtime_error);
                               }
                           });
    scheduler.arm_after(id, 1us);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(scheduler.current_time() == start + 1us);
    REQUIRE(scheduler.next_due_time() == start + 3us);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(calls == 2);
}
