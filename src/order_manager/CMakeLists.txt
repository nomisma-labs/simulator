# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator_order_manager IMPORT_STD
    MODULES order_manager.cppm order_events.cppm
    PUBLIC_DEPS nom::core nom::feed_handler nom::market)
