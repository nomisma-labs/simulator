// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.md;
import nom.simulator;

namespace
{
    using namespace nom;
    using namespace std::chrono_literals;
    using time_point = nom::clock::time_point;
    constexpr inst_id btc{0}, eth{1};
    constexpr auto start = nom::clock::hour_point{1h}; // 3'600'000 ms in the OKX payloads.

    struct delivery
    {
        std::string name;
        inst_id delivered_id;
        inst_id feed_id;
        time_point delivered_at;
        bool operator==(const delivery&) const = default;
    };

    template <typename Traits> struct observer
    {
        struct context_mixin
        {
            const std::vector<instrument>& instruments() const
            {
                static const std::vector<instrument> entries{{btc, symbol{"okx_spot.BTC-USDT"}},
                                                             {eth, symbol{"okx_spot.ETH-USDT"}}};
                return entries;
            }

            std::vector<delivery> delivered;
            std::optional<inst_id> row_instrument;
        };

        void on_response(const event::finish_ob_update&)
        {
            const auto& context = ctx(this);
            CHECK(context.curr_sim_ob().instr_ptr == context.current_instrument());
            record("book");
        }

        void on_response(const event::ticker&)
        {
            record("ticker");
        }

        void on_response(const event::trade& trade)
        {
            record(trade.trade_id);
        }

        void record(const std::string& name)
        {
            auto& context = ctx(this);
            const auto id = context.current_instrument()->id;
            CHECK(context.row_instrument == id);
            context.row_instrument.reset();
            context.delivered.push_back({name, id, context.feed_instrument()->id, context.current_time()});
        }
    };

    template <typename Traits> struct row_start_observer
    {
        template <std::derived_from<distinct_event_tag> Event> void on_response(const Event& event)
        {
            auto& context = ctx(this);
            REQUIRE_FALSE(context.row_instrument);
            context.row_instrument = context.current_instrument()->id;
            relay<Traits>::pass_response(this, event);
        }
    };

    template <typename Traits> struct source
    {
        struct context_mixin
        {
            instrument_ptr active;
            time_point recv_ts{};

            time_point feed_recv_ts() const noexcept
            {
                return recv_ts;
            }

            instrument_ptr feed_instrument() const
            {
                return active;
            }
        };
    };

    struct simulation : assembly<simulation,
                                 sim::time_service,
                                 observer,
                                 ob::sim_ob_builder,
                                 row_start_observer,
                                 sim::feed_delay_channel,
                                 okx::ob_builder,
                                 sim::time_originator,
                                 okx::feed_parser,
                                 source>
    {
        struct custom_traits : ob::builder_traits
        {
            static constexpr bool emit_ob_level_updates = true;
        };
    };

    void send(relay<simulation>& app, inst_id id, time_point recv_ts, std::string_view payload)
    {
        app.ctx().active = instrument_ptr{app.ctx().instruments()[id.id]};
        app.ctx().recv_ts = recv_ts;
        app.respond(event::market_data{recv_ts, payload});
    }

    // Expose single scheduler steps so a test can observe the boundary between equal deadlines.
    template <typename Traits> struct manual_clock
    {
        struct context_mixin
        {
            sim::event_scheduler scheduler;

            sim::timer create_timer(std::string name)
            {
                return sim::timer{scheduler, std::move(name)};
            }

            time_point current_time() const
            {
                return scheduler.current_time();
            }
        };
    };

    struct channel : assembly<channel,
                              manual_clock,
                              observer,
                              ob::sim_ob_builder,
                              row_start_observer,
                              sim::feed_delay_channel,
                              source>
    {
        struct custom_traits : ob::builder_traits
        {
            static constexpr bool emit_ob_level_updates = true;
        };
    };

    template <typename Event>
    constexpr bool channel_accepts =
        requires(sim::feed_delay_channel<channel>& node, const Event& event) { node.on_response(event); };

