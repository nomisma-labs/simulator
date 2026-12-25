// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <json_config/config.h>

export module nom.order_gateway;

import std;
import nom.core;
import nom.feed_handler;
import nom.simulator;

export namespace nom::sim
{
    struct order_delay_config
    {
        cfg_uint request_us;
        cfg_uint response_us;

        std::expected<void, std::string> validate() const
        {
            constexpr auto max = static_cast<std::uint64_t>(clock::duration::max().count());
            if (request_us > max || response_us > max - request_us)
                return std::unexpected("round trip exceeds the clock duration range");
            return {};
        }
    };
    NOM_JCONFIG(order_delay_config, request_us, response_us)

    template <typename Traits> class order_delay_channel
    {
        using relay = nom::relay<Traits>;
        using request = std::variant<event::place_limit, event::cancel_order>;

        // Each direction has a fixed delay, so deadlines stay in FIFO order.
        template <typename Message> struct delay_queue
        {
            struct pending
            {
                clock::time_point due;
                Message value;
            };

            timer alarm;
            clock::duration delay;
            std::deque<pending> messages{};

            void push(clock::time_point now, const Message& value)
            {
                if (now >= clock::time_point::max() - delay)
                    throw std::overflow_error("Invalid order delivery deadline");
                messages.emplace_back(now + delay, value);
                if (messages.size() == 1)
                    alarm.arm_at(messages.front().due);
            }

            Message pop()
            {
                auto value = std::move(messages.front().value);
                messages.pop_front();
                if (!messages.empty())
                    alarm.arm_at(messages.front().due);
                return value;
            }
        };

    public:
        order_delay_channel()
            : requests_{
                  nom::ctx(this).create_timer("order_requests"),
                  clock::duration{static_cast<clock::duration::rep>(nom::ctx(this).cfg().order_delay.request_us)}},
              responses_{
                  nom::ctx(this).create_timer("order_responses"),
                  clock::duration{static_cast<clock::duration::rep>(nom::ctx(this).cfg().order_delay.response_us)}}
        {
            requests_.alarm.set_callback(
                [this]
                { std::visit([this](const auto& order) { relay::pass_request(this, order); }, requests_.pop()); });
            responses_.alarm.set_callback([this] { relay::pass_response(this, responses_.pop()); });
        }

        void on_request(const event::place_limit& order)
        {
            requests_.push(nom::ctx(this).current_time(), order);
        }

        void on_request(const event::cancel_order& cancel)
        {
            requests_.push(nom::ctx(this).current_time(), cancel);
        }

        void on_response(const event::execution_report& report)
        {
            responses_.push(nom::ctx(this).current_time(), report);
        }

        void on_response(const event::sim::feed_finished& event)
        {
            // The time service delivers final market data through the cutoff and advances one tick past it.
            relay::pass_response(this, event);
            if (requests_.messages.empty() && responses_.messages.empty())
                return;

            // Allow one round trip for orders triggered by that data, without draining unrelated future timers.
            auto& ctx = nom::ctx(this);
            const auto round_trip = requests_.delay + responses_.delay;
            if (ctx.current_time() > clock::time_point::max() - round_trip)
                throw std::overflow_error("Invalid order replay cutoff");
            ctx.update_time(ctx.current_time() + round_trip);
            if (!requests_.messages.empty() || !responses_.messages.empty())
                throw std::runtime_error("Orders still in transit after the final round trip");
        }

    private:
        delay_queue<request> requests_;
        delay_queue<event::execution_report> responses_;
    };
} // namespace nom::sim
