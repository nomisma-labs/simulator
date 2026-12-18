// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import nom.core;
import nom.simulator;

using namespace std::chrono_literals;
using nom::sim::event_scheduler;
using slot_id = event_scheduler::slot_id;

TEST_CASE("A callback can fill every remaining slot and preserve its rearm on overflow")
{
    event_scheduler scheduler;
    const auto start = nom::clock::time_point{100us};
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto* running = &scheduler.get_event(id);
    unsigned calls{};
    const auto fill = [&]
    {
        if (++calls != 1)
            return;
        for (std::size_t i = 1; i < event_scheduler::max_events; ++i)
            std::ignore = scheduler.create_event();
        scheduler.arm_after(id, 1us);
        std::ignore = scheduler.create_event();
    };
    scheduler.set_callback(id, fill);
    scheduler.arm_after(id, 0us);
    REQUIRE_THROWS_MATCHES(scheduler.update_time(start + 2us),
                           std::runtime_error,
                           Catch::Matchers::MessageMatches(Catch::Matchers::ContainsSubstring(
                               std::to_string(event_scheduler::max_events) + " event slots")));
    CHECK(scheduler.size() == event_scheduler::max_events);
    CHECK(&scheduler.get_event(id) == running);
    REQUIRE(scheduler.next_due_time() == start + 1us);
    REQUIRE(scheduler.update_time(start + 2us));
    CHECK(calls == 2);
}

TEST_CASE("Deleting a higher slot preserves the lowest free slot and skips occupied neighbours")
{
    event_scheduler scheduler;
    const auto low = scheduler.create_event();
    const auto middle = scheduler.create_event();
    const auto high = scheduler.create_event();
    const auto last = scheduler.create_event();
    REQUIRE(scheduler.delete_event(low));
    REQUIRE(scheduler.delete_event(high));
    REQUIRE(scheduler.delete_event(last));

    CHECK(static_cast<slot_id>(scheduler.create_event()) == static_cast<slot_id>(low));
    CHECK(static_cast<slot_id>(scheduler.create_event()) == static_cast<slot_id>(high));
    CHECK(scheduler.get_event(middle).id == middle);
    CHECK(static_cast<slot_id>(scheduler.create_event()) == static_cast<slot_id>(last));
}

TEST_CASE("Interior gaps are reused in slot order even when the final slot is occupied")
{
    event_scheduler scheduler;
    std::array<event_scheduler::event_id, event_scheduler::max_events> ids;
    for (auto& id : ids)
        id = scheduler.create_event();

    const auto low = ids[1];
    const auto high = ids[ids.size() - 2];
    REQUIRE(scheduler.delete_event(low));
    REQUIRE(scheduler.delete_event(high));
    CHECK(static_cast<slot_id>(scheduler.create_event()) == static_cast<slot_id>(low));
    CHECK(static_cast<slot_id>(scheduler.create_event()) == static_cast<slot_id>(high));
    CHECK(scheduler.get_event(ids.back()).id == ids.back());
    CHECK(scheduler.size() == event_scheduler::max_events);
    CHECK_THROWS_AS(scheduler.create_event(), std::runtime_error);
}

TEST_CASE("Releasing a callback can immediately reuse the only free slot")
{
    event_scheduler scheduler;
    const auto id = scheduler.create_event();
    for (std::size_t i = 1; i < event_scheduler::max_events; ++i)
        std::ignore = scheduler.create_event();

    event_scheduler::event_id replacement{};
    std::exception_ptr error;
    const auto on_release = [&](void*) noexcept
    {
        try
        {
            replacement = scheduler.create_event();
        }
        catch (...)
        {
            error = std::current_exception();
        }
    };
    scheduler.set_callback(id, [guard = std::shared_ptr<void>(nullptr, on_release)] {});
    REQUIRE(scheduler.delete_event(id));
    if (error)
        std::rethrow_exception(error);
    CHECK(scheduler.size() == event_scheduler::max_events);
    CHECK(static_cast<slot_id>(replacement) == static_cast<slot_id>(id));
    CHECK(replacement != id);
    CHECK(scheduler.get_event(replacement).is_allocated());
    CHECK_FALSE(scheduler.delete_event(id));
}
