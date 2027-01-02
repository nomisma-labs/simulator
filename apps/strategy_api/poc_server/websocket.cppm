// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

export module sandbox.websocket;

import std;

export namespace sandbox
{
    struct frame
    {
        std::string bytes;
        std::uint64_t last_order_seq;
    };

    using sample = std::function<frame(std::uint64_t revision, std::uint64_t after)>;
    using reply = std::function<void(std::string)>;

    struct settings
    {
        bool enabled{true};
        double order_size{};
        std::optional<double> max_position;
        std::uint64_t version{1};
    };

    // One command at a time. Only the network thread touches wire data and callbacks.
    // Release/acquire transfers the proposed settings to replay and the outcome back.
    class control
    {
    public:
        void initialize(std::uint64_t run, double minimum, double lot);
        void receive(std::string bytes, reply respond);
        void poll(bool final);

        // Called by the replay thread at a book boundary.
        void apply(bool outstanding)
        {
            if (state_.load(std::memory_order_acquire) != state::pending)
                return;
            if (outstanding && !active.enabled && proposed_.enabled)
                state_.store(state::stopping, std::memory_order_release);
            else
            {
                active = proposed_;
                state_.store(state::applied, std::memory_order_release);
            }
        }

        settings active;

    private:
        enum class state
        {
            idle,
            pending,
            applied,
            stopping
        };
        struct result
        {
            std::string id, request, response;
        };
        std::uint64_t run_{};
        double minimum_{}, lot_{};
        std::uint64_t acknowledged_version_{1};
        bool finished_{};
        settings proposed_;
        std::atomic<state> state_{state::idle};
        result pending_;
        reply respond_;
        std::deque<result> history_;
    };

    // Bind before starting replay. Sampling and socket operations run on a separate thread.
    void serve(std::uint16_t port, sample snapshot, control& commands, std::function<void()> replay);
} // namespace sandbox
