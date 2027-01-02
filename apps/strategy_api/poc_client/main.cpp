// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include "strategy.capnp.h"

#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/program_options.hpp>
#include <capnp/serialize.h>

import std;

namespace
{
    namespace asio = boost::asio;
    namespace ws = boost::beast::websocket;
    namespace options = boost::program_options;
    using tcp = asio::ip::tcp;

    void print_side(std::string_view name, capnp::List<Level>::Reader levels, bool full)
    {
        std::cout << ' ' << name << '[' << levels.size() << ']';
        for (const auto level : levels)
        {
            std::cout << ' ' << level.getPrice().cStr() << 'x' << level.getQuantity().cStr();
            if (!full)
                break;
        }
    }

    void print_snapshot(Snapshot::Reader view, bool full, std::uint64_t& cursor)
    {
        std::cout << "run=" << view.getRunId() << " revision=" << view.getRevision()
                  << " status=" << kj::str(view.getStatus()).cStr() << " book_us=" << view.getBookTimeUs() << ' '
                  << view.getSymbol().cStr();
        print_side("bids", view.getBids(), full);
        print_side("asks", view.getAsks(), full);
        std::cout << " last_order_seq=" << view.getLastOrderSeq() << '\n';
        if (view.hasAccount())
        {
            const auto account = view.getAccount();
            for (const auto funds : {account.getBase(), account.getQuote()})
                std::cout << "  " << funds.getAsset().cStr() << " total=" << funds.getTotal().cStr()
                          << " available=" << funds.getAvailable().cStr() << " locked=" << funds.getLocked().cStr()
                          << '\n';
            std::cout << "  equity=" << (view.hasEquity() ? view.getEquity().cStr() : "unavailable")
                      << " pnl=" << (view.hasPnl() ? view.getPnl().cStr() : "unavailable") << " "
                      << view.getReportingAsset().cStr() << " config_version=" << view.getConfigVersion() << '\n';
        }
        for (const auto event : view.getOrders())
        {
            if (event.getSeq() > cursor + 1)
                std::cerr << "Order history gap: missing " << cursor + 1 << " through " << event.getSeq() - 1 << '\n';
            if (event.getSeq() <= cursor)
                throw std::runtime_error("Out-of-order report");
            std::cout << "  order " << kj::str(event).cStr() << '\n';
            cursor = event.getSeq();
        }
        if (cursor != view.getLastOrderSeq())
            throw std::runtime_error("Order cursor does not match the snapshot");
        std::cout.flush();
    }

    int receive(const std::string& host, std::uint16_t port, int count, bool full)
    {
        asio::io_context io;
        ws::stream<tcp::socket> socket{io};
        const auto service = std::to_string(port);
        asio::connect(socket.next_layer(), tcp::resolver{io}.resolve(host, service));
        socket.handshake(host + ":" + service, "/");
        socket.read_message_max(1024 * 1024);

        boost::beast::flat_buffer buffer;
        std::uint64_t cursor{};
        for (;;)
        {
            socket.read(buffer);
            if (!socket.got_binary() || !buffer.size() || buffer.size() % sizeof(capnp::word))
                throw std::runtime_error("Expected a binary Cap'n Proto message");

            // A WebSocket buffer does not promise word alignment.
            auto words = kj::heapArray<capnp::word>(buffer.size() / sizeof(capnp::word));
            asio::buffer_copy(asio::buffer(words.begin(), buffer.size()), buffer.data());
            buffer.consume(buffer.size());
            capnp::FlatArrayMessageReader reader{words};
            if (reader.getEnd() != words.end())
                throw std::runtime_error("Trailing bytes after the snapshot");

            const auto view = reader.getRoot<Snapshot>();
            print_snapshot(view, full, cursor);
            const auto status = view.getStatus();
            if (status == Snapshot::Status::FINISHED || status == Snapshot::Status::FAILED ||
                (count > 0 && --count == 0))
            {
                socket.close(ws::close_code::normal);
                return status == Snapshot::Status::FAILED ? 1 : 0;
            }
        }
    }
} // namespace

int main(int argc, char** argv)
{
    try
    {
        options::options_description args("poc_client");
        args.add_options()("help,h", "Show usage")(
            "host", options::value<std::string>()->default_value("127.0.0.1"), "Strategy host")(
            "port", options::value<int>()->default_value(8766), "WebSocket port")(
            "count", options::value<int>()->default_value(0), "Exit after N snapshots (0 follows the replay)")(
            "full", "Print every level on each side");
        options::variables_map parsed;
        options::store(options::parse_command_line(argc, argv, args), parsed);
        options::notify(parsed);
        if (parsed.count("help"))
        {
            std::cout << args << '\n';
            return 0;
        }
        const auto port = parsed["port"].as<int>();
        const auto count = parsed["count"].as<int>();
        if (port < 1 || port > 65535 || count < 0)
            throw std::invalid_argument("Expected port 1..65535 and a non-negative count");
        return receive(parsed["host"].as<std::string>(), port, count, parsed.count("full"));
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