    static_assert(channel_accepts<event::ticker>);
    static_assert(!channel_accepts<okx::event::ticker>);

    struct channel_fixture
    {
        relay<channel> app;
        static constexpr auto due = start + 10ms;

        channel_fixture()
        {
            app.ctx().scheduler.set_start_time(start);
            app.ctx().recv_ts = due;
            select(btc);
        }

        void select(inst_id id)
        {
            app.ctx().active = instrument_ptr{app.ctx().instruments()[id.id]};
        }

        void step()
        {
            REQUIRE(app.ctx().scheduler.update_time(due + 1us));
        }
    };
} // namespace

TEST_CASE_METHOD(channel_fixture, "One callback delivers a whole book and leaves other equal deadlines pending")
{
    auto& ctx = app.ctx();
    REQUIRE(ctx.scheduler.size() == 1);
    app.respond(event::start_ob_snapshot{});
    app.respond(event::sim::ob_level_update<side::buy>{{ob::price{10}, ob::qty{1}}});
    app.respond(event::sim::ob_level_update<side::sell>{{ob::price{11}, ob::qty{2}}});
    app.respond(event::sim::ob_level_update<side::buy>{{ob::price{10}, ob::qty{0}}});
    app.respond(event::sim::ob_level_update<side::buy>{{ob::price{10}, ob::qty{3}}});
    CHECK(ctx.scheduler.next_due_time() == time_point::max());
    app.respond(event::finish_ob_update{});
    CHECK(ctx.scheduler.next_due_time() == due);

    select(eth);
    app.respond(event::ticker{});
    app.respond(event::start_ob_update{});
    app.respond(event::finish_ob_update{});
    CHECK(ctx.scheduler.size() == 1);
    bool alarm_fired = false;
    auto alarm = ctx.create_timer("same deadline");
    alarm.set_callback([&] { alarm_fired = true; });
    alarm.arm_at(due);

    step();
    REQUIRE(ctx.delivered == std::vector<delivery>{{"book", btc, eth, due}});
    REQUIRE(ctx.get_sim_ob(btc).bids.size() == 1);
    CHECK(ctx.get_sim_ob(btc).bids.front().qty == ob::qty{3});
    CHECK(ctx.get_sim_ob(btc).asks.size() == 1);
    step();
    REQUIRE(ctx.delivered.size() == 2);
    CHECK(ctx.delivered.back() == delivery{"ticker", eth, eth, due});
    step();
    REQUIRE(ctx.delivered.size() == 3);
    CHECK(ctx.delivered.back() == delivery{"book", eth, eth, due});
    CHECK_FALSE(alarm_fired);
    step();
    CHECK(alarm_fired);
    CHECK_FALSE(ctx.scheduler.update_time(due + 1us));
}

TEST_CASE_METHOD(channel_fixture, "A wrapped header queue grows without losing trade IDs or changing FIFO order")
{
    auto& ctx = app.ctx();
    event::trade trade;
    std::vector<std::string> ids;
    const auto queue_trades = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            trade.trade_id = "trade-with-an-owning-string-" + std::to_string(ids.size());
            ids.push_back(trade.trade_id);
            app.respond(trade);
        }
    };
    queue_trades(128);
    for (int i = 0; i < 64; ++i)
        step();
    queue_trades(256); // Wrap the ring, then grow it twice with earlier trades pending.
    trade.trade_id.clear();
    CHECK(ctx.scheduler.size() == 1);
    while (ctx.scheduler.update_time(due + 1us))
    {
    }
    CHECK(std::ranges::equal(ctx.delivered, ids, {}, &delivery::name));
}

