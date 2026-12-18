// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <boost/circular_buffer.hpp>
#include <cassert>

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.simulator:feed_delay_channel;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import :timer;

namespace nom::sim::detail
{
    using message =
        std::variant<event::sim::start_ob_snapshot, event::sim::start_ob_update, event::ticker, event::trade>;
    using level_update = std::variant<event::sim::ob_level_update<side::buy>, event::sim::ob_level_update<side::sell>>;

    template <typename Event>
    concept is_ob_event_header =
        std::derived_from<Event, nom::distinct_event_tag> && std::constructible_from<message, const Event&>;

    template <typename Event>
    concept is_book_start =
        std::same_as<Event, event::sim::start_ob_snapshot> || std::same_as<Event, event::sim::start_ob_update>;

    struct pending_event
    {
        clock::time_point recv_ts;
        nom::instrument_ptr instrument;
        message value;
        std::size_t level_count{};
    };
} // namespace nom::sim::detail

export namespace nom::sim
{
    /**
     * Expected event sequences per logical market data update with emit_sim_ob_update_events enabled.
     *
     *     Book snapshot        start_ob_snapshot -> levels -> finish_ob_update
     *     Incremental update   start_ob_update -> levels -> finish_ob_update
     *     Ticker               ticker
     *     Trade                trade
     *
     * Only the first event of each sequence derives from nom::distinct_event_tag.
     * Levels are zero or more ob_level_update<side::buy> or ob_level_update<side::sell> events.
     * Each sequence shares one instrument and recv_ts and is delivered in one timer callback.
     * Book sequences are contiguous, so each header owns the next level_count unread levels.
     */
    template <typename Traits> class feed_delay_channel
    {
        using relay = nom::relay<Traits>;

    public:
        class context_mixin
        {
        public:
            // The most recently delivered instrument, valid from the first delivery.
            inline nom::instrument_ptr current_instrument() const noexcept
            {
                assert(delivered_instrument_->is_valid());
                return delivered_instrument_;
            }

        private:
            friend feed_delay_channel;
            nom::instrument_ptr delivered_instrument_;
        };

        feed_delay_channel() : timer_(nom::ctx(this).create_timer("feed_delay_channel"))
        {
            timer_.set_callback([this] { deliver(); });
        }

        template <detail::is_ob_event_header Event> inline void on_response(const Event& event)
        {
            assert(!open_book_);
            const auto& ctx = nom::ctx(this);
            if constexpr (detail::is_book_start<Event>)
                open_book_.emplace(ctx.feed_data().recv_ts, ctx.feed_instrument(), event);
            else
                enqueue(detail::pending_event{ctx.feed_data().recv_ts, ctx.feed_instrument(), event});
        }

        template <side Side> inline void on_response(const event::sim::ob_level_update<Side>& level)
        {
            assert(open_book_);
            grow_if_full(levels_);
            levels_.push_back(level);
            ++open_book_->level_count;
        }

        inline void on_response(const event::finish_ob_update&)
        {
            assert(open_book_);
            enqueue(std::move(*open_book_));
            open_book_.reset();
        }

    private:
        template <typename T> inline static void grow_if_full(boost::circular_buffer<T>& buffer)
        {
            if (buffer.full())
                buffer.set_capacity(buffer.capacity() * 2);
        }

        inline void enqueue(detail::pending_event&& header)
        {
            grow_if_full(headers_);
            headers_.push_back(std::move(header));
            if (headers_.size() == 1)
                timer_.arm_at(headers_.front().recv_ts);
        }

        inline void deliver()
        {
            assert(!headers_.empty());
            const auto& header = headers_.front();
            nom::ctx(this).delivered_instrument_ = header.instrument;
            std::visit(
                [this, &header]<typename Event>(const Event& event)
                {
                    relay::pass_response(this, event);
                    if constexpr (detail::is_book_start<Event>)
                        deliver_levels(header.level_count);
                },
                header.value);
            headers_.pop_front();
            if (!headers_.empty())
                timer_.arm_at(headers_.front().recv_ts);
        }

        void deliver_levels(std::size_t count)
        {
            assert(count <= levels_.size());
            for (std::size_t i = 0; i < count; ++i)
            {
                std::visit([this](const auto& level) { relay::pass_response(this, level); }, levels_.front());
                levels_.pop_front();
            }
            relay::pass_response(this, event::finish_ob_update{});
        }

        boost::circular_buffer<detail::pending_event> headers_{128};
        boost::circular_buffer<detail::level_update> levels_{1024};
        std::optional<detail::pending_event> open_book_;
        timer timer_;
    };
} // namespace nom::sim
