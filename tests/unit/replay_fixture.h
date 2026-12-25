// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#pragma once

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;

namespace
{
    using namespace nom;

    template <typename Traits> struct observer
    {
        struct context_mixin
        {
            std::optional<clock::hour_point> start_time;
            std::vector<clock::time_point> records;
            std::optional<clock::time_point> last_recv_ts;
        };

        void on_response(const event::sim::feed_started& start)
        {
            auto& ctx = nom::ctx(this);
            REQUIRE_FALSE(ctx.start_time);
            ctx.start_time = start.start_time;
        }

        void on_response(const event::market_data& record)
        {
            auto& ctx = nom::ctx(this);
            REQUIRE(ctx.start_time);
            REQUIRE_FALSE(ctx.last_recv_ts);
            ctx.records.push_back(record.recv_ts);
        }

        void on_response(const event::sim::feed_finished& finish)
        {
            auto& ctx = nom::ctx(this);
            REQUIRE_FALSE(ctx.last_recv_ts);
            REQUIRE_FALSE(ctx.records.empty());
            CHECK(finish.last_recv_ts == ctx.records.back());
            ctx.last_recv_ts = finish.last_recv_ts;
        }
    };

    struct replay_settings
    {
        cfg_vector<instrument> instruments{{{}, symbol{"okx_spot.BTC-USDT"}, {0.1}, {1e-8}, {1e-5}},
                                           {{}, symbol{"okx_spot.ETH-USDT"}, {0.01}, {1e-6}, {1e-4}}};
    };

    struct capture_files
    {
        std::filesystem::path folder =
            std::filesystem::temp_directory_path() / std::format("nom_feeder_{}", clock::ts());

        capture_files()
        {
            REQUIRE(std::filesystem::create_directory(folder));
            std::filesystem::create_directory(folder / "meta");
            std::ofstream(folder / "meta/index.json")
                << R"({"files":[{"symbol":"BTC-USDT","path":"btc.dat"},{"symbol":"ETH-USDT","path":"eth.dat"}]})";
        }

        ~capture_files()
        {
            std::error_code error;
            std::filesystem::remove_all(folder, error);
        }
    };
} // namespace
