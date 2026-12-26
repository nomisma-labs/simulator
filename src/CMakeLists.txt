# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: MIT
#
# One subdirectory per library (docs/kit/howto.md#a-library).

add_subdirectory(simulator)
add_subdirectory(sim_feed_handler)
add_subdirectory(order_manager)
add_subdirectory(account_manager)
add_subdirectory(order_gateway)
add_subdirectory(exchange_simulator)
add_subdirectory(strategy)

nom_install_package(
    TARGETS simulator sim_feed_handler simulator_order_manager simulator_order_gateway
        simulator_account_manager simulator_exchange_simulator simulator_strategy
    DEPENDENCIES "nom_core 0.9.0" "feed_handler 0.14.0" Boost)
