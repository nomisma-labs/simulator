// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

export module nom.simulator:time_service;

import std;
import nom.core;
import :event_scheduler;
import :timer;

export namespace nom::sim
{
    template <typename Traits> struct time_service
    {
        struct context_mixin
        {
            inline clock::time_point current_time() const noexcept
            {
                return scheduler_.current_time();
            }

            inline void update_time(clock::time_point ts)
            {
                if (!scheduler_.is_started())
                { // TODO: do this once (using either "start feed" event or dedicated ctx interface)
                    scheduler_.set_start_time(ts);
                    return;
                }

                /**
                 * The file feeder merges records by receive time (recv_ts). The exchange time
                 * (orig_ts) of a parsed row can therefore be earlier than the current simulation time.
                 *
                 * Leave the clock and pending timers unchanged for a late row. The caller still
                 * forwards it, so a row stamped 180 us that arrives after one stamped 200 us is
                 * processed at 200 us. Its original timestamp remains available in feed_data().orig_ts.
                 * Replaying in exchange-time order would require reordering rows before dispatch.
                 *
                 * TODO: Add a statistics collector that counts how often orig_ts goes backwards
                 * when rows are processed in recv_ts order. Track the merged stream and each
                 * channel (trade, ticker, depth) separately to determine whether reordering occurs
                 * only across channels. Flag reordering within a single channel as an issue.
                 */
                if (ts < scheduler_.current_time())
                    return;

                while (scheduler_.update_time(ts))
                {
                }
            }

            [[nodiscard]] inline ::nom::sim::timer create_timer(std::string name = std::string{})
            {
                return timer{scheduler_, std::move(name)};
            }

        private:
            event_scheduler scheduler_;
        };
    };
} // namespace nom::sim
