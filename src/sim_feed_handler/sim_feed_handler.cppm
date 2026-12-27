// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.sim_feed_handler;

export import :sim_traits;
export import :sim_feed_detail;
export import :sim_feeder_config;
export import :sim_feeder;
export import :sim_feed_handler_bridge;
export import :sim_feed_input;
export import :sim_exchange_feed_handler;
export import :sim_feed_handler_config;
export import :replay_feeds;
export import :sim_feed_handler_node;
