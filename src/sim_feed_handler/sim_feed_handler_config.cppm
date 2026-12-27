// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <json_config/nlohmann_json.h>

export module nom.sim_feed_handler:sim_feed_handler_config;

import std;
import nom.core;
import nom.market;
import :sim_traits;

export namespace nom
{
    struct sim_feed_handler_config
    {
        // Every exchange section maps its qualified symbols to capture folders.
        std::map<exchange, std::map<symbol, cfg_path>> feeds;
        // Whole minutes or hours from the first receive timestamp, e.g. "15m" or "2h".
        cfg_optional<cfg_string> stop_after;
        // Absent or null replays at full speed. 1.0 follows the recorded receive times.
        cfg_optional<cfg_double> run_speed;

        std::expected<void, std::string> validate(std::span<const instrument> instruments) const
        {
            if (run_speed && (!std::isfinite(run_speed->get()) || *run_speed <= 0))
                return std::unexpected("/run_speed: expected a finite positive number");
            if (feeds.empty())
                return std::unexpected(": at least one symbol is required");
            for (const auto& [exchange, symbols] : feeds)
            {
                const auto name = enum_to_string(exchange);
                if (!simulated_feeds::contains(exchange))
                    return std::unexpected(std::format("/{}: unsupported simulated feed", name));
                if (symbols.empty())
                    return std::unexpected(std::format("/{}: at least one symbol is required", name));
                for (const auto& [symbol, folder] : symbols)
                {
                    const auto path = std::format("/{}/{}.{}", name, enum_to_string(symbol.exchange), symbol.name);
                    if (symbol.exchange != exchange)
                        return std::unexpected(path + ": symbol belongs to a different exchange");
                    if (folder.path.empty())
                        return std::unexpected(path + ": empty feed folder");
                    if (std::ranges::find(instruments, symbol, &instrument::symbol) == instruments.end())
                        return std::unexpected(path + " is missing from /instruments");
                }
            }
            return validate_stop_after();
        }

        friend std::true_type nom_config_type(sim_feed_handler_config*)
        {
            return {};
        }

        friend void to_json(nlohmann::json& document, const sim_feed_handler_config& config)
        {
            document = nlohmann::json::object();
            document["run_speed"] = config.run_speed;
            document["stop_after"] = config.stop_after;
            for (const auto& [exchange, symbols] : config.feeds)
            {
                auto& section = document[enum_to_string(exchange)] = nlohmann::json::object();
                for (const auto& [symbol, folder] : symbols)
                    section[nlohmann::json(symbol).get<std::string>()] = folder;
            }
        }

        friend void from_json(const nlohmann::json& document, sim_feed_handler_config& config)
        {
            sim_feed_handler_config parsed;
            for (const auto& [name, value] : document.get_ref<const nlohmann::json::object_t&>())
            {
                if (name == "run_speed")
                {
                    if (!value.is_null())
                        parsed.run_speed = value.get<cfg_double>();
                }
                else if (name == "stop_after")
                {
                    if (!value.is_null())
                        parsed.stop_after = value.get<cfg_string>();
                }
                else
                {
                    const auto target = to_exchange(name);
                    if (target == exchange::invalid)
                        throw std::invalid_argument("/sim_feed_handler/" + name + ": unknown exchange");
                    auto& symbols = parsed.feeds[target];
                    for (const auto& [key, folder] : value.get_ref<const nlohmann::json::object_t&>())
                        symbols.emplace(symbol(key), folder.get<cfg_path>());
                }
            }
            // Reject invalid strings during mapping so --set can retry null as a JSON value.
            if (const auto valid = parsed.validate_stop_after(); !valid)
                throw std::invalid_argument("/sim_feed_handler" + valid.error());
            config = std::move(parsed);
        }

    private:
        std::expected<void, std::string> validate_stop_after() const
        {
            if (!stop_after)
                return {};
            const auto& text = *stop_after;
            if (text.size() < 2 || text.front() == '0' || (text.back() != 'm' && text.back() != 'h') ||
                text.find_first_not_of("0123456789") != text.size() - 1)
                return std::unexpected("/stop_after: expected positive whole minutes or hours, e.g. 5m or 1h");
            return {};
        }
    };
} // namespace nom
