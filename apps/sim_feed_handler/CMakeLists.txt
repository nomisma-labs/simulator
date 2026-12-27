# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

# The library already owns the sim_feed_handler target.
nom_app(sim_feed_handler_app IMPORT_STD SOURCES main.cpp
    DEPS nom::app nom::core nom::feed_handler nom::market nom::sim_feed_handler nom::simulator)
if(TARGET sim_feed_handler_app)
    set_target_properties(sim_feed_handler_app PROPERTIES OUTPUT_NAME sim_feed_handler)
endif()
