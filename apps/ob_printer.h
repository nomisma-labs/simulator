// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#pragma once

import std;
import nom.core;
import nom.feed_handler;
import nom.market;

template <typename Traits> struct ob_printer
{
    void on_response(const nom::event::sim::feed_started& event)
    {
        nom::relay<Traits>::pass_response(this, event);
        std::cout << nom::clock::ts(event.start_time) << " feed_started " << nom::clock::format_utc(event.start_time)
                  << std::endl;
    }

    void on_response(const nom::event::sim::feed_finished& event)
    {
        nom::relay<Traits>::pass_response(this, event);
        std::cout << nom::clock::ts(event.last_recv_ts) << " feed_finished "
                  << nom::clock::format_utc(event.last_recv_ts) << std::endl;
    }

    void on_response(const nom::event::finish_ob_update&) const
    {
        const auto& ctx = nom::ctx(this);
        const auto& book = current_book(ctx);
        const auto& format = book.instr_ptr->format;
        print_header("finish_ob_update", ctx.current_time(), book.instr_ptr->symbol) << " spread:";
        if (book.asks.empty() || book.bids.empty())
            std::cout << "none\n";
        else
        {
            const auto spread = book.asks.front().price - book.bids.front().price;
            std::cout << nom::ob::fmt_decimal{spread, format.price_places} << '\n';
        }
        constexpr int max_levels = 10;
        print_book_side("Ask price", std::views::take(book.asks, max_levels) | std::views::reverse, format);
        print_book_side("Bid price", std::views::take(book.bids, max_levels), format);
    }

    void on_response(const nom::event::ticker& event) const
    {
        const auto& ctx = nom::ctx(this);
        print_header("ticker", ctx.current_time(), ctx.current_instrument()->symbol)
            << " bid=" << event.bid << " ask=" << event.ask << '\n';
    }

    void on_response(const nom::event::trade& event) const
    {
        const auto& ctx = nom::ctx(this);
        print_header("trade", ctx.current_time(), ctx.current_instrument()->symbol)
            << " id=" << event.trade_id << " side=" << event.side << " level=" << nom::ob::level{event.price, event.qty}
            << '\n';
    }

private:
    static const nom::ob::order_book& current_book(const auto& ctx)
    {
        if constexpr (requires { ctx.curr_sim_ob(); })
            return ctx.curr_sim_ob();
        else
            return ctx.curr_native_ob();
    }

    static std::ostream& print_header(std::string_view event_type,
                                      nom::clock::time_point received_at,
                                      const nom::symbol& symbol)
    {
        return std::cout << nom::clock::format_utc(received_at) << ' ' << symbol << ' ' << event_type << ' '
                         << nom::clock::ts(received_at);
    }

    static void print_book_side(std::string_view price_heading, auto&& levels, const nom::instrument_format& format)
    {
        const auto print_row = [](const auto& price, const auto& size)
        {
            constexpr int column_width = 24;
            std::cout << std::setw(column_width) << price << " | " << std::setw(column_width) << size << '\n';
        };

        print_row(price_heading, "Size");
        if (levels.empty())
            print_row("-", "-");
        for (const auto& level : levels)
            print_row(nom::ob::fmt_decimal{level.price, format.price_places},
                      nom::ob::fmt_decimal{level.qty, format.qty_places});
    }
};
