# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_c2test(orders IMPORT_STD SOURCES orders_test.cxx
    DEPS nom::sim_core nom::simulator_order_manager nom::simulator_account_manager nom::simulator_order_gateway
        nom::simulator_exchange_simulator)
