# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_app(sim_feeder IMPORT_STD SOURCES main.cpp
    DEPS nom::app nom::core nom::feed_handler nom::market nom::md nom::sim_feed_handler nom::simulator)
