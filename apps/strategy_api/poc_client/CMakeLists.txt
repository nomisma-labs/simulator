# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_app(poc_client IMPORT_STD BUILD_FOR complete
    SOURCES main.cpp
    DEPS nom::simulator_strategy_wire Boost::headers Boost::program_options)
