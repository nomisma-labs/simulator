# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Nomisma-Labs-Proprietary

nom_app(sim_okx_feeder IMPORT_STD SOURCES main.cpp DEPS nom::app nom::core nom::feed_handler nom::market nom::simulator)
