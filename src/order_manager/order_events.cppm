// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <base/util/enum.h>

export module nom.order_manager:order_events;

import std;
import nom.core;
import nom.feed_handler;
import nom.market;

export namespace nom
{
    using order_id = std::uint64_t;

    NOM_ENUM(execution_type, std::uint8_t, accepted, rejected, fill, cancelled, cancel_rejected)

    namespace event
    {
        struct place_limit
        {
            order_id id;
            inst_id instrument_id;
            nom::side side;
            ob::price price;
            ob::qty qty;
        };

        struct cancel_order
        {
            order_id id;
            inst_id instrument_id;
        };

        // One ID identifies the order across instruments and both directions of the gateway.
        struct execution_report
        {
            order_id id;
            execution_type type;
            clock::time_point exchange_time;
            ob::qty fill_qty{};
            ob::price fill_price{};
        };
    } // namespace event
} // namespace nom
