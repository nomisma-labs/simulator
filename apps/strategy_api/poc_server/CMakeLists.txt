# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_app(poc_server IMPORT_STD BUILD_FOR complete
    SOURCES main.cpp telemetry.cpp websocket.cpp control.cpp
    DEPS nom::simulator_strategy_wire Boost::headers
        nom::app nom::core nom::feed_handler nom::market nom::simulator
        nom::simulator_order_manager nom::simulator_account_manager nom::simulator_order_gateway
        nom::simulator_exchange_simulator)
if(TARGET poc_server)
    target_sources(poc_server PRIVATE FILE_SET CXX_MODULES FILES websocket.cppm telemetry.cppm)
endif()
