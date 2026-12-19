// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

import std;
import nom.core;
import nom.simulator;

using namespace std::chrono_literals;
using nom::sim::event_scheduler;
using time_point = nom::clock::time_point;

constexpr auto start = time_point{100us};
constexpr auto no_deadline = time_point::max();

TEST_CASE("A callback can immediately replace itself and change its deadline")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    std::string calls;
    const auto first = [&]
    {
        calls += 'A';
        CHECK_FALSE(scheduler.cancel(id));
        scheduler.set_callback(id, [&] { calls += 'B'; });
        scheduler.arm_after(id, 5us);
        scheduler.arm_at(id, start + 8us);
        REQUIRE(scheduler.cancel(id));
        CHECK_FALSE(scheduler.cancel(id));
        scheduler.arm_after(id, 0us);
        scheduler.set_callback(id, [&] { calls += 'C'; });
        CHECK(scheduler.arm_at(id, start + 4us) == start + 4us);
        CHECK_THROWS_AS(scheduler.arm_after(id, -1us), std::runtime_error);
        CHECK(scheduler.next_due_time() == start + 4us);
    };
    scheduler.set_callback(id, first);
    scheduler.arm_after(id, 1us);
    REQUIRE(scheduler.update_time(start + 5us));

    REQUIRE(scheduler.next_due_time() == start + 4us);
    REQUIRE(scheduler.update_time(start + 5us));
    CHECK(scheduler.current_time() == start + 4us);
    CHECK(calls == "AC");
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Cancelling a rearm leaves the callback cleared")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto clear = [&]
    {
        scheduler.arm_after(id, 2us);
        scheduler.set_callback(id, [] {});
        scheduler.set_callback(id, {});
        REQUIRE(scheduler.cancel(id));
        CHECK_THROWS_AS(scheduler.update_time(start + 1us), std::runtime_error);
        CHECK(scheduler.next_due_time() == no_deadline);
    };
    scheduler.set_callback(id, clear);
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(scheduler.next_due_time() == no_deadline);
    scheduler.arm_after(id, 1us);
    CHECK_THROWS_AS(scheduler.update_time(start + 2us), std::runtime_error);
    CHECK(scheduler.current_time() == start + 1us);
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Rearming an event without a callback leaves peer callbacks unaffected")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto peer = scheduler.create_event();
    unsigned peer_calls{};
    const auto clear = [&]
    {
        scheduler.set_callback(id, {});
        scheduler.arm_after(id, 2us);
    };
    scheduler.set_callback(id, clear);
    scheduler.set_callback(peer, [&] { ++peer_calls; });
    scheduler.arm_after(id, 0us);
    scheduler.arm_after(peer, 1us);

    REQUIRE(scheduler.update_time(start + 3us));
    CHECK(peer_calls == 0);
    REQUIRE(scheduler.update_time(start + 3us));
    CHECK(peer_calls == 1);
    REQUIRE(scheduler.next_due_time() == start + 2us);
    CHECK_THROWS_AS(scheduler.update_time(start + 3us), std::runtime_error);
    scheduler.arm_after(peer, 1us);
    REQUIRE(scheduler.update_time(start + 4us));
    CHECK(peer_calls == 2);
}

TEST_CASE("A replacement persists across dispatches after cancelling a self-rearm")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    std::string calls;
    const auto replacement = [&]
    {
        calls += 'B';
        scheduler.arm_after(id, 1us);
        scheduler.arm_after(id, 2us);
        CHECK(scheduler.cancel(id));
        CHECK_FALSE(scheduler.cancel(id));
    };
    scheduler.set_callback(id,
                           [&]
                           {
                               calls += 'A';
                               scheduler.set_callback(id, [] {});
                               scheduler.set_callback(id, replacement);
                               CHECK_FALSE(scheduler.cancel(id));
                           });
    for (int i = 0; i < 3; ++i)
    {
        scheduler.arm_after(id, 0us);
        REQUIRE(scheduler.update_time(start + 1us));
        CHECK_FALSE(scheduler.get_event(id).is_armed());
        CHECK(scheduler.next_due_time() == no_deadline);
    }
    CHECK(calls == "ABB");
}

