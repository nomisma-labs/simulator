// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ == 16
// GCC 16 crashes in nonnull_arg_p when optimizing the imported snprintf wrapper.
#include <cstdio>
#endif

export module nom.sim_feed_handler:sim_feed_detail;

import std;
import nom.core;
import nom.feed_handler;

namespace nom::detail
{
    clock::time_point stop_time(clock::time_point first, std::string_view duration)
    {
        using namespace std::chrono_literals;
        const clock::duration unit = duration.back() == 'h' ? 1h : 1min;
        std::uint64_t count{};
        const auto result = std::from_chars(duration.data(), duration.data() + duration.size() - 1, count);

        // A cutoff beyond the last representable timestamp includes every record.
        const auto last = clock::time_point::max();
        const auto remaining = static_cast<std::uint64_t>(clock::ts(last)) - clock::ts(first);
        if (result.ec != std::errc{} || count > remaining / unit.count())
            return last;
        return clock::from_ts(clock::ts(first) + count * unit.count());
    }

    struct later_stream
    {
        bool operator()(const file_feed_stream* left, const file_feed_stream* right) const noexcept
        {
            if (left->record.recv_ts != right->record.recv_ts)
                return left->record.recv_ts > right->record.recv_ts;
            return left->instr_ptr->id > right->instr_ptr->id;
        }
    };

    using stream_queue = std::priority_queue<file_feed_stream*, std::vector<file_feed_stream*>, later_stream>;
} // namespace nom::detail
