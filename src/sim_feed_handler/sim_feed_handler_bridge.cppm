// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <json_config/nlohmann_json.h>

export module nom.sim_feed_handler:sim_feed_handler_bridge;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;

export namespace nom::detail
{
    template <typename Traits> struct sim_feed_handler_bridge
    {
        using parent_type = typename Traits::parent;
        using feed_config = typename Traits::feed_config;

        class context_mixin
        {
        public:
            context_mixin(parent_type* owner, const jcfg::raw_config& config)
            try : parent_(owner), config_(config.get<feed_config>())
            {
                if (const auto result = config_.validate(); !result)
                    throw std::invalid_argument(
                        std::format("/feed_handler/{}{}", enum_to_string(Traits::exchange), result.error()));
            }
            catch (const nlohmann::json::exception& error)
            {
                throw std::invalid_argument(
                    std::format("/feed_handler/{}: {}", enum_to_string(Traits::exchange), error.what()));
            }

            auto& parent() const noexcept
            {
                return nom::ctx(parent_);
            }

            const feed_config& cfg() const noexcept
            {
                return config_;
            }

            const auto& instruments() const noexcept
            {
                return parent().instruments();
            }

            void register_feed(exchange target, const auto& deliver)
            {
                parent().register_feed(target, deliver);
            }

            std::span<ob::order_book> shared_native_books() const noexcept
            {
                return parent_->shared_native_books();
            }

            void update_time(clock::time_point ts)
            {
                parent().update_time(ts);
            }

        private:
            friend sim_feed_handler_bridge;
            parent_type* parent_;
            feed_config config_;
        };

        template <typename Event> void on_response(const Event& event)
        {
            auto& ctx = nom::ctx(this);
            if constexpr (std::derived_from<Event, distinct_event_tag>)
                ctx.parent_->set_feed_context(ctx.feed_instrument(), ctx.feed_recv_ts());
            parent_type::relay::pass_response(ctx.parent_, event);
        }
    };
} // namespace nom::detail
