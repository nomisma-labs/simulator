// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <json_config/config.h>

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;
import nom.sim_feed_handler;

struct app_config
{
    nom::cfg_defaulted<nom::log_config> log;
    nom::cfg_vector<nom::instrument> instruments;
    nom::sim_feeder_config sim_feeder;

    nom::exchange input_exchange() const noexcept
    {
        return instruments.front().symbol.exchange;
    }

    std::expected<void, std::string> validate() const
    {
        if (const auto result = log->validate(); !result)
            return std::unexpected("/log" + result.error());
        if (const auto result = nom::validate_instruments(instruments); !result)
            return std::unexpected("/instruments: " + result.error());
        if (const auto result = sim_feeder.validate(); !result)
            return std::unexpected("/sim_feeder" + result.error());
        if (instruments.size() != 1 || sim_feeder.feeds.size() != 1 ||
            !sim_feeder.feeds.contains(instruments.front().symbol))
            return std::unexpected("Expected one matching symbol in /instruments and /sim_feeder");
        return {};
    }
};
NOM_JCONFIG(app_config, log, instruments, sim_feeder)

template <typename Traits> struct md_printer
{
    void on_response(const nom::event::market_data& record)
    {
        const auto& ctx = nom::ctx(this);
        std::cout << nom::clock::format_utc(ctx.feed_recv_ts()) << ' ' << ctx.feed_instrument()->symbol << ' '
                  << record.payload << std::endl;
    }

    void on_response(const nom::event::sim::feed_started&)
    {
    }

    void on_response(const nom::event::sim::feed_finished&)
    {
    }
};

struct assembly : nom::assembly<assembly,
                                nom::config_owner,
                                nom::instrument_store,
                                md_printer,
                                nom::detail::sim_feed_input,
                                nom::sim_feeder>
{
    using config = app_config;

    struct custom_traits : nom::event_suppressors
    {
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
            std::cout << "Usage: sync_sim_feeder [options]\n"
                         "Replay raw market data for the configured symbol at the selected speed.\n"
                         "Set /sim_feeder/run_speed to 1 for real time, 0.5 for half speed, 2 for double speed,\n"
                         "or null for full speed. /sim_feeder/stop_after limits recorded time (e.g. 1m or 1h).\n";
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
