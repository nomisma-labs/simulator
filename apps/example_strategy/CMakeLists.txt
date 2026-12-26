# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_app(example_strategy IMPORT_STD
    SOURCES main.cpp
    DEPS nom::app nom::core nom::feed_handler nom::market nom::sim_feed_handler nom::simulator
        nom::simulator_order_manager nom::simulator_account_manager nom::simulator_order_gateway
        nom::simulator_exchange_simulator nom::simulator_strategy)
