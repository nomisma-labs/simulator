// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

export module nom.sim_feed_handler:replay_feeds;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;
import :sim_traits;
import :sim_exchange_feed_handler;
import :sim_feed_handler_config;

namespace nom::detail
{
    template <typename Traits> struct replay_bridge
    {
        using parent_type = typename Traits::parent;

        class context_mixin
        {
        public:
            explicit context_mixin(parent_type* owner) : parent_(owner)
            {
            }

            auto& parent() const noexcept
            {
                return nom::ctx(parent_);
            }

            const auto& instruments() const noexcept
            {
                return parent().instruments();
            }

            std::span<ob::order_book> shared_native_books() const noexcept
            {
                return parent_->shared_native_books();
            }

            void update_time(clock::time_point ts)
            {
                parent().update_time(ts);
            }

            void set_feed_context(instrument_ptr instr, clock::time_point recv_ts) noexcept
            {
                instr_ = instr;
                recv_ts_ = recv_ts;
            }

            instrument_ptr feed_instrument() const noexcept
            {
                return instr_;
            }

            clock::time_point feed_recv_ts() const noexcept
            {
                return recv_ts_;
            }

        private:
            friend replay_bridge;
            parent_type* parent_;
            instrument_ptr instr_;
            clock::time_point recv_ts_{};
        };

        template <typename Event> void on_response(const Event& event)
        {
            auto& ctx = nom::ctx(this);
            // Timers fired by time_originator must still see the previous parent context.
            if constexpr (std::derived_from<Event, distinct_event_tag>)
                ctx.parent_->set_feed_context(ctx.feed_instrument(), ctx.feed_recv_ts());
            parent_type::relay::pass_response(ctx.parent_, event);
        }
    };
} // namespace nom::detail

export namespace nom
{
    template <typename Traits> struct sim_feed_handler;

    // The integrated parent supplies records directly to the exchange relay.
    template <typename Traits, exchange Exchange> struct sim_exchange_feed_handler<sim_feed_handler<Traits>, Exchange>
    {
        using feed_traits = detail::sim_feed_assembly_traits<Exchange>;

        struct assembly : nom::assembly<assembly,
                                        detail::replay_bridge,
                                        feed_traits::template ob_builder,
                                        nom::sim::time_originator,
                                        feed_traits::template feed_parser>
        {
            using parent = sim_feed_handler<Traits>;
            static constexpr nom::exchange exchange = Exchange;

            struct custom_traits : ob::builder_traits
            {
                static constexpr bool shared_native_books = true;
                static constexpr bool emit_ob_level_updates = true;
            };
        };

        using feed = nom::relay<assembly>;
    };
} // namespace nom

namespace nom::detail
{
    template <typename Parent, typename SupportedFeeds> class feed_holder;

    template <typename Parent, exchange... Exchanges> class feed_holder<Parent, sim_supported_feeds<Exchanges...>>
    {
        template <exchange Exchange> using feed = typename sim_exchange_feed_handler<Parent, Exchange>::feed;

    public:
        feed_holder(Parent* owner, const sim_feed_handler_config& config)
        {
            (init_feed<Exchanges>(owner, config), ...);
        }

        void visit(exchange target, auto&& action)
        {
            if (!(visit_feed<Exchanges>(target, action) || ...))
                throw std::invalid_argument(std::format("No simulated feed for {}", enum_to_string(target)));
        }

    private:
        template <exchange Exchange> void init_feed(Parent* owner, const sim_feed_handler_config& config)
        {
            if (config.feeds.contains(Exchange))
                std::get<std::optional<feed<Exchange>>>(feeds_).emplace(owner);
        }

        template <exchange Exchange> bool visit_feed(exchange target, auto& action)
        {
            if (target != Exchange)
                return false;
            auto& child = std::get<std::optional<feed<Exchange>>>(feeds_);
            if (!child)
                return false;
            action(*child);
            return true;
        }

        std::tuple<std::optional<feed<Exchanges>>...> feeds_;
    };
} // namespace nom::detail