TEST_CASE_METHOD(channel_fixture, "Book levels wrap and grow mid-batch with another instrument still pending")
{
    auto& ctx = app.ctx();
    const auto snapshot = [&](inst_id id, int count)
    {
        select(id);
        app.respond(event::start_ob_snapshot{});
        for (int i = count; i > 0; --i)
            app.respond(event::sim::ob_level_update<side::buy>{{ob::price{i}, ob::qty{count}}});
        app.respond(event::finish_ob_update{});
    };
    const auto check_snapshot = [&](inst_id id, int count)
    {
        step();
        REQUIRE(ctx.current_instrument()->id == id);
        const auto& bids = ctx.curr_sim_ob().bids;
        REQUIRE(bids.size() == static_cast<std::size_t>(count));
        int price = count;
        for (const auto& bid : bids)
        {
            REQUIRE(bid.price == ob::price{price});
            REQUIRE(bid.qty == ob::qty{count});
            --price;
        }
    };

    snapshot(btc, 1000);
    check_snapshot(btc, 1000);
    snapshot(eth, 50); // Spans both ends of the initial 1,024 level slots.
    check_snapshot(eth, 50);
    snapshot(btc, 600);
    app.respond(event::ticker{});
    snapshot(eth, 700); // Grows the ring with all 600 BTC levels still pending.
    check_snapshot(btc, 600);
    step();
    CHECK(ctx.delivered.back().name == "ticker");
    check_snapshot(eth, 700);
    CHECK_FALSE(ctx.scheduler.update_time(due + 1us));
}

TEST_CASE("A delayed book keeps its instrument while the feeder advances another symbol")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    send(app, btc, start + 12ms, R"({"arg":{"channel":"books"},"action":"snapshot",
         "data":[{"ts":"3600010","bids":[["100","1"]],"asks":[["101","2"]]}]})");
    CHECK(ctx.current_time() == start + 10ms);
    CHECK(ctx.get_native_ob(btc).bids.size() == 1);
    CHECK(ctx.get_sim_ob(btc).bids.empty());
    ctx.update_time(start + 12ms);
    CHECK(ctx.delivered.empty());

    // Advancing to the ETH row's exchange time delivers the pending BTC snapshot.
    send(app, eth, start + 16ms, R"({"arg":{"channel":"books"},"action":"snapshot",
         "data":[{"ts":"3600014","bids":[["50","3"]],"asks":[]}]})");
    CHECK(ctx.current_time() == start + 14ms);
    CHECK(ctx.current_instrument()->id == btc);
    CHECK(ctx.get_sim_ob(btc) == ctx.get_native_ob(btc));
    REQUIRE(ctx.delivered.size() == 1);
    CHECK(ctx.delivered.back().delivered_at == start + 12ms);
    CHECK(ctx.get_sim_ob(eth).bids.empty());
    CHECK(ctx.curr_native_ob().instr_ptr->id == eth);
    CHECK(ctx.curr_native_ob().bids.size() == 1);

    send(app, eth, start + 18ms, R"({"arg":{"channel":"books"},"action":"update",
         "data":[{"ts":"3600015","bids":[["50","0"]],"asks":[["51","4"]]}]})");
    CHECK(ctx.get_native_ob(eth).bids.empty());
    CHECK(ctx.get_native_ob(eth).asks.size() == 1);
    CHECK(ctx.get_sim_ob(eth).bids.empty());

    send(app, btc, start + 19ms, R"({"arg":{"channel":"tickers"},"data":[
         {"ts":"3600017","bidPx":"50","bidSz":"3","askPx":"51","askSz":"4"}]})");
    CHECK(ctx.current_time() == start + 17ms);
    CHECK(ctx.current_instrument()->id == eth);
    REQUIRE(ctx.delivered.size() == 2);
    CHECK(ctx.delivered.back().delivered_at == start + 16ms);
    REQUIRE(ctx.get_sim_ob(eth).bids.size() == 1);
    CHECK(ctx.get_sim_ob(eth).asks.empty());
    ctx.update_time(start + 20ms);
    CHECK(ctx.get_sim_ob(eth) == ctx.get_native_ob(eth));
    CHECK(ctx.get_sim_ob(btc) == ctx.get_native_ob(btc));

    send(app, btc, start + 22ms, R"({"arg":{"channel":"books"},"action":"snapshot",
         "data":[{"ts":"3600019","bids":[],"asks":[]}]})");
    CHECK(ctx.current_time() == start + 20ms);
    CHECK(ctx.get_native_ob(btc).bids.empty());
    CHECK(ctx.get_sim_ob(btc).bids.size() == 1);
    send(app, eth, start + 22ms, R"({"arg":{"channel":"tickers"},"data":[
         {"ts":"3600021","bidPx":"50","bidSz":"3","askPx":"51","askSz":"4"}]})");
    app.respond(event::sim::feed_finished{start + 22ms});
    CHECK(ctx.current_time() == start + 22ms + 1us);
    CHECK(ctx.current_instrument()->id == eth);
    CHECK(ctx.get_sim_ob(btc).bids.empty());
    CHECK(ctx.get_sim_ob(btc).asks.empty());
    CHECK(ctx.get_sim_ob(eth) == ctx.get_native_ob(eth));
    CHECK(ctx.delivered == std::vector<delivery>{{"book", btc, eth, start + 12ms},
                                                 {"book", eth, btc, start + 16ms},
                                                 {"book", eth, btc, start + 18ms},
                                                 {"ticker", btc, btc, start + 19ms},
                                                 {"book", btc, eth, start + 22ms},
                                                 {"ticker", eth, eth, start + 22ms}});
}

