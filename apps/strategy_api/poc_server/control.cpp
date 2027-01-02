// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

module;

#include "strategy.capnp.h"

#include <capnp/serialize.h>
#include <cstring>
#include <json_config/nlohmann_json.h>

module sandbox.websocket;

import std;
import nom.market;

namespace sandbox
{
    namespace
    {
        using code = Response::Error::Code;

        std::string response(std::uint64_t run, const std::string& id, std::uint64_t version, auto fill)
        {
            capnp::MallocMessageBuilder message;
            auto out = message.initRoot<Response>();
            out.setRunId(run);
            out.setRequestId(id);
            out.setConfigVersion(version);
            fill(out);
            const auto words = capnp::messageToFlatArray(message);
            const auto bytes = words.asBytes();
            return {bytes.begin(), bytes.end()};
        }

        auto error_body(code reason, const char* detail)
        {
            return [=](Response::Builder out)
            {
                auto error = out.initError();
                error.setCode(reason);
                error.setDetail(detail);
            };
        }

        nlohmann::json configuration(const settings& value)
        {
            nlohmann::json limit = nullptr;
            if (value.max_position)
                limit = *value.max_position;
            return {{"order_size", value.order_size}, {"limits", {{"max_position", limit}}}};
        }

        // Only publish the candidate if every field is valid. A null limit disables the cap.
        const char* configure(settings& candidate, ConfigUpdate::Reader edit, double minimum, double lot)
        {
            bool size_seen = false;
            bool limit_seen = false;
            for (const auto field : edit.getFields())
            {
                const auto text = field.getValueJson();
                const auto value = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
                if (field.getPath() == "/order_size" && !size_seen)
                {
                    size_seen = true;
                    if (!value.is_number())
                        return "Expected a numeric order size";
                    const double size = value.get<double>();
                    if (!std::isfinite(size) || size < minimum || nom::qty{size} % nom::qty{lot} != 0)
                        return "Order size must meet the minimum and align to the lot size";
                    candidate.order_size = size;
                }
                else if (field.getPath() == "/limits/max_position" && !limit_seen)
                {
                    limit_seen = true;
                    if (value.is_null())
                        candidate.max_position.reset();
                    else if (value.is_number() && std::isfinite(value.get<double>()) && value.get<double>() >= 0)
                        candidate.max_position = value.get<double>();
                    else
                        return "Expected a non-negative position limit or null";
                }
                else
                    return "Unknown or duplicate strategy field";
            }
            if (!size_seen && !limit_seen)
                return "Expected at least one field";
            ++candidate.version;
            return nullptr;
        }
    } // namespace

    void control::initialize(std::uint64_t run, double minimum, double lot)
    {
        run_ = run;
        active.order_size = minimum_ = minimum;
        lot_ = lot;
    }

    void control::receive(std::string bytes, reply respond)
    {
        std::string id;
        auto reject = [&](code reason, const char* detail)
        { respond(response(run_, id, acknowledged_version_, error_body(reason, detail))); };
        if (bytes.empty() || bytes.size() % sizeof(capnp::word))
            return reject(code::INVALID_REQUEST, "Expected one binary Request");

        try
        {
            auto words = kj::heapArray<capnp::word>(bytes.size() / sizeof(capnp::word));
            std::memcpy(words.begin(), bytes.data(), bytes.size());
            capnp::FlatArrayMessageReader message(words);
            if (message.getEnd() != words.end())
                return reject(code::INVALID_REQUEST, "Trailing data after Request");
            const auto request = message.getRoot<Request>();
            const auto key = request.getRequestId();
            if (!key.size() || key.size() > 128)
                return reject(code::INVALID_REQUEST, "Expected a request ID of 1 to 128 bytes");
            id.assign(key.begin(), key.end());
            if (request.getRunId() != run_)
                return reject(code::STALE_RUN, "Run has changed");
            if (finished_)
                return reject(code::INVALID_STATE, "Replay ended");
            for (const auto& prior : history_)
            {
                if (prior.id != id)
                    continue;
                if (prior.request != bytes)
                    return reject(code::INVALID_REQUEST, "Request ID reused with different contents");
                return respond(prior.response);
            }
            if (state_.load(std::memory_order_acquire) != state::idle)
                return reject(code::BUSY, "Another command is awaiting a book update");

            auto candidate = active;
            switch (request.which())
            {
            case Request::GET_STRATEGY_CONFIG:
                return respond(response(run_,
                                        id,
                                        active.version,
                                        [&](Response::Builder out)
                                        { out.setConfigJson(configuration(active).dump()); }));
            case Request::SET_STRATEGY_CONFIG:
            {
                const auto edit = request.getSetStrategyConfig();
                if (edit.getExpectedVersion() != active.version)
                    return reject(code::STALE_CONFIG, "Read the current settings first");
                if (const auto* issue = configure(candidate, edit, minimum_, lot_))
                    return reject(code::INVALID_CONFIG, issue);
                break;
            }
            case Request::START_STRATEGY:
                candidate.enabled = true;
                break;
            case Request::STOP_STRATEGY:
                candidate.enabled = false;
                break;
            default:
                return reject(code::INVALID_REQUEST, "Unknown command");
            }
            pending_ = {std::move(id), std::move(bytes), {}};
            respond_ = std::move(respond);
            proposed_ = candidate;
            state_.store(state::pending, std::memory_order_release);
        }
        catch (const kj::Exception&)
        {
            reject(code::INVALID_REQUEST, "Malformed Cap’n Proto request");
        }
    }

    void control::poll(bool final)
    {
        finished_ = final;
        const auto outcome = state_.load(std::memory_order_acquire);
        if (outcome == state::idle || (outcome == state::pending && !final))
            return;
        acknowledged_version_ = active.version;
        if (outcome == state::applied)
            pending_.response =
                response(run_, pending_.id, active.version, [](Response::Builder out) { out.setApplied(); });
        else
            pending_.response =
                response(run_,
                         pending_.id,
                         active.version,
                         error_body(code::INVALID_STATE, final ? "Replay ended" : "Cancellation is still pending"));
        history_.push_back(std::move(pending_));
        if (history_.size() > 128)
            history_.pop_front();
        state_.store(state::idle, std::memory_order_release);
        auto send = std::move(respond_);
        send(history_.back().response);
    }
} // namespace sandbox
