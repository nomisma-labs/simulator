// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <json_config/config.h>

#include <cassert>

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;

namespace sim_okx_feeder
{
    struct app_config
    {
        nom::cfg_types::cfg_defaulted<nom::log_config> log;
        nom::cfg_vector<nom::instrument> instruments;
        nom::file_feeder_config file_feeder;

        std::expected<void, std::string> validate() const
        {
            if (const auto valid = log->validate(); !valid)
                return std::unexpected("/log" + valid.error());
            if (const auto valid = nom::validate_instruments(instruments); !valid)
                return std::unexpected("/instruments: " + valid.error());
            if (const auto valid = file_feeder.validate(); !valid)
                return std::unexpected("/file_feeder" + valid.error());
            for (const auto& symbol : file_feeder.feeds | std::views::keys)
            {
                if (!std::ranges::contains(instruments, symbol, &nom::instrument::symbol))
                {
                    std::ostringstream error;
                    error << "/file_feeder/" << symbol << " is missing from /instruments";
                    return std::unexpected(std::move(error).str());
                }
            }
            return {};
        }
    };
    NOM_JCONFIG(app_config, log, instruments, file_feeder)

    template <typename Traits> struct ob_printer
    {
        void on_response(const nom::event::finish_ob_update&) const
        {
            const auto& ctx = nom::ctx(this);
            const auto& book = ctx.curr_sim_ob();
            assert(book.instr_ptr == ctx.current_instrument());
            assert(book.ts == ctx.current_time());
            std::cout << nom::clock::format_utc(book.ts) << " book " << book << '\n';
        }

        void on_response(const nom::event::ticker& event) const
        {
            const auto& ctx = nom::ctx(this);
            const auto& instrument = *ctx.current_instrument();
            std::cout << nom::clock::format_utc(ctx.current_time()) << " ticker " << instrument.symbol << " bid=";
            print_level(event.bid, instrument.format);
            std::cout << " ask=";
            print_level(event.ask, instrument.format);
            std::cout << '\n';
        }

        void on_response(const nom::event::trade& event) const
        {
            const auto& ctx = nom::ctx(this);
            const auto& instrument = *ctx.current_instrument();
            std::cout << nom::clock::format_utc(ctx.current_time()) << " trade " << instrument.symbol
                      << " id=" << event.trade_id << " side=" << event.side << " level=";
            print_level(event, instrument.format);
            std::cout << '\n';
        }

    private:
        static void print_level(const auto& level, const nom::instrument_format& format)
        {
            std::cout << nom::ob::fmt_decimal{level.price, format.price_places} << ':'
                      << nom::ob::fmt_decimal{level.qty, format.qty_places};
        }
    };

    struct assembly : nom::assembly<assembly,
                                    nom::config_owner,
                                    nom::sim::time_service,
                                    nom::instrument_store,
                                    ob_printer,
                                    nom::ob::sim_ob_builder,
                                    nom::sim::feed_delay_channel,
                                    nom::okx::ob_builder,
                                    nom::sim::time_originator,
                                    nom::okx::feed_parser,
                                    nom::file_feeder>
    {
        using config = app_config;

        struct custom_traits : nom::event_suppressors, nom::ob::builder_traits
        {
            static constexpr bool emit_sim_ob_update_events = true;
            using suppressed_requests = nom::type_list<nom::event::app_start, nom::event::app_stop>;
        };
    };
} // namespace sim_okx_feeder

int main(int argc, char** argv)
{
    try
    {
        const auto arguments = nom::jcfg::parse_config_arguments(argc, argv, NOM_CONFIG_KEY_VALUE);
        if (arguments.help)
        {
            std::cout << "Usage: sim_okx_feeder [options]\n"
                         "Replay OKX captures and print simulation books, tickers and trades at receive time.\n";
            nom::jcfg::print_config_help(std::cout);
            return 0;
        }
        if (!arguments.remaining_arguments.empty())
            throw std::invalid_argument("Unknown argument: " + arguments.remaining_arguments.front());

        const auto loaded = nom::jcfg::load_config<sim_okx_feeder::app_config>(arguments.options);
        if (arguments.options.check_config)
        {
            nom::jcfg::print_config_check(std::cout, loaded, arguments.options.check_mode);
            return 0;
        }

        nom::init_logger(nom::main_logger, *loaded.value.log);
        nom::relay<sim_okx_feeder::assembly> app(loaded.value);

        app.request(nom::event::app_start{});
        app.ctx().run_feeder();
        app.request(nom::event::app_stop{});

        // nom::flush_logger(nom::main_logger);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
