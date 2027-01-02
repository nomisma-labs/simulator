# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator_exchange_simulator IMPORT_STD
    MODULES exchange_simulator.cppm
    PUBLIC_DEPS nom::simulator_order_manager)
