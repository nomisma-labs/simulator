# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator_account_manager IMPORT_STD
    MODULES account_manager.cppm config.cppm
    SOURCES account_manager.cpp
    PUBLIC_DEPS nom::app nom::simulator_order_manager Boost::headers)
