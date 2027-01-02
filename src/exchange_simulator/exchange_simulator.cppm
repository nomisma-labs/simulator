// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.exchange_simulator;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.order_manager;

export namespace nom::sim
{
    template <typename Traits> class exchange_simulator
    {
        using relay = nom::relay<Traits>;

        template <side Side> struct order_queue
        {
            std::deque<event::place_limit> orders;
            // Paper fills consume liquidity on the opposite side without editing the native book.
            std::map<ob::price, ob::qty, ob::side_order<!Side>> consumed;

            bool crosses(ob::price price) const
            {
                return !orders.empty() && price > 0 && !ob::side_order<Side>::compare(price, orders.front().price);
            }
        };

        struct market
        {
            order_queue<side::buy> bids;
            order_queue<side::sell> asks;
        };

    public:
        void on_request(const event::place_limit& order)
        {
            if (!order.id || order.instrument_id.id >= markets_.size() ||
                (order.side != side::buy && order.side != side::sell) || !(order.price > 0) || !(order.qty > 0))
                return report(order.id, execution_type::rejected);

            const auto& book = nom::ctx(this).get_native_ob(order.instrument_id);
            if (book.bids.empty() || book.asks.empty() || book.bids.front().price <= 0 || book.asks.front().price <= 0)
                return report(order.id, execution_type::rejected);

            auto& state = markets_[order.instrument_id.id];
            report(order.id, execution_type::accepted);
            if (order.side == side::buy)
                place(state.bids, book.asks, order);
            else
                place(state.asks, book.bids, order);
        }

        void on_request(const event::cancel_order& cancel)
        {
            if (cancel.instrument_id.id < markets_.size())
            {
                auto& state = markets_[cancel.instrument_id.id];
                const auto matches = [&](const auto& order) { return order.id == cancel.id; };
                if (std::erase_if(state.bids.orders, matches) || std::erase_if(state.asks.orders, matches))
                    return report(cancel.id, execution_type::cancelled);
            }
            report(cancel.id, execution_type::cancel_rejected);
        }

        void on_response(const event::finish_ob_update& update)
        {
            const auto& ctx = nom::ctx(this);
            const auto id = ctx.feed_instrument()->id;
            const auto& book = ctx.get_native_ob(id);
            auto& state = markets_[id.id];
            match_book(state.bids, book.asks);
            match_book(state.asks, book.bids);
            relay::pass_response(this, update);
        }

        void on_response(const event::trade& trade)
        {
            auto& state = markets_[nom::ctx(this).feed_instrument()->id.id];
            // The public trade reports the taker's side.
            if (trade.side == side::buy)
                match(state.asks, trade.price, trade.qty);
            else if (trade.side == side::sell)
                match(state.bids, trade.price, trade.qty);
            relay::pass_response(this, trade);
        }

    private:
        template <side Side>
        void place(order_queue<Side>& queue, const ob::order_book::side_list& levels, const event::place_limit& order)
        {
            const auto pos =
                std::ranges::upper_bound(queue.orders, order.price, ob::side_order<Side>{}, &event::place_limit::price);
            queue.orders.insert(pos, order);
            match_book(queue, levels, order.id);
        }

        template <side Side>
        void match_book(order_queue<Side>& queue, const ob::order_book::side_list& levels, order_id arriving = 0)
        {
            // Walk consumed prices in native order. Removed levels lose their history, unchanged
            // levels retain it, and a size increase makes only the additional volume available.
            auto& used = queue.consumed;
            auto next = used.begin();
            for (const auto& level : levels)
            {
                while (next != used.end() && ob::side_order<!Side>::compare(next->first, level.price))
                    next = used.erase(next);
                if (next == used.end() && !queue.crosses(level.price))
                    break;
                if (next == used.end() || next->first != level.price)
                {
                    if (!queue.crosses(level.price))
                        continue;
                    next = used.emplace_hint(next, level.price, ob::qty{});
                }
                auto& taken = next->second;
                taken = std::min(taken, level.qty);
                taken += match(queue, level.price, level.qty - taken, arriving);
                ++next;
            }
            used.erase(next, used.end());
        }

        template <side Side>
        ob::qty match(order_queue<Side>& queue, ob::price price, ob::qty available, order_id arriving = 0)
        {
            ob::qty filled{};
            while (available > 0 && queue.crosses(price))
            {
                auto& order = queue.orders.front();
                const auto qty = std::min(order.qty, available);
                const auto execution_price = order.id == arriving ? price : order.price;
                order.qty -= qty;
                available -= qty;
                filled += qty;
                report(order.id, execution_type::fill, qty, execution_price);
                if (order.qty == 0)
                    queue.orders.pop_front();
            }
            return filled;
        }

        void report(order_id id, execution_type type, ob::qty qty = {}, ob::price price = {})
        {
            relay::pass_response(this, event::execution_report{id, type, nom::ctx(this).current_time(), qty, price});
        }

        std::vector<market> markets_{nom::ctx(this).instruments().size()};
    };
} // namespace nom::sim
