// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <json_config/config.h>
#include <spd_logger/logging.h>

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;
import nom.account_manager;
import nom.exchange_simulator;
import nom.order_gateway;
import nom.order_manager;
import sandbox.telemetry;
import sandbox.websocket;

struct app_config
{
    nom::cfg_uint port;
    nom::cfg_defaulted<nom::log_config> log;
    nom::cfg_vector<nom::instrument> instruments;
    nom::sim::feed_handler_config sim_feed_handler;
    nom::sim::order_delay_config order_delay;
    nom::sim::account_manager_config account_manager;

    std::expected<void, std::string> validate() const
    {
        if (port > 65535)
            return std::unexpected("/port: expected 0..65535");
        if (instruments.size() != 1)
            return std::unexpected("/instruments: the stream requires exactly one instrument");
        if (const auto valid = order_delay.validate(); !valid)
            return std::unexpected("/order_delay: " + valid.error());
        if (const auto valid = log->validate(); !valid)
            return std::unexpected("/log" + valid.error());
        if (const auto valid = nom::validate_instruments(instruments); !valid)
            return std::unexpected("/instruments: " + valid.error());
        if (const auto valid = sim_feed_handler.validate(instruments); !valid)
            return std::unexpected("/sim_feed_handler" + valid.error());
        return account_manager.validate(instruments);
    }
};
NOM_JCONFIG(app_config, port, log, instruments, sim_feed_handler, order_delay, account_manager)

// TODO: Merge controlled_strategy with nom::strategy in src/strategy/strategy.cppm.
// One instrument, one best-bid order. Control state belongs to the replay thread.
template <typename Traits> struct controlled_strategy
{
    struct context_mixin
    {
        sandbox::telemetry stream;
        sandbox::control controls;
    };

    void on_response(const nom::event::finish_ob_update&)
    {
        auto& ctx = nom::ctx(this);
        const auto& book = ctx.curr_sim_ob();
        const auto* live = ctx.find_order(bid_);
        ctx.controls.apply(live != nullptr);
        const auto& settings = ctx.controls.active;
        const auto qty = nom::ob::qty{settings.order_size};
        const bool within_limit =
            !settings.max_position ||
            ctx.account(book.instr_ptr->id).base.total + nom::sim::account_amount{live ? live->remaining : qty} <=
                nom::sim::account_amount{*settings.max_position};
        const bool tradable = within_limit && !book.bids.empty() && !book.asks.empty() && book.bids.front().price > 0 &&
                              book.bids.front().price < book.asks.front().price;
        ctx.stream.book(ctx.current_time(), book, tradable);
        const bool quote = settings.enabled && tradable;
        if (live)
        {
            if (!quote || live->price != book.bids.front().price || live->qty != qty)
                ctx.cancel_order(bid_);
        }
        else if (quote)
            bid_ = ctx.place_limit(book.instr_ptr->id, nom::side::buy, book.bids.front().price, qty);
        publish();
    }

    void on_response(const nom::event::order_update& update)
    {
        auto& ctx = nom::ctx(this);
        if (update.value.is_terminal() && update.value.id == bid_)
            bid_ = 0;
        ctx.stream.order(ctx.current_time(), update);
        publish();
    }

private:
    void publish()
    {
        auto& ctx = nom::ctx(this);
        ctx.stream.publish(
            ctx.account(ctx.instruments().front().id), ctx.controls.active, ctx.find_order(bid_) != nullptr);
    }

    nom::order_id bid_{};
};

struct assembly : nom::assembly<assembly,
                                nom::config_owner,
                                nom::sim::time_service,
                                nom::instrument_store,
                                controlled_strategy,
                                nom::order_manager,
                                nom::sim::account_manager,
                                nom::sim::ob_builder,
                                nom::sim::feed_delay_channel,
                                nom::sim::order_delay_channel,
                                nom::sim::exchange_simulator,
                                nom::sim::feed_handler>
{
    using config = app_config;

    struct custom_traits : nom::event_suppressors, nom::ob::builder_traits
    {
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
            std::cout << "Usage: poc_server [options]\n"
                         "Use --set /port=8766 and --set /sim_feed_handler/run_speed=1 for real-time replay.\n";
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

        const auto config = nom::jcfg::load_config<app_config>(arguments.options).value;
        nom::init_logger(nom::main_logger, *config.log);
        nom::relay<assembly> app(config);
        auto& ctx = app.ctx();
        app.request(nom::event::app_start{});
        const auto& instrument = ctx.instruments().front();
        const auto run = nom::clock::ts();
        ctx.controls.initialize(run, instrument.min_ord_size.get(), instrument.lot_size.get());
        sandbox::serve(
            config.port.get(),
            ctx.stream.sampler(instrument, ctx.account(instrument.id), config.account_manager.reporting_asset, run),
            ctx.controls,
            [&]
            {
                try
                {
                    ctx.run_feeder();
                    app.request(nom::event::app_stop{});
                    ctx.stream.finish(true);
                }
                catch (...)
                {
                    ctx.stream.finish(false);
                    throw;
                }
            });
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
