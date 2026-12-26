// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <json_config/config.h>
#include <spd_logger/logging.h>

#include "../validate_sim_feeds.h"

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.sim_feed_handler;
import nom.simulator;

import nom.account_manager;
import nom.exchange_simulator;
import nom.order_gateway;
import nom.order_manager;
import nom.strategy;

struct app_config
{
    nom::cfg_defaulted<nom::log_config> log;
    nom::cfg_vector<nom::instrument> instruments;
    nom::sim_feeder_config sim_feeder;
    nom::feed_handler_config feed_handler;
    nom::sim::order_delay_config order_delay;
    nom::sim::account_manager_config account_manager;

    std::expected<void, std::string> validate() const
    {
        if (const auto valid = order_delay.validate(); !valid)
            return std::unexpected("/order_delay: " + valid.error());
        if (const auto valid = log->validate(); !valid)
            return std::unexpected("/log" + valid.error());
        if (const auto valid = validate_sim_feeds(instruments, sim_feeder, feed_handler); !valid)
            return valid;
        return account_manager.validate(instruments);
    }
};
NOM_JCONFIG(app_config, log, instruments, sim_feeder, feed_handler, order_delay, account_manager)

template <typename Traits> struct order_logger
{
    void on_response(const nom::event::order_update& update)
    {
        const auto& ctx = nom::ctx(this);
        const auto type = update.report.type;
        const auto level = type == nom::execution_type::accepted || type == nom::execution_type::cancelled
                               ? nom::log_level::debug
                               : nom::log_level::info;
        NOM_LOG(nom::main_logger,
                level,
                "sim_time={} {}",
                nom::clock::format_utc(ctx.current_time()),
                format_order(ctx.get_instrument(update.value.instrument_id), update));
        nom::relay<Traits>::pass_response(this, update);
    }

private:
    static std::string format_order(const nom::instrument& instrument, const nom::event::order_update& update)
    {
        const auto& [value, report] = update;
        const auto& format = instrument.format;
        std::ostringstream out;
        out << instrument.symbol << ' ' << report.type << " id=" << value.id << " side=" << value.side
            << " limit=" << nom::ob::fmt_decimal{value.price, format.price_places}
            << " remaining=" << nom::ob::fmt_decimal{value.remaining, format.qty_places};
        if (report.type == nom::execution_type::fill)
            out << " fill=" << nom::ob::fmt_decimal{report.fill_price, format.price_places} << ':'
                << nom::ob::fmt_decimal{report.fill_qty, format.qty_places};
        out << " exchange_us=" << nom::clock::ts(report.exchange_time);
        return std::move(out).str();
    }
};

struct assembly : nom::assembly<assembly,
                                nom::config_owner,
                                nom::sim::time_service,
                                nom::instrument_store,
                                nom::strategy,
                                order_logger,
                                nom::order_manager,
                                nom::sim::account_manager,
                                nom::ob::sim_ob_builder,
                                nom::sim::feed_delay_channel,
                                nom::sim::order_delay_channel,
                                nom::sim::exchange_simulator,
                                nom::feed_handler,
                                nom::sim_feeder>
{
    using config = app_config;

    struct custom_traits : nom::event_suppressors, nom::ob::builder_traits, nom::feed_handler_traits
    {
        using supported_feeds = nom::simulated_feeds;
        static constexpr bool emit_ob_level_updates = true;
        using suppressed_requests = nom::type_list<nom::event::app_start, nom::event::app_stop>;
        using suppressed_responses = nom::type_list<nom::event::ticker, nom::event::trade>;
    };
};

int main(int argc, char** argv)
{
    try
    {
        const auto arguments = nom::jcfg::parse_config_arguments(argc, argv, NOM_CONFIG_KEY_VALUE);
        if (arguments.help)
        {
            std::cout << "Usage: example_strategy [options]\n"
                         "Use --set /log/level=info for fills, rejections, closing balances and P&L.\n"
                         "Use --set /log/level=debug to include order acceptances and cancellations.\n"
                         "Set /sim_feeder/run_speed to 1 for real time, 2 for double speed, or null for full speed.\n";
            nom::jcfg::print_config_help(std::cout);
            return 0;
        }
        if (!arguments.remaining_arguments.empty())
            throw std::invalid_argument("Unknown argument: " + arguments.remaining_arguments.front());

        if (arguments.options.check_config)
        {
            nom::jcfg::print_config_check<app_config>(std::cout, arguments.options);
            return 0;
        }

        const auto load_config = [&]
        {
            auto loaded = nom::jcfg::load_config<app_config>(arguments.options);
            nom::init_logger(nom::main_logger, *loaded.value.log);
            return std::move(loaded.value);
        };
        nom::relay<assembly> app(load_config());

        app.request(nom::event::app_start{});
        app.ctx().run_feeder();
        app.request(nom::event::app_stop{});

        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
