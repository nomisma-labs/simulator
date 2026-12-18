# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_app(sim_okx_feeder
    IMPORT_STD
    SOURCES main.cpp
    DEPS nom::app nom::core nom::feed_handler nom::market nom::simulator)


#set_property(
#    TARGET simulator sim_okx_feeder
#    PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE
#)
