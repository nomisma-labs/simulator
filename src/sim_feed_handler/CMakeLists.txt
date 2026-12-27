# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(sim_feed_handler IMPORT_STD
    MODULES sim_feed_handler.cppm sim_traits.cppm sim_feed_detail.cppm
        sim_feeder_config.cppm sim_feeder.cppm
        sim_feed_handler_bridge.cppm sim_feed_input.cppm sim_exchange_feed_handler.cppm
        sim_feed_handler_config.cppm replay_feeds.cppm sim_feed_handler_node.cppm
    PUBLIC_DEPS nom::app nom::asio_comm nom::base_headers nom::core nom::feed_handler nom::market nom::md nom::simulator)
