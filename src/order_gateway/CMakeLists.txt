# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator_order_gateway IMPORT_STD
    MODULES order_gateway.cppm
    PUBLIC_DEPS nom::simulator_order_manager nom::sim_core)
