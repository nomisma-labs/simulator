# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_lib(simulator IMPORT_STD
    MODULES simulator.cppm event_scheduler.cppm timer.cppm time_service.cppm time_originator.cppm
        feed_delay_channel.cppm
    SOURCES event_scheduler.cpp
    PUBLIC_DEPS nom::core nom::feed_handler Boost::headers)

nom_install_package(TARGETS simulator DEPENDENCIES "nom_core 0.7.5" "feed_handler 0.7.0" Boost)
