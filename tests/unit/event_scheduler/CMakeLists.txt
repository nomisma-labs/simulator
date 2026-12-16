# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

nom_c2test(event_scheduler IMPORT_STD
    SOURCES event_scheduler_test.cxx callback_test.cxx timeline_test.cxx
    DEPS nom::simulator)
