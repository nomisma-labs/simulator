// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
// nom.app supplies the io_context definition. Including it again duplicates Asio symbols on GCC 16.
#include <boost/asio/execution_context.hpp>
#else
#include <boost/asio/io_context.hpp>
#endif

#include <base/util/enum.h>
#include <spd_logger/logging.h>

export module nom.sim_feed_handler:sim_feeder;

import std;
import nom.app;
import nom.asio_comm;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;

import :sim_feed_detail;

namespace nom::detail
{
    NOM_ENUM(sim_feeder_status, std::uint8_t, init, started, prepared_to_replay, running, finished)

    struct sim_pacer
    {
        using steady_clock = std::chrono::steady_clock;

        boost::asio::io_context io;
        nom::timer timer{io.get_executor(), "sim_feeder"};
        clock::time_point first_recv_ts;
        double run_speed;
        steady_clock::time_point wall_start = steady_clock::now();

        sim_pacer(clock::time_point first, double speed) : first_recv_ts(first), run_speed(speed)
        {
        }

        [[nodiscard]] clock::duration delay_until(clock::time_point recv_ts) const
        {
            // Use the same origin for every record so late wakeups do not shift later deadlines.
            using microseconds = std::chrono::duration<long double, std::micro>;
            const auto recorded_elapsed = microseconds{recv_ts.time_since_epoch()} - first_recv_ts.time_since_epoch();
            const auto wall_elapsed = microseconds{steady_clock::now() - wall_start};
            const auto remaining = recorded_elapsed / run_speed - wall_elapsed;
            if (remaining <= microseconds::zero())
                return clock::duration::zero();
            if (remaining >= clock::duration::max())
                throw std::overflow_error("Replay delay exceeds the timer range");
            return std::max(min_delay, std::chrono::ceil<clock::duration>(remaining));
        }

    private:
        // 15 ms is just under one frame at 60 Hz, letting nearby records share a timer wakeup during visual replay.
        static constexpr clock::duration min_delay = std::chrono::milliseconds{15};
    };

} // namespace nom::detail

export namespace nom
{
    template <typename Traits> struct sim_feeder
    {
        class context_mixin
        {
            using callback = std::function<void(instrument_ptr, const event::market_data&)>;

        public:
            void register_feed(exchange target, callback fn)
            {
                using enum detail::sim_feeder_status;
                switch (status_)
                {
                case init:
                {
                    if (!fn)
                        throw std::invalid_argument("A simulated feed needs a callback");
                    const std::size_t index = std::to_underlying(target);
                    if (index >= exch_to_feeder_callbacks_.size())
                        exch_to_feeder_callbacks_.resize(index + 1);
                    if (exch_to_feeder_callbacks_[index])
                        throw std::logic_error(std::format("Duplicate simulated feed for {}", enum_to_string(target)));
                    exch_to_feeder_callbacks_[index] = std::move(fn);
                    return;
                }
                case started:
                case prepared_to_replay:
                case running:
                case finished:
                    LFATAL("Init error: cannot register simulated feed for {} after app_start", enum_to_string(target));
                }
            }

            void run_feeder()
            {
                using enum detail::sim_feeder_status;
                switch (status_)
                {
                case prepared_to_replay:
                    status_ = running;
                    try
                    {
                        auto& body = static_cast<typename Traits::body&>(*this);
                        static_cast<sim_feeder&>(body).run();
                    }
                    catch (...)
                    {
                        status_ = finished;
                        throw;
                    }
                    status_ = finished;
                    return;
                case init:
                case started:
                case running:
                case finished:
                    return;
                }
            }

        private:
            friend sim_feeder;
            std::vector<callback> exch_to_feeder_callbacks_;
            detail::sim_feeder_status status_ = detail::sim_feeder_status::init;
        };

        void on_request(event::app_start command)
        {
            using enum detail::sim_feeder_status;
            auto& ctx = nom::ctx(this);
            switch (ctx.status_)
            {
            case init:
                ctx.status_ = started;
                try
                {
                    prepare_replay();
                    relay<Traits>::pass_request(this, command);
                }
                catch (...)
                {
                    ctx.status_ = finished;
                    throw;
                }
                ctx.status_ = prepared_to_replay;
                return;
            case started:
            case prepared_to_replay:
            case running:
            case finished:
                return relay<Traits>::pass_request(this, command);
            }
        }

    private:
        void prepare_replay()
        {
            auto& ctx = nom::ctx(this);
            const auto& config = ctx.cfg().sim_feeder;
            for (const auto& [symbol, folder] : config.feeds)
            {
                const auto index = std::to_underlying(symbol.exchange);
                if (index >= ctx.exch_to_feeder_callbacks_.size() || !ctx.exch_to_feeder_callbacks_[index])
                    throw std::invalid_argument(
                        std::format("No simulated feed for {}", enum_to_string(symbol.exchange)));

                auto& input = streams_.emplace_back(ctx.get_instrument(symbol), folder.path);
                if (input.read_next())
                    pending_.push(&input);
            }

            if (pending_.empty())
                throw std::runtime_error("sim_feeder: all configured streams are empty");

            const auto first = pending_.top()->record.recv_ts;
            if (config.stop_after)
                stop_at_ = detail::stop_time(first, *config.stop_after);

            // Only the simulation clock origin includes the allowance for feed latency.
            start_time_ = clock::hour_start(first - std::chrono::seconds{10});
        }

        void run()
        {
            relay<Traits>::pass_response(this, event::sim::feed_started{start_time_});
            if (const auto& speed = nom::ctx(this).cfg().sim_feeder.run_speed)
            {
                pacer_ = std::make_unique<detail::sim_pacer>(pending_.top()->record.recv_ts, *speed);
                pacer_->timer.set_callback([this] { replay_events(*pacer_); });
                replay_events(*pacer_);
                pacer_->io.run();
                pacer_.reset();
            }
            else
                replay_events();

            relay<Traits>::pass_response(this, event::sim::feed_finished{last_recv_ts_});
            pending_ = {};
            streams_.clear();
        }

        void replay_events()
        {
            while (!pending_.empty() && pending_.top()->record.recv_ts <= stop_at_)
                deliver_next_event();
        }

        void replay_events(detail::sim_pacer& pacer)
        {
            while (!pending_.empty() && pending_.top()->record.recv_ts <= stop_at_)
            {
                const auto delay = pacer.delay_until(pending_.top()->record.recv_ts);
                if (delay > clock::duration::zero())
                {
                    pacer.timer.arm_after(delay);
                    return;
                }
                deliver_next_event();
            }
        }

        void deliver_next_event()
        {
            auto& input = *pending_.top();
            pending_.pop();
            last_recv_ts_ = input.record.recv_ts;
            const auto& feeder_callback =
                nom::ctx(this).exch_to_feeder_callbacks_[std::to_underlying(input.instr_ptr->symbol.exchange)];
            // The payload borrows the stream's line buffer until this call returns.
            feeder_callback(input.instr_ptr, input.record);
            if (input.read_next())
                pending_.push(&input);
        }

        std::deque<detail::file_feed_stream> streams_;
        detail::stream_queue pending_;
        std::unique_ptr<detail::sim_pacer> pacer_;
        clock::hour_point start_time_{};
        clock::time_point stop_at_ = clock::time_point::max();
        clock::time_point last_recv_ts_{};
    };
} // namespace nom