TEST_CASE("Copying a callback cannot overwrite a new event in the same slot")
{
    struct replace_on_copy
    {
        explicit replace_on_copy(event_scheduler::callback action) : replace(std::move(action))
        {
        }
        replace_on_copy(replace_on_copy&&) = default;
        replace_on_copy(const replace_on_copy& other) : replace(other.replace)
        {
            replace();
        }

        void operator()() const
        {
            FAIL("The stale callback ran");
        }

        event_scheduler::callback replace;
    };

    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    event_scheduler::event_id replacement{};
    bool fired{};
    const auto replace = [&]
    {
        scheduler.delete_event(id);
        replacement = scheduler.create_event();
        scheduler.set_callback(replacement, [&] { fired = true; });
        scheduler.arm_after(replacement, 1us);
    };
    const event_scheduler::callback fn = replace_on_copy{replace};

    CHECK_THROWS_AS(scheduler.set_callback(0, fn), std::runtime_error);
    CHECK(replacement == 0);
    CHECK_THROWS_AS(scheduler.set_callback(id, fn), std::runtime_error);
    REQUIRE(replacement != id);
    REQUIRE(static_cast<event_scheduler::slot_id>(replacement) == static_cast<event_scheduler::slot_id>(id));
    REQUIRE(scheduler.update_time(start + 2us));
    CHECK(fired);
}

TEST_CASE("Releasing a superseded callback can delete the running event")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    bool deleted{};
    const auto replace = [&]
    {
        const auto on_release = [&](void*) { deleted = scheduler.delete_event(id); };
        scheduler.set_callback(id, [guard = std::shared_ptr<void>(nullptr, on_release)] {});
        scheduler.set_callback(id, [] {});
        CHECK(deleted);
        CHECK_THROWS_AS(scheduler.get_event(id), std::runtime_error);
        CHECK_FALSE(scheduler.delete_event(id));
    };
    scheduler.set_callback(id, replace);
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK_THROWS_AS(scheduler.get_event(id), std::runtime_error);
}

TEST_CASE("Releasing the original callback can cancel its rearm")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    bool cancelled{};
    const auto on_release = [&](void*) { cancelled = scheduler.cancel(id); };
    scheduler.set_callback(id,
                           [&, guard = std::shared_ptr<void>(nullptr, on_release)]
                           {
                               scheduler.arm_after(id, 1us);
                               scheduler.set_callback(id, [] {});
                           });
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 2us));
    CHECK(cancelled);
    CHECK_FALSE(scheduler.get_event(id).is_armed());
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Releasing the original callback cannot recursively dispatch its replacement")
{
    bool rejected{};
    unsigned calls{};
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto on_release = [&](void*)
    {
        try
        {
            scheduler.update_time(start + 2us);
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
    };
    scheduler.set_callback(id,
                           [&, guard = std::shared_ptr<void>(nullptr, on_release)]
                           {
                               scheduler.set_callback(id, [&] { ++calls; });
                               scheduler.arm_after(id, 1us);
                           });
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(rejected);
    CHECK(calls == 0);
    REQUIRE(scheduler.next_due_time() == start + 1us);
    REQUIRE(scheduler.update_time(start + 2us));
    CHECK(calls == 1);
}

TEST_CASE("Self-deletion allows immediate slot reuse but cannot dispatch the new event recursively")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    unsigned calls{};
    std::weak_ptr<int> discarded;
    const auto remove = [&]
    {
        auto capture = std::make_shared<int>(10);
        discarded = capture;
        scheduler.set_callback(id, [&, capture] { calls += *capture; });
        scheduler.arm_after(id, 1us);
        REQUIRE(scheduler.delete_event(id));
        CHECK_FALSE(scheduler.delete_event(id));
        CHECK_FALSE(scheduler.cancel(id));
        CHECK_THROWS_AS(scheduler.set_callback(id, [] {}), std::runtime_error);
        CHECK_THROWS_AS(scheduler.arm_after(id, 2us), std::runtime_error);
        CHECK_THROWS_AS(scheduler.arm_at(id, start), std::runtime_error);
        CHECK_THROWS_AS(scheduler.get_event(id), std::runtime_error);

        const auto other = scheduler.create_event();
        REQUIRE(other != id);
        REQUIRE(static_cast<event_scheduler::slot_id>(other) == static_cast<event_scheduler::slot_id>(id));
        scheduler.set_callback(other, [&] { ++calls; });
        scheduler.arm_after(other, 5us);
        CHECK_FALSE(scheduler.cancel(id));
        CHECK_FALSE(scheduler.delete_event(id));
        CHECK_THROWS_AS(scheduler.update_time(start + 6us), std::runtime_error);
        CHECK(scheduler.next_due_time() == start + 5us);
    };
    scheduler.set_callback(id, remove);
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 6us));

    CHECK(discarded.expired());
    CHECK_THROWS_AS(scheduler.get_event(id), std::runtime_error);
    CHECK(scheduler.size() == 1);
    REQUIRE(scheduler.next_due_time() == start + 5us);
    REQUIRE(scheduler.update_time(start + 6us));
    CHECK(calls == 1);
    CHECK(scheduler.next_due_time() == no_deadline);
}

