// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <base/util/enum.h>

export module nom.order_manager;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
export import :order_events;

export namespace nom
{
    NOM_ENUM(order_state, std::uint8_t, pending_new, working, pending_cancel, filled, cancelled, rejected)

    struct order
    {
        order_id id;
        inst_id instrument_id;
        nom::side side;
        ob::price price;
        ob::qty qty;
        ob::qty remaining;
        order_state state;

        [[nodiscard]] bool is_terminal() const noexcept
        {
            return state == order_state::filled || state == order_state::cancelled || state == order_state::rejected;
        }
    };

    namespace event
    {
        struct order_update
        {
            order value;
            execution_report report;
        };
    } // namespace event

    template <typename Traits> struct order_manager
    {
        using relay = nom::relay<Traits>;

        class context_mixin
        {
        public:
            [[nodiscard]] order_id place_limit(inst_id instrument_id, side direction, ob::price price, ob::qty qty)
            {
                if (instrument_id.id >= nom::ctx<Traits>(this).instruments().size() ||
                    (direction != side::buy && direction != side::sell) || !isfinite(price) || price <= 0 ||
                    !isfinite(qty) || qty <= 0)
                    throw std::invalid_argument("Invalid limit order");

                const auto id = next_id_++;
                orders_.emplace(id, order{id, instrument_id, direction, price, qty, qty, order_state::pending_new});
                relay::pass_request(manager(), event::place_limit{id, instrument_id, direction, price, qty});
                return id;
            }

            bool cancel_order(order_id id)
            {
                const auto it = orders_.find(id);
                if (it == orders_.end() || it->second.state == order_state::pending_cancel)
                    return false;
                it->second.state = order_state::pending_cancel;
                relay::pass_request(manager(), event::cancel_order{id, it->second.instrument_id});
                return true;
            }

            // The active order is removed before the strategy receives its terminal snapshot.
            [[nodiscard]] const order* find_order(order_id id) const noexcept
            {
                const auto it = orders_.find(id);
                return it == orders_.end() ? nullptr : &it->second;
            }

        private:
            friend order_manager;

            order_manager* manager() noexcept
            {
                return static_cast<typename Traits::body*>(this);
            }

            order_id next_id_{1};
            std::unordered_map<order_id, order> orders_;
        };

        void on_response(const event::execution_report& report)
        {
            auto& orders = nom::ctx(this).orders_;
            const auto it = orders.find(report.id);
            if (it == orders.end())
            {
                // A fill or a rejected placement can win the race against a pending cancellation.
                if (report.type == execution_type::cancel_rejected)
                    return;
                throw std::logic_error("Execution report for an unknown order");
            }

            auto& current = it->second;
            switch (report.type)
            {
            case execution_type::accepted:
                if (current.state == order_state::pending_new)
                    current.state = order_state::working;
                break;
            case execution_type::rejected:
                current.state = order_state::rejected;
                break;
            case execution_type::fill:
                if (!(report.fill_qty > 0 && report.fill_qty <= current.remaining))
                    throw std::logic_error("Invalid fill quantity");
                current.remaining -= report.fill_qty;
                if (current.remaining == 0)
                    current.state = order_state::filled;
                break;
            case execution_type::cancelled:
                current.state = order_state::cancelled;
                break;
            case execution_type::cancel_rejected:
                current.state = order_state::working;
                break;
            }

            const event::order_update update{current, report};
            if (current.is_terminal())
                orders.erase(it);
            relay::pass_response(this, update);
        }
    };
} // namespace nom
