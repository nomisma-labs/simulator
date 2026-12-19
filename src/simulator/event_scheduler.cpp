// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <cassert>

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

module nom.simulator;

import std;
import nom.core;
import :event_scheduler;

namespace nom::sim
{
    event_scheduler::event_id event_scheduler::create_event()
    {
        if (event_size_ == max_events)
            throw std::runtime_error("All " + std::to_string(max_events) +
                                     " event slots are in use. Disarmed events still occupy slots. "
                                     "Delete unused events or increase max_events.");

        slot_id sid;
        if (event_size_ == next_free_slot_)
            sid = next_free_slot_++;
        else
        {
            const auto end = events_.begin() + next_free_slot_;
            const auto gap =
                std::ranges::find_if_not(events_.begin(), end, [](const event& ev) { return ev.is_allocated(); });
            assert(gap != end);
            sid = static_cast<slot_id>(gap - events_.begin());
        }
        auto& ev = events_[sid];

        constexpr auto max_generation = std::numeric_limits<event_id>::max() >> slot_id_bits;
        gen_count_ = gen_count_ == max_generation ? 1 : gen_count_ + 1;
        ev.id = (gen_count_ << slot_id_bits) | sid;
        ++event_size_;
        return ev.id;
    }

    bool event_scheduler::delete_event(event_id id) noexcept
    {
        auto* ev = find_event(id);
        if (!ev)
            return false;
        disarm(*ev);
        cancel_callback_restore(*ev);
        // Destroy the callback only after restoring the slot bounds. It may create another event.
        const auto removed = std::exchange(*ev, {});
        --event_size_;
        while (next_free_slot_ > event_size_ && !events_[next_free_slot_ - 1].is_allocated())
            --next_free_slot_;
        return true;
    }

    void event_scheduler::set_callback(event_id id, const callback& fn)
    {
        require_event(id);
        auto next = fn ? std::make_unique<const callback>(fn) : nullptr;

        // The callback's copy constructor can delete the event and reuse its slot.
        auto& ev = require_event(id);
        ev.fn.swap(next);
        cancel_callback_restore(ev);
    }

    void event_scheduler::arm(event_id id, clock::time_point due)
    {
        auto& ev = require_event(id);
        if (!is_started())
        {
            ev.due_time = due;
            return;
        }
        const trigger pending{due - start_time_, static_cast<slot_id>(id)};
        if (ev.is_armed())
        {
            trigger_for(ev) = pending;
            std::ranges::make_heap(timeline(), std::ranges::greater{});
        }
        else
        {
            assert(timeline_size_ < event_size_);
            timeline_[timeline_size_++] = pending;
            std::ranges::push_heap(timeline(), std::ranges::greater{});
        }
        ev.due_time = due;
    }

    bool event_scheduler::disarm(event& ev) noexcept
    {
        if (!ev.is_armed())
            return false;

        if (is_started())
        {
            trigger_for(ev) = timeline_[timeline_size_ - 1];
            --timeline_size_;
            std::ranges::make_heap(timeline(), std::ranges::greater{});
        }
        ev.due_time = clock::time_point::max();
        return true;
    }

    void event_scheduler::set_start_time(clock::time_point start)
    {
        if (is_started())
            throw std::runtime_error("Scheduler is already started");
        if (start <= clock::time_point{} || start == clock::time_point::max())
            throw std::runtime_error("Invalid scheduler start time");

        // Leave pending deadlines intact until all delays have been resolved so startup can be retried.
        std::size_t pending_count{};
        for (const auto& ev : std::span{events_}.first(next_free_slot_))
        {
            if (!ev.is_armed())
                continue;

            auto due = ev.due_time;
            if (due < clock::time_point{})
            {
                //...negative delay signifies an event armed via arm_after before the start
                const auto delay = -due.time_since_epoch();
                if (delay >= clock::time_point::max() - start)
                    throw std::runtime_error("Event delay exceeds the scheduler time range");
                due = start + delay;
            }
            else
                due = std::max(due, start);
            timeline_[pending_count++] = trigger{due - start, static_cast<slot_id>(ev.id)};
        }
        timeline_size_ = pending_count;
        std::ranges::make_heap(timeline(), std::ranges::greater{});
        for (const auto& pending : timeline())
            events_[pending.slot_id()].due_time = pending.due_time(start);
        start_time_ = start;
        ts_ = start;
    }

    void event_scheduler::dispatch_next()
    {
        assert(timeline_size_ > 0);

        const auto next = timeline_.front();
        auto& ev = events_[next.slot_id()];

        std::ranges::pop_heap(timeline(), std::ranges::greater{});
        --timeline_size_;
        ts_ = next.due_time(start_time_);
        ev.due_time = clock::time_point::max();
        if (!ev.fn)
            throw std::runtime_error("Event " + std::to_string(ev.id) + " has no callback");

        invocation active{*this, &ev, std::move(ev.fn)};
        active_callback_ = &active;
        (*active.fn)();
    }
} // namespace nom::sim
