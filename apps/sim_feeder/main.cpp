// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <json_config/config.h>

#include "../ob_printer.h"

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;

struct app_config
{
    nom::cfg_defaulted<nom::log_config> log;
    nom::cfg_vector<nom::instrument> instruments;
    nom::sim_feed_handler_config sim_feed_handler;

    std::expected<void, std::string> validate() const
    {
        if (const auto result = log->validate(); !result)
            return std::unexpected("/log" + result.error());
        if (const auto result = nom::validate_instruments(instruments); !result)
            return std::unexpected("/instruments: " + result.error());
        if (const auto result = sim_feed_handler.validate(instruments); !result)
            return std::unexpected("/sim_feed_handler" + result.error());
        return {};
    }
};
NOM_JCONFIG(app_config, log, instruments, sim_feed_handler)

struct assembly : nom::assembly<assembly,
                                nom::config_owner,
                                nom::sim::time_service,
                                nom::instrument_store,
                                ob_printer,
                                nom::ob::sim_ob_builder,
                                nom::sim::feed_delay_channel,
                                nom::sim_feed_handler>
{
    using config = app_config;

    struct custom_traits : nom::event_suppressors, nom::ob::builder_traits
    {
        static constexpr bool emit_ob_level_updates = true;
        using suppressed_requests = nom::type_list<nom::event::app_start, nom::event::app_stop>;
    };
};

int main(int argc, char** argv)
{
    try
    {
        const auto arguments = nom::jcfg::parse_config_arguments(argc, argv, NOM_CONFIG_KEY_VALUE);
        if (arguments.help)
        {
            std::cout << "Usage: sim_feeder [options]\n"
                         "Replay captures from multiple exchanges and print delayed market data.\n"
                         "Under /sim_feed_handler/<exchange>, map each qualified symbol to its capture folder.\n"
                         "For example, set /sim_feed_handler/okx_spot/okx_spot.BTC-USDT to the BTC-USDT folder.\n"
                         "Set /sim_feed_handler/run_speed to 1 for real time or null for full speed.\n"
                         "Set /sim_feed_handler/stop_after to a duration such as 5m or 1h, or null for all records.\n";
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

        const auto config = nom::jcfg::load_config<app_config>(arguments.options);
        nom::init_logger(nom::main_logger, *config.value.log);
        nom::relay<assembly> app(config.value);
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
