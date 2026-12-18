// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.simulator;

using namespace std::chrono_literals;
using nom::sim::event_scheduler;

constexpr auto origin = nom::clock::time_point{1'800'000'000'000'123us};
constexpr auto max_offset = std::chrono::microseconds{(1LL << 48) - 1};

TEST_CASE("The first and last timeline offsets preserve unsigned order across the full range of slot IDs")
{
    event_scheduler scheduler;
    const auto first = scheduler.create_event();
    constexpr auto max_slot_id = event_scheduler::max_events - 1;
    for (unsigned i = 1; i < max_slot_id; ++i)
        std::ignore = scheduler.create_event();
    const auto last = scheduler.create_event();
    std::string order;
    scheduler.set_callback(first, [&] { order += 'A'; });
    scheduler.set_callback(last, [&] { order += 'B'; });
    scheduler.arm_after(last, max_offset);
    scheduler.arm_after(first, 0us);
    scheduler.set_start_time(origin);

    REQUIRE(scheduler.next_due_time() == origin);
    REQUIRE(scheduler.update_time(origin + 1us));
    CHECK(order == "A");
    const auto end = origin + max_offset;
    REQUIRE(scheduler.next_due_time() == end);
    scheduler.arm_at(first, end);
    CHECK_FALSE(scheduler.update_time(end));
    REQUIRE(scheduler.update_time(end + 1us));
    CHECK(order == "AA");
    REQUIRE(scheduler.update_time(end + 1us));
    CHECK(order == "AAB");
    CHECK(scheduler.current_time() == end);
    CHECK(scheduler.next_due_time() == nom::clock::time_point::max());
}

TEST_CASE("An absolute deadline outside the timeline allows startup to be retried with a later origin")
{
    event_scheduler scheduler;
    const auto relative = scheduler.create_event();
    const auto absolute = scheduler.create_event();
    const auto due = origin + max_offset + 1us;
    std::string order;
    scheduler.set_callback(relative, [&] { order += 'R'; });
    scheduler.set_callback(absolute, [&] { order += 'A'; });
    scheduler.arm_after(relative, 2us);
    CHECK_THROWS_AS(scheduler.arm_after(relative, max_offset + 1us), std::runtime_error);
    scheduler.arm_at(absolute, due);
    CHECK_THROWS_AS(scheduler.set_start_time(origin), std::runtime_error);
    CHECK(scheduler.current_time() == nom::clock::time_point{});
    CHECK(scheduler.next_due_time() == nom::clock::time_point::max());

    scheduler.set_start_time(origin + 1us);
    REQUIRE(scheduler.next_due_time() == origin + 3us);
    REQUIRE(scheduler.update_time(due));
    CHECK(scheduler.next_due_time() == due);
    REQUIRE(scheduler.update_time(due + 1us));
    CHECK(order == "RA");
}

TEST_CASE("The timeline range stays relative to startup and failed rearms preserve the deadline")
{
    event_scheduler scheduler;
    scheduler.set_start_time(origin);
    const auto id = scheduler.create_event();
    const auto end = origin + max_offset;
    nom::clock::time_point fired_at{};
    scheduler.set_callback(id, [&] { fired_at = scheduler.current_time(); });
    REQUIRE_FALSE(scheduler.update_time(origin + 1us));
    REQUIRE(scheduler.arm_after(id, max_offset - 1us) == end);
    CHECK_THROWS_AS(scheduler.arm_after(id, max_offset), std::runtime_error);
    CHECK_THROWS_AS(scheduler.arm_at(id, end + 1us), std::runtime_error);
    CHECK(scheduler.next_due_time() == end);
    CHECK(scheduler.get_event(id).due_time == end);
    REQUIRE(scheduler.update_time(end + 1us));
    CHECK(fired_at == end);
    CHECK_FALSE(scheduler.update_time(end + 1us));
    CHECK_THROWS_AS(scheduler.arm_after(id, 0us), std::runtime_error);
    CHECK_FALSE(scheduler.get_event(id).is_armed());
    CHECK(scheduler.next_due_time() == nom::clock::time_point::max());
}

TEST_CASE("The timeline orders by deadline then slot ID after cancellations, deletions and rearming")
{
    using event_id = event_scheduler::event_id;
    struct notification
    {
        nom::clock::time_point due;
        event_id id;
        bool operator==(const notification&) const = default;
    };

    event_scheduler scheduler;
    constexpr auto start = nom::clock::time_point{100us};
    std::vector<notification> expected, actual;
    std::vector<event_id> ids;
    const auto arm = [&](event_id id, nom::clock::duration delay)
    {
        scheduler.arm_after(id, delay);
        expected.push_back({start + delay, id});
    };

    // Repeated deadlines in a different order from the slot IDs exercise both directions of heap repair.
    for (std::size_t i = 0; i < event_scheduler::max_events; ++i)
    {
        const auto id = scheduler.create_event();
        ids.push_back(id);
        scheduler.set_callback(id, [&, id] { actual.push_back({scheduler.current_time(), id}); });
        arm(id, (i * 11 % 29) * 1us);
    }
    scheduler.set_start_time(start);
    for (std::size_t i = 0; i < ids.size(); i += 3)
    {
        const auto id = ids[i];
        std::erase_if(expected, [id](const notification& item) { return item.id == id; });
        if (i % 2)
            REQUIRE(scheduler.delete_event(id));
        else
        {
            if (i % 4 == 0)
                REQUIRE(scheduler.cancel(id));
            arm(id, (i % 7) * 1us);
        }
    }

    std::ranges::sort(expected,
                      {},
                      [](const notification& item)
                      { return std::pair{item.due, static_cast<event_scheduler::slot_id>(item.id)}; });
    for (const auto& item : expected)
    {
        REQUIRE(scheduler.next_due_time() == item.due);
        CHECK(scheduler.get_event(item.id).due_time == scheduler.next_due_time());
        REQUIRE(scheduler.update_time(item.due + 1us));
        CHECK_FALSE(scheduler.get_event(item.id).is_armed());
    }
    CHECK(actual == expected);
    CHECK(scheduler.next_due_time() == nom::clock::time_point::max());
}
