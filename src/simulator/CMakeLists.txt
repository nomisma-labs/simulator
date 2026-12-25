# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator IMPORT_STD
    MODULES simulator.cppm event_scheduler.cppm timer.cppm time_service.cppm time_originator.cppm
        feed_delay_channel.cppm order_events.cppm
    SOURCES event_scheduler.cpp
    PUBLIC_DEPS nom::core nom::feed_handler Boost::headers)
