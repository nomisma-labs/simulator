// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <json_config/config.h>

export module nom.account_manager:config;

import std;
import nom.json_config;
import nom.market;

export namespace nom::sim
{
    struct instrument_balance_config
    {
        cfg_string base_asset;
        cfg_string quote_asset;
        cfg_double base_balance;
        cfg_double quote_balance;
    };
    NOM_JCONFIG(instrument_balance_config, base_asset, quote_asset, base_balance, quote_balance)

    struct account_manager_config
    {
        cfg_string reporting_asset;
        cfg_map<cfg_double> conversion_rates;
        std::map<symbol, instrument_balance_config> balances;

        std::expected<void, std::string> validate(std::span<const instrument> instruments) const;

        friend std::true_type nom_config_type(account_manager_config*)
        {
            return {};
        }
        friend void from_json(const nlohmann::json& document, account_manager_config& config);
        friend void to_json(nlohmann::json& document, const account_manager_config& config);
    };
} // namespace nom::sim
