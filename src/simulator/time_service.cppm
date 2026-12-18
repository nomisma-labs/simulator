// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.simulator:time_service;

import std;
import nom.core;
import nom.feed_handler;
import :event_scheduler;
import :timer;

export namespace nom::sim
{
    template <typename Traits> struct time_service
    {
        struct context_mixin
        {
            [[nodiscard]] inline clock::time_point current_time() const noexcept
            {
                return scheduler_.current_time();
            }

            inline void update_time(clock::time_point ts)
            {
                while (scheduler_.update_time(ts))
                {
                }
            }

            [[nodiscard]] inline ::nom::sim::timer create_timer(std::string name = std::string{})
            {
                return timer{scheduler_, std::move(name)};
            }

        private:
            friend struct time_service;
            event_scheduler scheduler_;
        };

        inline void on_response(const event::sim::feed_started& event)
        {
            nom::ctx(this).scheduler_.set_start_time(event.start_time);
        }

        inline void on_response(const event::sim::feed_finished& event)
        {
            auto& ctx = nom::ctx(this);
            const auto end = std::max(ctx.current_time(), event.last_recv_ts);
            // update_time fires only timers strictly before its argument.
            ctx.update_time(end == clock::time_point::max() ? end : end + clock::duration{1});
        }
    };
} // namespace nom::sim
