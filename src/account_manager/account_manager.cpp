// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <boost/decimal/charconv.hpp>
#include <json_config/nlohmann_json.h>
#include <spd_logger/logging.h>

module nom.account_manager;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.order_manager;
import nom.simulator;
import :config;

namespace nom::sim
{
    namespace detail
    {
        std::string number(account_amount value)
        {
            char text[64];
            const auto [end, error] = boost::decimal::to_chars(text, std::end(text), value);
            if (error != std::errc{})
                throw std::system_error(std::make_error_code(error), "Formatting account amount");
            return {text, end};
        }
    } // namespace detail

    void from_json(const nlohmann::json& document, account_manager_config& config)
    {
        account_manager_config parsed;
        document.at("reporting_asset").get_to(parsed.reporting_asset);
        if (document.contains("conversion_rates"))
            document.at("conversion_rates").get_to(parsed.conversion_rates);
        for (const auto& [name, balance] : document.at("balances").get_ref<const nlohmann::json::object_t&>())
            parsed.balances.emplace(symbol{name}, balance.get<instrument_balance_config>());
        config = std::move(parsed);
    }

    void to_json(nlohmann::json& document, const account_manager_config& config)
    {
        document = nlohmann::json::object();
        document["reporting_asset"] = config.reporting_asset;
        document["conversion_rates"] = config.conversion_rates;
        auto& balances = document["balances"] = nlohmann::json::object();
        for (const auto& [instrument, balance] : config.balances)
            balances[nlohmann::json(instrument).get<std::string>()] = balance;
    }

    std::expected<void, std::string> account_manager_config::validate(std::span<const instrument> instruments) const
    {
        if (reporting_asset.empty())
            return std::unexpected("/account_manager/reporting_asset: expected a currency");
        for (const auto& [asset, rate] : conversion_rates)
        {
            if (asset.empty() || !std::isfinite(rate) || rate <= 0 || (asset == reporting_asset && rate != 1))
                return std::unexpected("/account_manager/conversion_rates/" + asset +
                                       ": expected a positive rate, 1 for the reporting asset");
        }
        for (const auto& instr : instruments)
        {
            const auto path = "/account_manager/balances/" + nlohmann::json(instr.symbol).get<std::string>();
            const auto it = balances.find(instr.symbol);
            if (it == balances.end())
                return std::unexpected(path + ": missing instrument balance");
            const auto& b = it->second;
            if (b.base_asset.empty() || b.quote_asset.empty() || b.base_asset == b.quote_asset)
                return std::unexpected(path + ": expected distinct base and quote assets");
            if (!std::isfinite(b.base_balance) || b.base_balance < 0)
                return std::unexpected(path + "/base_balance: expected a finite nonnegative amount");
            if (!std::isfinite(b.quote_balance) || b.quote_balance < 0)
                return std::unexpected(path + "/quote_balance: expected a finite nonnegative amount");
            if (b.quote_asset != reporting_asset && !conversion_rates.contains(b.quote_asset))
                return std::unexpected("/account_manager/conversion_rates/" + b.quote_asset +
                                       ": missing conversion to " + reporting_asset);
        }
        if (balances.size() != instruments.size())
            return std::unexpected("/account_manager/balances: unexpected instrument");
        return {};
    }

    std::optional<account_amount> instrument_account::pnl() const
    {
        if (first_mid == 0 && (base.initial != 0 || base.total != 0))
            return std::nullopt;
        return (quote.total - quote.initial + base.total * last_mid - base.initial * first_mid) * rate;
    }

    namespace detail
    {
        std::vector<instrument_account> make_accounts(const account_manager_config& config,
                                                      const std::vector<instrument>& instruments)
        {
            if (const auto valid = config.validate(instruments); !valid)
                throw std::invalid_argument(valid.error());

            std::vector<instrument_account> accounts;
            accounts.reserve(instruments.size());
            for (const auto& instr : instruments)
            {
                const auto& b = config.balances.at(instr.symbol);
                const auto rate =
                    b.quote_asset == config.reporting_asset ? 1.0 : config.conversion_rates.at(b.quote_asset).get();
                accounts.push_back({{b.base_asset, account_amount{b.base_balance.get()}},
                                    {b.quote_asset, account_amount{b.quote_balance.get()}},
                                    account_amount{rate}});
            }
            return accounts;
        }

        void settle(instrument_account& account, const order& current, const event::execution_report& report)
        {
            const bool buy = current.side == side::buy;
            auto& funds = buy ? account.quote : account.base;
            const auto per_unit = buy ? account_amount{current.price} : account_amount{1};
            switch (report.type)
            {
            case execution_type::accepted:
            case execution_type::cancel_rejected:
                break;
            case execution_type::cancelled:
            case execution_type::rejected:
                funds.locked -= per_unit * account_amount{current.remaining};
                break;
            case execution_type::fill:
            {
                if (!(report.fill_qty > 0 && report.fill_qty <= current.remaining && report.fill_price > 0 &&
                      isfinite(report.fill_price) &&
                      (buy ? report.fill_price <= current.price : report.fill_price >= current.price)))
                    throw std::logic_error("Invalid account fill");
                const account_amount qty{report.fill_qty};
                // Release at the limit and pay at the fill price, returning any price improvement.
                funds.locked -= per_unit * qty;
                const auto signed_qty = buy ? qty : -qty;
                account.base.total += signed_qty;
                account.quote.total -= signed_qty * account_amount{report.fill_price};
                break;
            }
            }
        }

        void log_accounts(clock::time_point now,
                          std::span<const instrument> instruments,
                          std::span<const instrument_account> accounts,
                          std::string_view reporting_asset)
        {
            if (!main_logger.should_log(log_level::info))
                return;
            const auto prefix = std::format("sim_time={} report=final", clock::format_utc(now));
            std::optional<account_amount> total{account_amount{0}};
            for (const auto& instr : instruments)
            {
                const auto& account = accounts[instr.id.id];
                for (const auto* funds : {&account.base, &account.quote})
                    LINFO("{} balance {} {} initial={} total={} locked={} available={}",
                          prefix,
                          instr.symbol,
                          funds->asset,
                          number(funds->initial),
                          number(funds->total),
                          number(funds->locked),
                          number(funds->available()));
                const auto pnl = account.pnl();
                const auto marks =
                    account.first_mid == 0
                        ? std::string{}
                        : std::format(" first_mid={} last_mid={}", number(account.first_mid), number(account.last_mid));
                LINFO("{} pnl {} {} {} rate={}{}",
                      prefix,
                      instr.symbol,
                      reporting_asset,
                      pnl ? number(*pnl) : "unavailable",
                      number(account.rate),
                      marks);
                if (total && pnl)
                    *total += *pnl;
                else
                    total.reset();
            }
            LINFO("{} total_pnl {} {}", prefix, reporting_asset, total ? number(*total) : "unavailable");
        }
    } // namespace detail
} // namespace nom::sim
