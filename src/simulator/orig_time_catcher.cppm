// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

export module nom.simulator:orig_time_catcher;

import nom.core;

export namespace nom
{
    namespace sim
    {
        template <typename Traits> struct orig_time_catcher
        {
            using relay = nom::relay<Traits>;

            template <typename Event> void on_response(const Event& event)
            {
                auto& ctx = nom::ctx(this);
                ctx.update_time(ctx.feed_data().orig_ts);
                relay::pass_response(this, event);
            }
        };
    } // namespace sim
} // namespace nom
