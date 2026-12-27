// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

#include <base/util/enum.h>

export module nom.sim_feed_handler:sim_feed_handler_node;

import std;
import nom.app;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;

import :sim_feed_detail;
import :sim_feeder;
import :sim_traits;
import :replay_feeds;

namespace nom::detail
{
    NOM_ENUM(sim_feed_handler_status, std::uint8_t, init, started, prepared_to_replay, running, finished)
} // namespace nom::detail

export namespace nom
{
    template <typename Traits> struct sim_feed_handler
    {
        using relay = nom::relay<Traits>;

        class context_mixin
        {
        public:
            instrument_ptr feed_instrument() const noexcept
            {
                return instr_;
            }

            clock::time_point feed_recv_ts() const noexcept
            {
                return recv_ts_;
            }

            const ob::order_book& get_native_ob(inst_id id) const noexcept
            {
                return books_[id.id];
            }

            const ob::order_book& curr_native_ob() const noexcept
            {
                return get_native_ob(instr_->id);
            }

            void run_feeder()
            {
                using enum detail::sim_feed_handler_status;
                switch (status_)
                {
                case prepared_to_replay:
                    status_ = running;
                    try
                    {
                        auto& body = static_cast<typename Traits::body&>(*this);
                        static_cast<sim_feed_handler&>(body).feeder_.run();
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
            friend sim_feed_handler;
            std::vector<ob::order_book> books_ = ob::detail::make_order_books(nom::ctx<Traits>(this).instruments());
            instrument_ptr instr_;
            clock::time_point recv_ts_{};
            detail::sim_feed_handler_status status_ = detail::sim_feed_handler_status::init;
        };

        sim_feed_handler() : feeds_(this, nom::ctx(this).cfg().sim_feed_handler), feeder_(this)
        {
        }

        sim_feed_handler(const sim_feed_handler&) = delete;
        sim_feed_handler& operator=(const sim_feed_handler&) = delete;

        std::span<ob::order_book> shared_native_books() noexcept
        {
            return nom::ctx(this).books_;
        }

        void set_feed_context(instrument_ptr instr, clock::time_point recv_ts) noexcept
        {
            auto& ctx = nom::ctx(this);
            ctx.instr_ = instr;
            ctx.recv_ts_ = recv_ts;
        }

        void on_request(event::app_start command)
        {
            using enum detail::sim_feed_handler_status;
            auto& ctx = nom::ctx(this);
            switch (ctx.status_)
            {
            case init:
                ctx.status_ = started;
                try
                {
                    feeder_.prepare_replay();
                    relay::pass_request(this, command);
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
                return relay::pass_request(this, command);
            }
        }

    private:
        void on_market_data(instrument_ptr instr, const event::market_data& record)
        {
            feeds_.visit(instr->symbol.exchange,
                         [&](auto& feed)
                         {
                             feed.ctx().set_feed_context(instr, record.recv_ts);
                             feed.respond(record);
                         });
        }

        class sim_feeder
        {
        public:
            explicit sim_feeder(sim_feed_handler* parent) : parent_(parent)
            {
            }

            void prepare_replay()
            {
                auto& ctx = nom::ctx(parent_);
                const auto& config = ctx.cfg().sim_feed_handler;
                for (const auto& symbols : config.feeds | std::views::values)
                {
                    for (const auto& [symbol, folder] : symbols)
                    {
                        auto& input = streams_.emplace_back(ctx.get_instrument(symbol), folder.path);
                        if (input.read_next())
                            pending_.push(&input);
                    }
                }

                if (pending_.empty())
                    throw std::runtime_error("sim_feed_handler: all configured streams are empty");

                const auto first = pending_.top()->record.recv_ts;
                if (config.stop_after)
                    stop_at_ = detail::stop_time(first, *config.stop_after);

                // Only the simulation clock origin includes the allowance for feed latency.
                start_time_ = clock::hour_start(first - std::chrono::seconds{10});
            }

            void run()
            {
                relay::pass_response(parent_, event::sim::feed_started{start_time_});
                if (const auto& speed = nom::ctx(parent_).cfg().sim_feed_handler.run_speed)
                {
                    pacer_ = std::make_unique<detail::sim_pacer>(pending_.top()->record.recv_ts, *speed);
                    pacer_->timer.set_callback([this] { replay_events(*pacer_); });
                    replay_events(*pacer_);
                    pacer_->io.run();
                    pacer_.reset();
                }
                else
                    replay_events();

                relay::pass_response(parent_, event::sim::feed_finished{last_recv_ts_});
                pending_ = {};
                streams_.clear();
            }

        private:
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
                // The payload borrows the stream's line buffer until this call returns.
                parent_->on_market_data(input.instr_ptr, input.record);
                if (input.read_next())
                    pending_.push(&input);
            }

            sim_feed_handler* parent_;
            std::deque<detail::file_feed_stream> streams_;
            detail::stream_queue pending_;
            std::unique_ptr<detail::sim_pacer> pacer_;
            clock::hour_point start_time_{};
            clock::time_point stop_at_ = clock::time_point::max();
            clock::time_point last_recv_ts_{};
        };

        detail::feed_holder<sim_feed_handler, simulated_feeds> feeds_;
        sim_feeder feeder_;
    };
} // namespace nom
