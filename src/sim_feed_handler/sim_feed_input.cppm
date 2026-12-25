// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <base/util/compiler_workarounds.h>

export module nom.sim_feed_handler:sim_feed_input;

import nom.core;
import nom.market;
import nom.md;

export namespace nom::detail
{
    template <typename Traits> class sim_feed_input
    {
    public:
        class context_mixin
        {
        public:
            instrument_ptr feed_instrument() const noexcept
            {
                return instr_;
            }

            clock::time_point feed_recv_ts() const noexcept
            {
                return recv_ts_;
            }

        private:
            friend sim_feed_input;
            instrument_ptr instr_;
            clock::time_point recv_ts_{};
        };

        // GCC 16 loses the bridge's initialization order when it inlines this constructor.
        NOM_GCC16_NOINLINE sim_feed_input()
        {
            const auto deliver = [this](instrument_ptr instr, const event::market_data& record)
            {
                auto& ctx = nom::ctx(this);
                ctx.instr_ = instr;
                ctx.recv_ts_ = record.recv_ts;
                relay<Traits>::pass_response(this, record);
            };
            auto& ctx = nom::ctx(this);
            if constexpr (requires { Traits::exchange; })
                ctx.register_feed(Traits::exchange, deliver);
            else
                ctx.register_feed(ctx.cfg().input_exchange(), deliver);
        }

        sim_feed_input(const sim_feed_input&) = delete;
        sim_feed_input& operator=(const sim_feed_input&) = delete;
    };
} // namespace nom::detail
