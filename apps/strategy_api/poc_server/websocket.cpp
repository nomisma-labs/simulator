// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/http/read.hpp>
#include <boost/beast/websocket.hpp>

module sandbox.websocket;

import std;

namespace sandbox
{
    namespace
    {
        namespace asio = boost::asio;
        namespace http = boost::beast::http;
        namespace ws = boost::beast::websocket;
        using tcp = asio::ip::tcp;
        using error_code = boost::system::error_code;
        using namespace std::chrono_literals;

        class viewer : public std::enable_shared_from_this<viewer>
        {
        public:
            viewer(tcp::socket socket, control& commands) : socket_(std::move(socket)), commands_(commands)
            {
                socket_.set_option(ws::stream_base::timeout::suggested(boost::beast::role_type::server));
                socket_.binary(true);
                socket_.read_message_max(16 * 1024);
            }

            void start()
            {
                socket_.next_layer().expires_after(5s);
                http::async_read(socket_.next_layer(),
                                 incoming_,
                                 upgrade_,
                                 [self = shared_from_this()](error_code error, std::size_t)
                                 {
                                     if (!error)
                                         self->handshake();
                                 });
            }

            void publish(const sample& snapshot, std::uint64_t revision, bool final)
            {
                // Skip busy viewers. Their next successful sample covers the intervening orders.
                if (!ready_ || (writing_ && !final))
                    return;
                auto next = snapshot(revision, current_.last_order_seq);
                if (writing_)
                    terminal_ = std::move(next);
                else
                    send(std::move(next), final);
            }

        private:
            void handshake()
            {
                if (!ws::is_upgrade(upgrade_))
                    return;
                const bool commands = upgrade_.target() == "/control";
                if (!commands && upgrade_.target() != "/")
                    return;
                // Browser commands must pass through the gateway's restricted HTTP endpoint.
                if (commands && upgrade_.count(http::field::origin))
                    return;
                socket_.next_layer().expires_never();
                socket_.async_accept(upgrade_,
                                     [self = shared_from_this(), commands](error_code error)
                                     {
                                         if (error)
                                             return;
                                         if (commands)
                                             self->read_command();
                                         else
                                             self->subscribe();
                                     });
            }

            void subscribe()
            {
                ready_ = true;
                socket_.async_read(incoming_,
                                   [self = shared_from_this()](error_code error, std::size_t)
                                   {
                                       self->ready_ = false;
                                       if (!error)
                                           self->close(ws::close_code::policy_error);
                                   });
            }

            void read_command()
            {
                socket_.async_read(incoming_,
                                   [self = shared_from_this()](error_code error, std::size_t)
                                   {
                                       if (!error)
                                           self->dispatch();
                                   });
            }

            void dispatch()
            {
                if (!socket_.got_binary())
                    return close(ws::close_code::unknown_data);
                const auto data = incoming_.data();
                std::string request(static_cast<const char*>(data.data()), data.size());
                incoming_.consume(data.size());
                commands_.receive(std::move(request),
                                  [self = shared_from_this()](std::string response)
                                  { self->respond(std::move(response)); });
            }

            void respond(std::string response)
            {
                current_.bytes = std::move(response);
                socket_.async_write(asio::buffer(current_.bytes),
                                    [self = shared_from_this()](error_code error, std::size_t)
                                    {
                                        if (!error)
                                            self->read_command();
                                    });
            }

            void send(frame next, bool final)
            {
                current_ = std::move(next);
                writing_ = true;
                socket_.async_write(asio::buffer(current_.bytes),
                                    [self = shared_from_this(), final](error_code error, std::size_t)
                                    {
                                        self->writing_ = false;
                                        if (error || !self->ready_)
                                            return;
                                        if (final)
                                            self->close(ws::close_code::normal);
                                        else if (self->terminal_)
                                            self->send(std::move(*self->terminal_), true);
                                    });
            }

            void close(ws::close_code code)
            {
                ready_ = false;
                socket_.async_close(code, [self = shared_from_this()](error_code) {});
            }

            ws::stream<boost::beast::tcp_stream> socket_;
            control& commands_;
            http::request<http::empty_body> upgrade_;
            boost::beast::flat_buffer incoming_;
            bool ready_{};
            bool writing_{};
            frame current_{};
            std::optional<frame> terminal_;
        };

        class listener
        {
        public:
            listener(std::uint16_t port, control& commands)
                : commands_(commands), acceptor_(io_, {asio::ip::address_v4::loopback(), port})
            {
                std::cout << "Listening on ws://127.0.0.1:" << acceptor_.local_endpoint().port() << "/" << std::endl;
            }

            void run(std::stop_token stop, const sample& snapshot)
            {
                accept();
                using clock = std::chrono::steady_clock;
                auto next = clock::now();
                std::uint64_t revision{};
                for (;;)
                {
                    next += 100ms;
                    io_.run_until(next);
                    const bool final = stop.stop_requested();
                    commands_.poll(final);
                    ++revision;
                    std::erase_if(viewers_, [](const auto& client) { return client.expired(); });
                    for (auto& client : viewers_)
                        if (auto active = client.lock())
                            active->publish(snapshot, revision, final);
                    if (final)
                        break;
                    if (next + 100ms <= clock::now())
                        next = clock::now();
                }
                acceptor_.close();
                io_.run_for(500ms); // Bound shutdown even if a peer never reads the final update.
            }

        private:
            void accept()
            {
                acceptor_.async_accept(
                    [this](error_code error, tcp::socket socket)
                    {
                        if (!acceptor_.is_open())
                            return;
                        if (!error)
                        {
                            auto client = std::make_shared<viewer>(std::move(socket), commands_);
                            viewers_.push_back(client);
                            client->start();
                        }
                        accept();
                    });
            }

            control& commands_;
            asio::io_context io_;
            tcp::acceptor acceptor_;
            std::vector<std::weak_ptr<viewer>> viewers_;
        };
    } // namespace

    void serve(std::uint16_t port, sample snapshot, control& commands, std::function<void()> replay)
    {
        listener server{port, commands};
        std::exception_ptr failure;
        std::jthread network(
            [&](std::stop_token stop)
            {
                try
                {
                    server.run(stop, snapshot);
                }
                catch (...)
                {
                    failure = std::current_exception();
                }
            });
        replay();
        network.request_stop();
        network.join();
        if (failure)
            std::rethrow_exception(failure);
    }
} // namespace sandbox
