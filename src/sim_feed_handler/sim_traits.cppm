// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

export module nom.sim_feed_handler:sim_traits;

import nom.feed_handler;
import nom.market;

export namespace nom
{
    template <typename ParentTraits, exchange Exchange> struct sim_exchange_feed_handler;

    template <exchange... Exchanges> struct sim_supported_feeds : supported_feeds<Exchanges...>
    {
        template <typename ParentTraits, exchange Exchange>
        using feed = typename sim_exchange_feed_handler<ParentTraits, Exchange>::feed;
    };

    using simulated_feeds = sim_supported_feeds<exchange::okx_spot,
                                                exchange::okx_perp,
                                                exchange::deribit_spot,
                                                exchange::deribit_perp,
                                                exchange::coinbase_spot,
                                                exchange::coinbase_perp,
                                                exchange::crypto_com_spot,
                                                exchange::crypto_com_perp,
                                                exchange::htx_spot,
                                                exchange::htx_perp>;
} // namespace nom
