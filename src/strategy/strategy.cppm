// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <base/util/compiler_workarounds.h>

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.strategy;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;
import nom.order_manager;

export namespace nom
{
    // Demonstration policy: join the best bid with one minimum-size order per instrument.
    template <typename Traits> class strategy
    {
    public:
        strategy() : bids_(instrument_count())
        {
        }

        void on_response(const event::finish_ob_update&)
        {
            auto& ctx = nom::ctx(this);
            const auto& book = ctx.curr_sim_ob();
            const auto& instrument = *book.instr_ptr;
            auto& id = bids_[instrument.id.id];
            const bool tradable = !book.bids.empty() && !book.asks.empty() && book.bids.front().price > 0 &&
                                  book.bids.front().price < book.asks.front().price;

            if (const auto* active = ctx.find_order(id))
            {
                if (!tradable || active->price != book.bids.front().price)
                    ctx.cancel_order(id);
                return;
            }
            if (tradable)
                id = ctx.place_limit(
                    instrument.id, side::buy, book.bids.front().price, ob::qty{instrument.min_ord_size.get()});
        }

        void on_response(const event::order_update& update)
        {
            // Do not re-quote on a report. Wait for the next delivered book of this instrument.
            const auto& value = update.value;
            auto& id = bids_[value.instrument_id.id];
            if (value.is_terminal() && id == value.id)
                id = 0;
        }

    private:
        // GCC 16 loses the instrument store's initialization order when it inlines this lookup.
        NOM_GCC16_NOINLINE std::size_t instrument_count() noexcept
        {
            return nom::ctx(this).instruments().size();
        }

        std::vector<order_id> bids_;
    };
} // namespace nom
