// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.simulator:time_originator;

import std;
import nom.core;
import nom.feed_handler;

export namespace nom
{
    namespace sim
    {
        template <typename Traits> struct time_originator
        {
            using relay = nom::relay<Traits>;

            template <std::derived_from<nom::distinct_event_tag> Event> void on_response(const Event& event)
            {
                auto& ctx = nom::ctx(this);
                const auto ts = ctx.feed_data().orig_ts;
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
                ctx.update_time(ts);
                relay::pass_response(this, event);
            }
        };
    } // namespace sim
} // namespace nom
