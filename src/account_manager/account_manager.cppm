// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <boost/decimal/decimal_fast128_t.hpp>

export module nom.account_manager;

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.order_manager;
import nom.simulator;
export import :config;

export namespace nom::sim
{
    // A price times a quantity can have twice as many digits as either input.
    using account_amount = boost::decimal::decimal_fast128_t;

    struct asset_balance
    {
        std::string asset;
        account_amount initial;
        account_amount total{initial};
        account_amount locked{};

        [[nodiscard]] account_amount available() const noexcept
        {
            return total - locked;
        }
    };

    struct instrument_account
    {
        asset_balance base;
        asset_balance quote;
        account_amount rate;
        account_amount first_mid{};
        account_amount last_mid{};

        [[nodiscard]] std::optional<account_amount> pnl() const;
    };
} // namespace nom::sim

namespace nom::sim::detail
{
    std::vector<instrument_account> make_accounts(const account_manager_config& config,
                                                  const std::vector<instrument>& instruments);
    void settle(instrument_account& account, const order& current, const event::execution_report& report);
    void log_accounts(clock::time_point now,
                      std::span<const instrument> instruments,
                      std::span<const instrument_account> accounts,
                      std::string_view reporting_asset);
} // namespace nom::sim::detail

export namespace nom::sim
{
    // Demo accounting assumptions (proof of concept).
    // Each instrument has independent funds, even for the same asset on the same exchange.
    // All quantities are spot base units, including perpetuals. No margin, contract multipliers,
    // fees or funding. Reject orders immediately if available funds are insufficient.
    // Buys lock quote at the limit price and sells lock base. Settle on delivered fills
    // and release the remaining lock on a confirmed cancellation or placement rejection.
    // Value inventory at the first and last valid delivered midpoints. A fixed quote-to-reporting
    // rate converts P&L only. Open orders at shutdown stay locked and count towards equity.
    template <typename Traits> class account_manager
    {
        using relay = nom::relay<Traits>;

    public:
        class context_mixin
        {
        public:
            [[nodiscard]] const instrument_account& account(inst_id id) const
            {
                return accounts_.at(id.id);
            }

        private:
            friend account_manager;
            std::vector<instrument_account> accounts_;
        };

        account_manager()
        {
            auto& ctx = nom::ctx(this);
            ctx.accounts_ = detail::make_accounts(ctx.cfg().account_manager, ctx.instruments());
        }

        void on_request(const event::place_limit& request)
        {
            auto& ctx = nom::ctx(this);
            auto& account = ctx.accounts_.at(request.instrument_id.id);
            const bool buy = request.side == side::buy;
            auto& funds = buy ? account.quote : account.base;
            const auto required =
                buy ? account_amount{request.price} * account_amount{request.qty} : account_amount{request.qty};
            if (required > funds.available())
                return relay::pass_response(
                    this, event::execution_report{request.id, execution_type::rejected, ctx.current_time()});

            funds.locked += required;
            relay::pass_request(this, request);
        }

        void on_response(const event::execution_report& report)
        {
            auto& ctx = nom::ctx(this);
            // The manager still owns the pre-report remaining quantity here.
            if (const auto* current = ctx.find_order(report.id))
                detail::settle(ctx.accounts_[current->instrument_id.id], *current, report);
            relay::pass_response(this, report);
        }

        void on_response(const event::finish_ob_update& update)
        {
            auto& ctx = nom::ctx(this);
            const auto& book = ctx.curr_sim_ob();
            if (!book.bids.empty() && !book.asks.empty())
            {
                const auto bid = book.bids.front().price;
                const auto ask = book.asks.front().price;
                if (bid > 0 && ask > bid && isfinite(ask))
                {
                    auto& account = ctx.accounts_[book.instr_ptr->id.id];
                    account.last_mid = (account_amount{bid} + account_amount{ask}) / 2;
                    if (account.first_mid == 0)
                        account.first_mid = account.last_mid;
                }
            }
            relay::pass_response(this, update);
        }

        void on_request(event::app_stop stop)
        {
            relay::pass_request(this, stop);
            const auto& ctx = nom::ctx(this);
            detail::log_accounts(
                ctx.current_time(), ctx.instruments(), ctx.accounts_, ctx.cfg().account_manager.reporting_asset);
        }
    };
} // namespace nom::sim
