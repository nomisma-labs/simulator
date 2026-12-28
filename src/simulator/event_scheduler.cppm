// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <base/util/force_inline.h>
#include <cassert>

#if defined(__APPLE__) && defined(__clang__) && __clang_major__ == 22
// Clang 22 needs libc++'s allocation declarations visible before importing std on macOS.
#include <new>
#endif

export module nom.simulator:event_scheduler;

import std;
import nom.core;

export namespace nom::sim
{
    class event_scheduler
    {
    public:
        using slot_id = std::uint16_t;
        using event_id = std::uint64_t;
        using callback = std::function<void()>;

        static constexpr std::size_t max_events = 128;
        static_assert(max_events > 0 && max_events <= std::numeric_limits<slot_id>::max());

        struct event
        {
            event_id id{};
            std::unique_ptr<const callback> fn;
            clock::time_point due_time{clock::time_point::max()};

            NOM_FORCE_INLINE bool is_allocated() const noexcept
            {
                return id != 0; //...id == 0 only if gen count is also 0, but this is invalid
            }

            NOM_FORCE_INLINE bool is_armed() const noexcept
            {
                return due_time != clock::time_point::max();
            }
        };

    private:
        NOM_FORCE_INLINE auto* find_event(this auto& self, event_id id) noexcept
        {
            const auto sid = static_cast<slot_id>(id);
            auto* ev = id != 0 && sid < max_events ? &self.events_[sid] : nullptr;
            return ev && ev->id == id ? ev : nullptr;
        }

        NOM_FORCE_INLINE auto& require_event(this auto& self, event_id id)
        {
            auto* ev = self.find_event(id);
            if (!ev)
                throw std::runtime_error("Couldn't find event ID " + std::to_string(id) + " in slot " +
                                         std::to_string(static_cast<slot_id>(id)));
            return *ev;
        }

    public:
        event_scheduler() : events_(max_events)
        {
        }
        event_scheduler(const event_scheduler&) = delete;
        event_scheduler& operator=(const event_scheduler&) = delete;
        event_scheduler(event_scheduler&&) = delete;
        event_scheduler& operator=(event_scheduler&&) = delete;

        [[nodiscard]] NOM_FORCE_INLINE std::size_t size() const noexcept
        {
            return event_size_;
        }

        [[nodiscard]] NOM_FORCE_INLINE const event& get_event(event_id id) const
        {
            return require_event(id);
        }

        [[nodiscard]] event_id create_event();
        bool delete_event(event_id id) noexcept;
        void set_callback(event_id id, const callback& fn);

        /**
         * Both arm_at and arm_after replace any pending deadline for the same event.
         * Before set_start_time, arm_at stores the absolute deadline, clamped to the epoch.
         * Deadlines must fall within 2^48 - 1 microseconds of the simulation start.
         * Absolute deadlines supplied before startup are checked when the start time is set.
         * Overdue events fire at the start time or the current simulation time.
         * Equal deadlines fire in ascending order of slot ID.
         */
        NOM_FORCE_INLINE clock::time_point arm_at(event_id id, clock::time_point due)
        {
            due = std::max(due, ts_);
            if (due == clock::time_point::max())
                throw std::runtime_error("Invalid event deadline");
            arm(id, due);
            return due;
        }

        /** Before set_start_time, store the negated delay in due_time and return a zero time point. */
        NOM_FORCE_INLINE clock::time_point arm_after(event_id id, clock::duration delay)
        {
            if (delay < clock::duration::zero() || delay >= clock::time_point::max() - ts_)
                throw std::runtime_error("Invalid event delay");
            if (!is_started())
            {
                if (delay > trigger::max_offset)
                    throw std::runtime_error("Event delay exceeds the scheduler time range");
                arm(id, clock::time_point{-delay});
                return {};
            }
            const auto due = ts_ + delay;
            arm(id, due);
            return due;
        }

        NOM_FORCE_INLINE bool cancel(event_id id) noexcept
        {
            auto* ev = find_event(id);
            return ev && disarm(*ev);
        }

