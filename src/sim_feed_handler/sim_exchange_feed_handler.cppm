// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <json_config/config.h>

export module nom.sim_feed_handler:sim_exchange_feed_handler;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;
import :sim_feed_handler_bridge;
import :sim_feed_input;
import :sim_traits;

export namespace nom
{
    // The section enables this child. All capture paths belong to sim_feeder.
    struct sim_feed_config
    {
        std::expected<void, std::string> validate() const noexcept
        {
            return {};
        }
    };
    NOM_JCONFIG(sim_feed_config)
} // namespace nom

namespace nom::detail
{
    template <exchange Exchange> struct sim_feed_assembly_traits;

    template <exchange Exchange>
        requires(Exchange == exchange::okx_spot || Exchange == exchange::okx_perp)
    struct sim_feed_assembly_traits<Exchange>
    {
        template <typename Traits> using ob_builder = okx::ob_builder<Traits>;
        template <typename Traits> using feed_parser = okx::feed_parser<Traits>;
    };

    template <exchange Exchange>
        requires(Exchange == exchange::deribit_spot || Exchange == exchange::deribit_perp)
    struct sim_feed_assembly_traits<Exchange>
    {
        template <typename Traits> using ob_builder = deribit::ob_builder<Traits>;
        template <typename Traits> using feed_parser = deribit::feed_parser<Traits>;
    };

    template <exchange Exchange>
        requires(Exchange == exchange::coinbase_spot || Exchange == exchange::coinbase_perp)
    struct sim_feed_assembly_traits<Exchange>
    {
        template <typename Traits> using ob_builder = coinbase::ob_builder<Traits>;
        template <typename Traits> using feed_parser = coinbase::feed_parser<Traits>;
    };

    template <exchange Exchange>
        requires(Exchange == exchange::crypto_com_spot || Exchange == exchange::crypto_com_perp)
    struct sim_feed_assembly_traits<Exchange>
    {
        template <typename Traits> using ob_builder = crypto_com::ob_builder<Traits>;
        template <typename Traits> using feed_parser = crypto_com::feed_parser<Traits>;
    };

    template <exchange Exchange>
        requires(Exchange == exchange::htx_spot || Exchange == exchange::htx_perp)
    struct sim_feed_assembly_traits<Exchange>
    {
        template <typename Traits> using ob_builder = htx::ob_builder<Traits>;
        template <typename Traits> using feed_parser = htx::feed_parser<Traits>;
    };

    template <typename Traits> struct sim_feed
    {
        using parent_traits = typename Traits::parent;
        using feed_traits = typename Traits::feed;

        struct assembly : nom::assembly<assembly,
                                        sim_feed_handler_bridge,
                                        feed_traits::template ob_builder,
                                        nom::sim::time_originator,
                                        feed_traits::template feed_parser,
                                        sim_feed_input>
        {
            using parent = feed_handler<parent_traits>;
            static constexpr nom::exchange exchange = Traits::exchange;
            using feed_config = sim_feed_config;

            struct custom_traits : event_suppressors, ob::builder_traits
            {
                static constexpr bool shared_native_books = true;
                static constexpr bool emit_ob_level_updates = true;
                using suppressed_requests =
                    apply_custom_traits_t<parent_traits, event_suppressors>::suppressed_requests;
            };
        };

        using feed = nom::relay<assembly>;
    };
} // namespace nom::detail

export namespace nom
{
    template <typename ParentTraits, exchange Exchange> struct sim_feed_traits
    {
        static constexpr nom::exchange exchange = Exchange;
        using parent = ParentTraits;
        using feed = detail::sim_feed_assembly_traits<Exchange>;
    };

    template <typename ParentTraits, exchange Exchange>
    struct sim_exchange_feed_handler : detail::sim_feed<sim_feed_traits<ParentTraits, Exchange>>
    {
    };
} // namespace nom
