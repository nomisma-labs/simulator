# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_c2test(sim_feed_handler_tests IMPORT_STD
    SOURCES sim_feeder_test.cxx sim_exchange_feed_handler_test.cxx sim_feed_handler_test.cxx
    DEPS nom::sim_feed_handler)
