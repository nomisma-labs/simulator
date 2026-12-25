# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator_strategy IMPORT_STD
    MODULES strategy.cppm
    PUBLIC_DEPS nom::simulator nom::simulator_order_manager)