TEST_CASE("Callback replacement and rearming survive a full timeline")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    unsigned calls{};
    const auto grow = [&]
    {
        scheduler.arm_after(id, 0us);
        scheduler.set_callback(id, [&] { ++calls; });
        for (std::size_t i = 1; i < event_scheduler::max_events; ++i)
        {
            const auto other = scheduler.create_event();
            scheduler.arm_after(other, 2us);
        }
        CHECK(scheduler.next_due_time() == start);
    };
    scheduler.set_callback(id, grow);
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 1us));
    REQUIRE(scheduler.next_due_time() == start);
    REQUIRE(scheduler.update_time(start + 1us));
    CHECK(calls == 1);
    CHECK_FALSE(scheduler.cancel(id));
    CHECK(scheduler.next_due_time() == start + 2us);
}

TEST_CASE("Peer updates are immediate but a callback cannot dispatch peers or advance time")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto peer = scheduler.create_event();
    std::string calls;
    const auto first = [&]
    {
        calls += 'A';
        CHECK_FALSE(scheduler.update_time(start));
        CHECK_THROWS_AS(scheduler.update_time(start + 1us), std::runtime_error);
        CHECK_THROWS_AS(scheduler.update_time(start + 2us), std::runtime_error);
        CHECK_THROWS_AS(scheduler.update_time(start + 8us), std::runtime_error);
        CHECK(scheduler.current_time() == start + 1us);
        CHECK(scheduler.next_due_time() == start + 3us);
        REQUIRE(scheduler.cancel(peer));
        CHECK(scheduler.next_due_time() == no_deadline);
        scheduler.set_callback(peer, [&] { calls += 'C'; });
        scheduler.arm_after(peer, 1us);
        CHECK(scheduler.next_due_time() == start + 2us);
    };
    scheduler.set_callback(id, first);
    scheduler.set_callback(peer, [&] { calls += 'B'; });
    scheduler.arm_after(id, 1us);
    scheduler.arm_after(peer, 3us);
    REQUIRE(scheduler.update_time(start + 3us));
    CHECK(calls == "A");
    REQUIRE(scheduler.update_time(start + 3us));
    CHECK(calls == "AC");
}

TEST_CASE("Changing a peer preserves the running event's callback")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    const auto peer = scheduler.create_event();
    std::string calls;
    scheduler.set_callback(id,
                           [&]
                           {
                               calls += 'A';
                               if (calls.size() == 1)
                               {
                                   scheduler.set_callback(peer, [&] { calls += 'B'; });
                                   scheduler.arm_after(peer, 1us);
                                   scheduler.arm_after(id, 2us);
                               }
                           });
    scheduler.arm_after(id, 0us);
    REQUIRE(scheduler.update_time(start + 3us));
    REQUIRE(scheduler.update_time(start + 3us));
    REQUIRE(scheduler.update_time(start + 3us));
    CHECK(calls == "ABA");
}

TEST_CASE("A replacement cannot run recursively and survives an exception from the original callback")
{
    event_scheduler scheduler;
    scheduler.set_start_time(start);
    const auto id = scheduler.create_event();
    unsigned calls{};
    scheduler.set_callback(id,
                           [&]
                           {
                               scheduler.set_callback(id, [&] { ++calls; });
                               scheduler.arm_after(id, 1us);
                               CHECK_THROWS_AS(scheduler.update_time(start + 2us), std::runtime_error);
                               throw std::logic_error("callback failed");
                           });
    scheduler.arm_after(id, 0us);

    CHECK_THROWS_MATCHES(
        scheduler.update_time(start + 1us), std::logic_error, Catch::Matchers::Message("callback failed"));
    CHECK(calls == 0);
    REQUIRE(scheduler.next_due_time() == start + 1us);
    REQUIRE(scheduler.update_time(start + 2us));
    CHECK(calls == 1);
}
