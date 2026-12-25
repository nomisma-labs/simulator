// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#pragma once

import std;
import nom.feed_handler;
import nom.market;
import nom.sim_feed_handler;

inline std::expected<void, std::string> validate_sim_feeds(std::span<const nom::instrument> instruments,
                                                           const nom::sim_feeder_config& sim_feeder,
                                                           const nom::feed_handler_config& feed_handler)
{
    if (const auto result = nom::validate_instruments(instruments); !result)
        return std::unexpected("/instruments: " + result.error());
    if (const auto result = sim_feeder.validate(); !result)
        return std::unexpected("/sim_feeder" + result.error());

    for (const auto& symbol : sim_feeder.feeds | std::views::keys)
    {
        if (std::ranges::find(instruments, symbol, &nom::instrument::symbol) == instruments.end())
        {
            std::ostringstream error;
            error << "/sim_feeder/" << symbol << " is missing from /instruments";
            return std::unexpected(std::move(error).str());
        }
        if (!feed_handler.feeds.contains(symbol.exchange))
            return std::unexpected(std::format("/feed_handler/{}: missing branch for sim_feeder input",
                                               nom::enum_to_string(symbol.exchange)));
    }

    for (const auto& [exchange, raw] : feed_handler)
    {
        const auto name = nom::enum_to_string(exchange);
        if (!nom::simulated_feeds::contains(exchange))
            return std::unexpected(std::format("/feed_handler/{}: unsupported simulated feed", name));
        if (!raw.config.is_object())
            return std::unexpected(std::format("/feed_handler/{}: expected an object", name));
        if (std::ranges::none_of(sim_feeder.feeds | std::views::keys,
                                 [exchange](const auto& symbol) { return symbol.exchange == exchange; }))
            return std::unexpected(std::format("/feed_handler/{}: no matching /sim_feeder input", name));
    }
    return {};
}
