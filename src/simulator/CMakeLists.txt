# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

nom_lib(simulator IMPORT_STD
    MODULES simulator.cppm event_scheduler.cppm timer.cppm time_service.cppm orig_time_catcher.cppm
    SOURCES event_scheduler.cpp
    PUBLIC_DEPS nom::core)

nom_install_package(TARGETS simulator DEPENDENCIES "nom_core 0.7.5")