        void set_start_time(clock::time_point start);
        [[nodiscard]] NOM_FORCE_INLINE clock::time_point start_time() const noexcept
        {
            return start_time_;
        }
        [[nodiscard]] NOM_FORCE_INLINE bool is_started() const noexcept
        {
            return start_time_ != clock::time_point{};
        }

        /** Fire one event strictly before new_ts and return true, or advance to new_ts and return false. */
        NOM_FORCE_INLINE bool update_time(clock::time_point new_ts)
        {
            if (new_ts < ts_)
                return false;
            if (active_callback_)
                throw std::runtime_error("Cannot advance scheduler time during a callback");
            if (!is_started())
                throw std::runtime_error("Scheduler is not started");
            if (next_due_time() < new_ts)
            {
                dispatch_next();
                return true;
            }
            ts_ = new_ts;
            return false;
        }

        [[nodiscard]] NOM_FORCE_INLINE clock::time_point current_time() const noexcept
        {
            return ts_;
        }

        [[nodiscard]] NOM_FORCE_INLINE clock::time_point next_due_time() const noexcept
        {
            if (timeline_size_ == 0)
                return clock::time_point::max();
            return timeline_.front().due_time(start_time_);
        }

    private:
        struct invocation
        {
            event_scheduler& scheduler;
            event* restore_to;
            std::unique_ptr<const callback> fn;

            NOM_FORCE_INLINE ~invocation()
            {
                if (restore_to)
                    restore_to->fn = std::move(fn);
                else
                    fn.reset();
                scheduler.active_callback_ = nullptr;
            }
        };

        static constexpr auto slot_id_bits = std::numeric_limits<slot_id>::digits;

        /**
         * The high 48 bits store microseconds since simulation start (about 8.92 years).
         * The low 16 bits store the slot ID so unsigned comparison breaks ties by slot ID.
         */
        struct trigger
        {
            static constexpr clock::duration max_offset{std::numeric_limits<std::uint64_t>::max() >> slot_id_bits};

            trigger() = default;

            NOM_FORCE_INLINE trigger(clock::duration offset, event_scheduler::slot_id sid)
            {
                assert(offset >= clock::duration::zero());
                if (offset > max_offset)
                    throw std::runtime_error("Event deadline exceeds the scheduler time range");
                value_ = (static_cast<std::uint64_t>(offset.count()) << slot_id_bits) | sid;
            }

            NOM_FORCE_INLINE clock::time_point due_time(clock::time_point start) const noexcept
            {
                return start + clock::duration{value_ >> slot_id_bits};
            }

            NOM_FORCE_INLINE event_scheduler::slot_id slot_id() const noexcept
            {
                return static_cast<event_scheduler::slot_id>(value_);
            }

            auto operator<=>(const trigger&) const = default;

        private:
            std::uint64_t value_;
        };
        static_assert(sizeof(trigger) == 8);

        NOM_FORCE_INLINE std::span<trigger> timeline() noexcept
        {
            return {timeline_.data(), timeline_size_};
        }

        NOM_FORCE_INLINE trigger& trigger_for(const event& ev) noexcept
        {
            const auto entries = timeline();
            const auto sid = static_cast<slot_id>(ev.id);
            const auto iter = std::ranges::find(entries, sid, [](const trigger& item) { return item.slot_id(); });
            assert(iter != entries.end());
            assert(iter->due_time(start_time_) == ev.due_time);
            return *iter;
        }

        NOM_FORCE_INLINE void cancel_callback_restore(const event& ev) noexcept
        {
            // The slot can be reused before the original callback returns.
            if (active_callback_ && active_callback_->restore_to == &ev)
                active_callback_->restore_to = nullptr;
        }

        void dispatch_next();
        void arm(event_id id, clock::time_point due);
        bool disarm(event& ev) noexcept;

        clock::time_point ts_{}, start_time_{};
        std::array<trigger, max_events> timeline_;
        std::size_t timeline_size_{};
        invocation* active_callback_{};
        slot_id next_free_slot_{}; // One past the last allocated slot, or zero when empty.
        std::size_t event_size_{};
        std::uint64_t gen_count_{};
        std::vector<event> events_;
    };
} // namespace nom::sim
