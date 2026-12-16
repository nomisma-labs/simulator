// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

module;

#include <base/util/force_inline.h>
#include <cassert>

export module nom.simulator:timer;

import std;
import nom.core;
import :event_scheduler;

export namespace nom::sim
{
    class timer
    {
    public:
        using clock = nom::clock;
        using callback = event_scheduler::callback;

        /** Default-constructed and moved-from timers are detached. */
        NOM_FORCE_INLINE timer() noexcept = default;

        // Delegate so ~timer() releases the event if generating the name throws.
        NOM_FORCE_INLINE explicit timer(event_scheduler& scheduler, std::string name = std::string{}) : timer()
        {
            id_ = scheduler.create_event();
            scheduler_ = &scheduler;
            name_ = std::move(name);
            if (name_.empty())
            {
                name_ = "timer:";
                name_ += std::to_string(id_);
            }
        }

        timer(const timer&) = delete;
        timer& operator=(const timer&) = delete;

        NOM_FORCE_INLINE timer(timer&& other) noexcept
            : scheduler_(std::exchange(other.scheduler_, nullptr)), id_(std::exchange(other.id_, 0)),
              name_(std::move(other.name_))
        {
        }

        NOM_FORCE_INLINE timer& operator=(timer&& other) noexcept
        {
            // Release the previous event only after its replacement is in place.
            timer incoming(std::move(other));
            std::swap(scheduler_, incoming.scheduler_);
            std::swap(id_, incoming.id_);
            name_.swap(incoming.name_);
            return *this;
        }

        NOM_FORCE_INLINE ~timer()
        {
            // Releasing callback captures can query the timer after its event has been deleted.
            if (auto* scheduler = std::exchange(scheduler_, nullptr))
                scheduler->delete_event(id_);
        }

        /** Attach a fresh event, replacing any previous one. The scheduler must live until detachment. */
        NOM_FORCE_INLINE void attach(event_scheduler& scheduler, std::string name = std::string{})
        {
            *this = timer{scheduler, std::move(name)};
        }

        NOM_FORCE_INLINE void detach() noexcept
        {
            *this = timer{};
        }

        [[nodiscard]] NOM_FORCE_INLINE bool is_attached() const noexcept
        {
            return scheduler_ != nullptr;
        }

        [[nodiscard]] NOM_FORCE_INLINE std::string_view name() const noexcept
        {
            using namespace std::string_view_literals;
            return id_ ? std::string_view{name_} : "<detached timer>"sv;
        }

        NOM_FORCE_INLINE friend std::ostream& operator<<(std::ostream& os, const timer& value)
        {
            return os << value.name();
        }

        // The callback stays installed across cancellation and expiry.
        NOM_FORCE_INLINE void set_callback(const callback& fn)
        {
            assert(scheduler_);
            scheduler_->set_callback(id_, fn);
        }

        NOM_FORCE_INLINE clock::time_point arm_at(clock::time_point due)
        {
            assert(scheduler_);
            return scheduler_->arm_at(id_, due);
        }

        NOM_FORCE_INLINE clock::time_point arm_after(clock::duration delay)
        {
            assert(scheduler_);
            return scheduler_->arm_after(id_, delay);
        }

        NOM_FORCE_INLINE bool cancel() noexcept
        {
            assert(scheduler_);
            return scheduler_->cancel(id_);
        }

        [[nodiscard]] NOM_FORCE_INLINE bool is_armed() const noexcept
        {
            assert(scheduler_);
            return scheduler_->get_event(id_).is_armed();
        }

    private:
        event_scheduler* scheduler_{};
        event_scheduler::event_id id_{};
        std::string name_;
    };
} // namespace nom::sim
