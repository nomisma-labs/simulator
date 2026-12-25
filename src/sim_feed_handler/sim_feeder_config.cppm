// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <json_config/nlohmann_json.h>

export module nom.sim_feed_handler:sim_feeder_config;

import std;
import nom.core;
import nom.market;

export namespace nom
{
    struct sim_feeder_config
    {
        // Qualified symbols map directly to capture folders.
        std::map<symbol, cfg_path> feeds;
        // Whole minutes or hours from the first receive timestamp, e.g. "15m" or "2h".
        cfg_optional<cfg_string> stop_after;
        // Absent or null replays at full speed. 1.0 follows the recorded receive times.
        cfg_optional<cfg_double> run_speed;

        std::expected<void, std::string> validate() const
        {
            if (run_speed && (!std::isfinite(run_speed->get()) || *run_speed <= 0))
                return std::unexpected("/run_speed: expected a finite positive number");
            if (feeds.empty())
                return std::unexpected(": at least one symbol is required");
            for (const auto& [symbol, folder] : feeds)
                if (folder.path.empty())
                    return std::unexpected("/" + nlohmann::json(symbol).get<std::string>() + ": empty feed folder");
            return validate_stop_after();
        }

        friend std::true_type nom_config_type(sim_feeder_config*)
        {
            return {};
        }

        friend void to_json(nlohmann::json& document, const sim_feeder_config& config)
        {
            document = nlohmann::json::object();
            if (config.run_speed)
                document["run_speed"] = *config.run_speed;
            if (config.stop_after)
                document["stop_after"] = *config.stop_after;
            for (const auto& [symbol, folder] : config.feeds)
                document[nlohmann::json(symbol).get<std::string>()] = folder;
        }

        friend void from_json(const nlohmann::json& document, sim_feeder_config& config)
        {
            sim_feeder_config parsed;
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
                    parsed.feeds.emplace(symbol(name), value.get<cfg_path>());
            }
            // Reject invalid strings during mapping so --set can retry null as a JSON value.
            if (const auto valid = parsed.validate_stop_after(); !valid)
                throw std::invalid_argument("/sim_feeder" + valid.error());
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
