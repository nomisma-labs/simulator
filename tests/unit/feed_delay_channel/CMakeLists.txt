# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_c2test(feed_delay_channel IMPORT_STD
    SOURCES feed_delay_channel_test.cxx replay_test.cxx
    DEPS nom::app nom::simulator)
