// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include "strategy.capnp.h"

#include <boost/lockfree/spsc_value.hpp>

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module sandbox.telemetry;

import std;
import nom.account_manager;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.order_manager;
import nom.simulator;
import sandbox.websocket;

namespace sandbox
{
    struct book_side
    {
        std::array<nom::ob::level, BOOK_DEPTH> levels{};
        std::size_t size{};

        void capture(const nom::ob::order_book::side_list& source)
        {
            size = std::min(source.size(), levels.size());
            std::copy_n(source.begin(), size, levels.begin());
        }
    };

    struct report
    {
        nom::clock::timestamp time_us;
        nom::event::order_update update;
    };

    struct balance
    {
        nom::sim::account_amount total, locked;
    };

    struct strategy_view
    {
        enum class phase
        {
            starting,
            trading,
            non_tradable,
            stopping,
            stopped,
            finished,
            failed
        };
        phase status{phase::starting};
        nom::clock::timestamp book_time_us{};
        book_side bids, asks;
        balance base{}, quote{};
        std::optional<nom::sim::account_amount> equity, pnl;
        std::uint64_t config_version{1};
        std::uint64_t last_order_seq{};
        std::array<report, 128> history{};
    };

    // The replay thread owns live_. Only the network thread reads the published copy.
    export class telemetry
    {
    public:
        void book(nom::clock::time_point time, const nom::ob::order_book& source, bool tradable)
        {
            live_.book_time_us = nom::clock::ts(time);
            live_.bids.capture(source.bids);
            live_.asks.capture(source.asks);
            live_.status = tradable ? strategy_view::phase::trading : strategy_view::phase::non_tradable;
        }

        void order(nom::clock::time_point time, const nom::event::order_update& update)
        {
            live_.history[live_.last_order_seq % live_.history.size()] = {nom::clock::ts(time), update};
            ++live_.last_order_seq;
        }

        void publish(const nom::sim::instrument_account& account, const settings& current, bool outstanding)
        {
            live_.config_version = current.version;
            if (!current.enabled)
                live_.status = outstanding ? strategy_view::phase::stopping : strategy_view::phase::stopped;
            live_.base = {account.base.total, account.base.locked};
            live_.quote = {account.quote.total, account.quote.locked};
            live_.pnl = account.pnl();
            if (account.base.total == 0 || account.last_mid != 0)
                live_.equity = (account.quote.total + account.base.total * account.last_mid) * account.rate;
            published_.write(live_);
        }

        void finish(bool success)
        {
            live_.status = success ? strategy_view::phase::finished : strategy_view::phase::failed;
            published_.write(live_);
        }

        sample sampler(const nom::instrument& instrument,
                       const nom::sim::instrument_account& account,
                       std::string reporting_asset,
                       std::uint64_t run_id);

    private:
        strategy_view live_;
        boost::lockfree::spsc_value<strategy_view> published_;
        strategy_view sampled_;
        std::uint64_t revision_{};
    };
} // namespace sandbox
