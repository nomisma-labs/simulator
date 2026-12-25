// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#pragma once

import std;
import nom.core;
import nom.feed_handler;
import nom.market;

namespace
{
    using namespace nom;

    struct settings
    {
        cfg_vector<instrument> instruments{
            {{}, symbol{"okx_perp.BTC-USDT-SWAP"}, {0.1}, {0.01}, {0.01}},
            {{}, symbol{"okx_spot.BTC-USDT"}, {0.1}, {1e-8}, {1e-5}},
        };
        feed_handler_config feed_handler;

        std::expected<void, std::string> validate() const
        {
            return feed_handler.validate(instruments);
        }
    };

    // The log outlives the assembly, including when a feed constructor throws.
    struct feed_log
    {
        std::vector<exchange> initialized, started, checked, stopped, destroyed;
        std::vector<std::uintptr_t> addresses;
        std::optional<exchange> fail_on;
        std::function<void()> on_start;
    };

    struct probe_config : settings
    {
        feed_log& log;
    };
} // namespace
