// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <json_config/config.h>

#include "../ob_printer.h"
#include "../validate_sim_feeds.h"

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.sim_feed_handler;
import nom.simulator;

struct sim_config
{
    nom::cfg_defaulted<nom::log_config> log;
    nom::cfg_vector<nom::instrument> instruments;
    nom::sim_feeder_config sim_feeder;
    nom::feed_handler_config feed_handler;

    std::expected<void, std::string> validate() const
    {
        if (const auto result = log->validate(); !result)
            return std::unexpected("/log" + result.error());
        return validate_sim_feeds(instruments, sim_feeder, feed_handler);
    }
};
NOM_JCONFIG(sim_config, log, instruments, sim_feeder, feed_handler)

struct assembly : nom::assembly<assembly,
                                nom::config_owner,
                                nom::sim::time_service,
                                nom::instrument_store,
                                ob_printer,
                                nom::ob::sim_ob_builder,
                                nom::sim::feed_delay_channel,
                                nom::feed_handler,
                                nom::sim_feeder>
{
    using config = sim_config;

    struct custom_traits : nom::event_suppressors, nom::ob::builder_traits, nom::feed_handler_traits
    {
        using supported_feeds = nom::simulated_feeds;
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
            std::cout
                << "Usage: sim_feeder [options]\n"
                   "Replay captures from multiple exchanges and print delayed market data.\n"
                   "Set /sim_feeder/run_speed to 1 for real time, 2 for double speed, or null for full speed.\n"
                   "Optional /sim_feeder/stop_after limits replay to whole minutes or hours (e.g. 5m or 1h)\n"
                   "from the first receive timestamp, including records at the cutoff. Omit it for full replay.\n";
            nom::jcfg::print_config_help(std::cout);
            return 0;
        }
        if (!arguments.remaining_arguments.empty())
            throw std::invalid_argument("Unknown argument: " + arguments.remaining_arguments.front());
        if (arguments.options.check_config)
        {
            nom::jcfg::print_config_check<sim_config>(std::cout, arguments.options);
            return 0;
        }

        const auto config = nom::jcfg::load_config<sim_config>(arguments.options);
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