TEST_CASE("Overdue, equal and regressing receive times stay in the FIFO through the end of replay")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    send(app, btc, start + 9ms, R"({"arg":{"channel":"trades"},"data":[
         {"ts":"3600010","tradeId":"a","side":"buy","px":"1","sz":"1"},
         {"ts":"3600010","tradeId":"b","side":"sell","px":"2","sz":"2"}]})");
    CHECK(ctx.delivered.empty());
    CHECK(ctx.current_time() == start + 10ms);
    send(app, eth, start + 15ms, R"({"arg":{"channel":"tickers"},"data":[
         {"ts":"3600011","bidPx":"3","bidSz":"4","askPx":"5","askSz":"6"}]})");
    send(app, btc, start + 13ms, R"({"arg":{"channel":"trades"},"data":[
         {"ts":"3600010","tradeId":"c","side":"sell","px":"3","sz":"4"}]})");
    CHECK(ctx.current_time() == start + 11ms);
    CHECK(ctx.delivered.size() == 2);
    send(app, btc, start + 15ms, R"({"arg":{"channel":"trades"},"data":[
         {"ts":"3600014","tradeId":"d","side":"buy","px":"4","sz":"1"}]})");
    CHECK(ctx.delivered.size() == 2);

    auto later = ctx.create_timer();
    later.arm_at(start + 16ms);
    app.respond(event::sim::feed_finished{start + 15ms});
    CHECK(ctx.current_time() == start + 15ms + 1us);
    CHECK(later.is_armed());
    CHECK(ctx.delivered == std::vector<delivery>{{"a", btc, eth, start + 10ms},
                                                 {"b", btc, eth, start + 10ms},
                                                 {"ticker", eth, btc, start + 15ms},
                                                 {"c", btc, btc, start + 15ms},
                                                 {"d", btc, btc, start + 15ms}});
}

TEST_CASE("A final trade with negative latency is delivered at the current time")
{
    nom::relay<simulation> app;
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    send(app, btc, start + 9ms, R"({"arg":{"channel":"trades"},"data":[
         {"ts":"3600010","tradeId":"last","side":"buy","px":"1","sz":"1"}]})");
    CHECK(ctx.current_time() == start + 10ms);
    CHECK(ctx.delivered.empty());

    app.respond(event::sim::feed_finished{start + 9ms});
    CHECK(ctx.current_time() == start + 10ms + 1us);
    CHECK(ctx.delivered == std::vector<delivery>{{"last", btc, btc, start + 10ms}});
}
