// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include "strategy.capnp.h"

#include <boost/decimal/charconv.hpp>
#include <capnp/serialize.h>

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

module sandbox.telemetry;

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
    Snapshot::Status wire_status(const strategy_view& view)
    {
        using enum strategy_view::phase;
        switch (view.status)
        {
        case starting:
            return Snapshot::Status::STARTING;
        case trading:
            return Snapshot::Status::TRADING;
        case non_tradable:
            return Snapshot::Status::NON_TRADABLE;
        case stopping:
            return Snapshot::Status::STOPPING;
        case stopped:
            return Snapshot::Status::STOPPED;
        case finished:
            return Snapshot::Status::FINISHED;
        case failed:
            return Snapshot::Status::FAILED;
        }
        throw std::logic_error("Unknown replay phase");
    }

    OrderEvent::Kind wire_kind(nom::execution_type type)
    {
        using enum nom::execution_type;
        switch (type)
        {
        case accepted:
            return OrderEvent::Kind::ACCEPTED;
        case rejected:
            return OrderEvent::Kind::REJECTED;
        case fill:
            return OrderEvent::Kind::FILL;
        case cancelled:
            return OrderEvent::Kind::CANCELLED;
        case cancel_rejected:
            return OrderEvent::Kind::CANCEL_REJECTED;
        }
        throw std::logic_error("Unknown execution type");
    }

    std::string decimal(nom::ob::price value, int places)
    {
        std::ostringstream out;
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << nom::ob::fmt_decimal{value, places};
        return std::move(out).str();
    }

    void encode_side(capnp::List<Level>::Builder levels, const book_side& side, nom::instrument_format format)
    {
        for (std::size_t i = 0; i < side.size; ++i)
        {
            levels[i].setPrice(decimal(side.levels[i].price, format.price_places));
            levels[i].setQuantity(decimal(side.levels[i].qty, format.qty_places));
        }
    }

    void encode_order(OrderEvent::Builder event, const report& entry, nom::instrument_format format)
    {
        const auto& [order, execution] = entry.update;
        event.setOrderId(order.id);
        event.setTimeUs(entry.time_us);
        event.setExchangeUs(nom::clock::ts(execution.exchange_time));
        event.setKind(wire_kind(execution.type));
        event.setSide(order.side == nom::side::buy ? OrderEvent::Side::BUY : OrderEvent::Side::SELL);
        event.setLimitPrice(decimal(order.price, format.price_places));
        event.setQuantity(decimal(order.qty, format.qty_places));
        event.setRemaining(decimal(order.remaining, format.qty_places));
        if (execution.type == nom::execution_type::fill)
        {
            event.setFillPrice(decimal(execution.fill_price, format.price_places));
            event.setFillQuantity(decimal(execution.fill_qty, format.qty_places));
        }
    }

    std::string amount(nom::sim::account_amount value)
    {
        char text[96];
        const auto [end, error] =
            boost::decimal::to_chars(text, std::end(text), value, boost::decimal::chars_format::fixed);
        if (error != std::errc{})
            throw std::system_error(std::make_error_code(error), "Formatting a balance");
        return {text, end};
    }

    void encode_balance(Balance::Builder out, const std::string& asset, const balance& funds)
    {
        out.setAsset(asset);
        out.setTotal(amount(funds.total));
        out.setLocked(amount(funds.locked));
        out.setAvailable(amount(funds.total - funds.locked));
    }

    sample telemetry::sampler(const nom::instrument& instrument,
                              const nom::sim::instrument_account& account,
                              std::string reporting_asset,
                              std::uint64_t run_id)
    {
        publish(account, {}, false);
        std::ostringstream name;
        name << instrument.symbol;
        return [this,
                symbol = name.str(),
                format = instrument.format,
                run_id,
                base = account.base.asset,
                quote = account.quote.asset,
                reporting_asset = std::move(reporting_asset)](std::uint64_t revision, std::uint64_t after)
        {
            // All viewers on a tick see the same book and order cursor, even during fast replay.
            if (revision != revision_)
            {
                published_.read(sampled_);
                revision_ = revision;
            }
            const auto& view = sampled_;
            capnp::MallocMessageBuilder message;
            auto snapshot = message.initRoot<Snapshot>();
            snapshot.setRunId(run_id);
            snapshot.setRevision(revision);
            snapshot.setSymbol(symbol);
            snapshot.setStatus(wire_status(view));
            snapshot.setBookTimeUs(view.book_time_us);
            encode_side(snapshot.initBids(view.bids.size), view.bids, format);
            encode_side(snapshot.initAsks(view.asks.size), view.asks, format);

            auto balances = snapshot.initAccount();
            encode_balance(balances.initBase(), base, view.base);
            encode_balance(balances.initQuote(), quote, view.quote);
            snapshot.setReportingAsset(reporting_asset);
            if (view.equity)
                snapshot.setEquity(amount(*view.equity));
            if (view.pnl)
                snapshot.setPnl(amount(*view.pnl));
            snapshot.setConfigVersion(view.config_version);

            const auto last = view.last_order_seq;
            snapshot.setLastOrderSeq(last);
            const auto count = std::min<std::uint64_t>(last - after, view.history.size());
            auto events = snapshot.initOrders(count);
            for (std::uint64_t i = 0; i < count; ++i)
            {
                const auto index = last - count + i;
                events[i].setSeq(index + 1);
                encode_order(events[i], view.history[index % view.history.size()], format);
            }
            auto words = capnp::messageToFlatArray(message);
            const auto bytes = words.asBytes();
            return frame{{bytes.begin(), bytes.end()}, last};
        };
    }

} // namespace sandbox
