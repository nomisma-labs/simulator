# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

nom_c2test(event_scheduler IMPORT_STD
    SOURCES event_scheduler_test.cxx callback_test.cxx timeline_test.cxx limits_test.cxx
    DEPS nom::simulator)
