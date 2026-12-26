// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

#include <catch2/catch_test_macros.hpp>

import std;
import nom.core;
import nom.feed_handler;
import nom.market;
import nom.simulator;
import nom.account_manager;
import nom.order_manager;
import nom.order_gateway;
import nom.exchange_simulator;

namespace
{
    using namespace nom;
    using namespace std::chrono_literals;
    constexpr inst_id btc{0}, eth{1};
    constexpr auto start = nom::clock::hour_point{1h};

    struct settings
    {
        sim::order_delay_config order_delay{{3}, {5}};
        sim::account_manager_config account_manager{"USDT",
                                                    {},
                                                    {{symbol{"okx_spot.BTC-USDT"}, {"BTC", "USDT", {9}, {1000}}},
                                                     {symbol{"okx_spot.ETH-USDT"}, {"ETH", "USDT", {0}, {100}}}}};
    };

    template <typename Traits> struct source
    {
        struct context_mixin
        {
            explicit context_mixin(const settings& config) : options(config)
            {
                for (const auto& entry : entries)
                {
                    auto& book = books.emplace_back(entry);
                    book.bids.push_back(*book.construct(ob::price{98}, ob::qty{5}));
                    book.asks.push_back(*book.construct(ob::price{102}, ob::qty{5}));
                }
            }

            const settings& cfg() const
            {
                return options;
            }
            const std::vector<instrument>& instruments() const
            {
                return entries;
            }
            instrument_ptr feed_instrument() const
            {
                return instrument_ptr{entries[active.id]};
            }
            const ob::order_book& get_native_ob(inst_id id) const
            {
                return books.at(id.id);
            }
            const ob::order_book& curr_sim_ob() const
            {
                return books.at(active.id);
            }

            settings options;
            inst_id active{btc};
            std::vector<instrument> entries{{btc, symbol{"okx_spot.BTC-USDT"}}, {eth, symbol{"okx_spot.ETH-USDT"}}};
            std::vector<ob::order_book> books;
        };
    };

    template <typename Traits> struct observer
    {
        struct context_mixin
        {
            std::vector<event::order_update> updates;
        };

        void on_response(const event::order_update& update)
        {
            auto& context = ctx(this);
            CHECK(update.report.id == update.value.id);
            const auto delay = static_cast<nom::clock::timestamp>(context.cfg().order_delay.response_us);
            CHECK(context.current_time() == update.report.exchange_time + nom::clock::duration{delay});
            const auto state = update.value.state;
            const bool terminal =
                state == order_state::filled || state == order_state::cancelled || state == order_state::rejected;
            CHECK((context.find_order(update.value.id) == nullptr) == terminal);
            context.updates.push_back(update);
        }

        void on_response(const event::trade&)
        {
        }
        void on_response(const event::finish_ob_update&)
        {
        }
    };

    struct simulation : assembly<simulation,
                                 source,
                                 sim::time_service,
                                 observer,
                                 order_manager,
                                 sim::account_manager,
                                 sim::order_delay_channel,
                                 sim::exchange_simulator>
    {
    };
} // namespace

TEST_CASE("An in-flight order crosses its own instrument's native book at arrival")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto id = ctx.place_limit(btc, side::buy, ob::price{100}, ob::qty{2});
    const auto& account = ctx.account(btc);
    CHECK(account.quote.locked == 200);
    CHECK(account.quote.available() == 800);
    ctx.update_time(start + 2us);
    ctx.books[btc.id].asks.front().price = ob::price{99};
    app.respond(event::finish_ob_update{});
    ctx.active = eth;

    ctx.update_time(start + 8us);
    CHECK(ctx.updates.empty());
    REQUIRE(ctx.find_order(id));
    CHECK(ctx.find_order(id)->state == order_state::pending_new);
    CHECK(account.quote.locked == 200);
    CHECK(account.base.total == 9);
    ctx.update_time(start + 9us);
    REQUIRE(ctx.updates.size() == 2);
    CHECK(ctx.updates[0].report.type == execution_type::accepted);
    const auto& fill = ctx.updates[1];
    CHECK(fill.report.type == execution_type::fill);
    CHECK(fill.report.exchange_time == start + 3us);
    CHECK(fill.report.fill_price == ob::price{99});
    CHECK(fill.report.fill_qty == ob::qty{2});
    CHECK(fill.value.id == id);
    CHECK(fill.value.state == order_state::filled);
    CHECK_FALSE(ctx.find_order(id));
    CHECK(account.quote.locked == 0);
    CHECK(account.quote.available() == 802);
    CHECK(account.base.available() == 11);
    CHECK(ctx.account(eth).quote.total == 100);
    CHECK(ctx.get_native_ob(btc).asks.front().qty == ob::qty{5});
}

TEST_CASE("A taker trade spends its quantity once in FIFO order and a partial fill can still be cancelled")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto first = ctx.place_limit(btc, side::buy, ob::price{100}, ob::qty{2});
    const auto second = ctx.place_limit(btc, side::buy, ob::price{100}, ob::qty{2});
    ctx.update_time(start + 9us);
    REQUIRE(ctx.updates.size() == 2);
    CHECK(ctx.updates[0].value.id == first);
    CHECK(ctx.updates[1].value.id == second);

    app.respond(event::trade{{}, ob::price{0}, ob::qty{4}, side::sell, "invalid"});
    app.respond(event::trade{{}, ob::price{100}, ob::qty{4}, side::buy, "a"});
    app.respond(event::trade{{}, ob::price{100}, ob::qty{3}, side::sell, "b"});
    ctx.update_time(start + 15us);
    REQUIRE(ctx.updates.size() == 4);
    CHECK(ctx.updates[2].value.id == first);
    CHECK(ctx.updates[2].value.state == order_state::filled);
    CHECK(ctx.updates[3].value.id == second);
    CHECK(ctx.updates[3].report.fill_qty == ob::qty{1});
    CHECK(ctx.updates[3].value.remaining == ob::qty{1});
    CHECK(ctx.updates[3].value.state == order_state::working);
    const auto& account = ctx.account(btc);
    CHECK(account.base.total == 12);
    CHECK(account.quote.total == 700);
    CHECK(account.quote.locked == 100);
    REQUIRE(ctx.cancel_order(second));
    CHECK(account.quote.available() == 600);
    CHECK_FALSE(ctx.cancel_order(second));
    ctx.update_time(start + 24us);
    REQUIRE(ctx.updates.size() == 5);
    CHECK(ctx.updates.back().value.state == order_state::cancelled);
    CHECK(ctx.updates.back().value.remaining == ob::qty{1});
    CHECK_FALSE(ctx.find_order(second));
    CHECK(account.quote.available() == 700);
    CHECK(account.quote.locked == 0);
}

TEST_CASE("An execution can beat a cancellation in transit")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto id = ctx.place_limit(btc, side::sell, ob::price{101}, ob::qty{2});
    const auto& account = ctx.account(btc);
    CHECK(account.base.locked == 2);
    ctx.update_time(start + 9us);
    REQUIRE(ctx.cancel_order(id));
    app.respond(event::trade{{}, ob::price{101}, ob::qty{1}, side::buy, "a"});
    ctx.update_time(start + 10us);
    app.respond(event::trade{{}, ob::price{101}, ob::qty{1}, side::buy, "b"});
    ctx.update_time(start + 15us);
    REQUIRE(ctx.find_order(id));
    CHECK(ctx.find_order(id)->state == order_state::pending_cancel);
    CHECK(ctx.find_order(id)->remaining == ob::qty{1});
    CHECK(account.base.locked == 1);
    CHECK(account.base.total == 8);
    ctx.update_time(start + 18us);
    CHECK_FALSE(ctx.find_order(id));
    CHECK_FALSE(ctx.cancel_order(id));
    REQUIRE(ctx.updates.size() == 3);
    CHECK(ctx.updates[2].value.state == order_state::filled);
    CHECK(account.base.locked == 0);
    CHECK(account.base.available() == 7);
    CHECK(account.quote.total == 1202);
}

TEST_CASE("Zero latency still queues placement and cancellation before callbacks")
{
    relay<simulation> app{settings{{{0}, {0}}}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto id = ctx.place_limit(btc, side::buy, ob::price{100}, ob::qty{1});
    REQUIRE(ctx.cancel_order(id));
    CHECK(ctx.updates.empty());
    ctx.update_time(start + 1us);
    REQUIRE(ctx.updates.size() == 2);
    CHECK(ctx.updates[0].report.type == execution_type::accepted);
    CHECK(ctx.updates[0].value.state == order_state::pending_cancel);
    CHECK(ctx.updates[1].report.type == execution_type::cancelled);
    CHECK(ctx.updates[1].report.exchange_time == start);
    CHECK_FALSE(ctx.find_order(id));
}

TEST_CASE("An unchanged native level cannot fill two orders beyond its displayed quantity")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto first = ctx.place_limit(btc, side::buy, ob::price{103}, ob::qty{4});
    const auto second = ctx.place_limit(btc, side::buy, ob::price{103}, ob::qty{3});
    ctx.update_time(start + 9us);
    app.respond(event::finish_ob_update{});
    ctx.update_time(start + 15us);
    CHECK_FALSE(ctx.find_order(first));
    REQUIRE(ctx.find_order(second));
    CHECK(ctx.find_order(second)->remaining == ob::qty{2});
    ctx.books[btc.id].asks.front().qty = ob::qty{7};
    app.respond(event::finish_ob_update{});
    ctx.update_time(start + 21us);
    CHECK_FALSE(ctx.find_order(second));
    CHECK(ctx.updates.back().report.fill_price == ob::price{103});
}

TEST_CASE("The final order receives its rejection for an empty book before replay ends")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    ctx.books[btc.id].clear();
    const auto id = ctx.place_limit(btc, side::buy, ob::price{100}, ob::qty{1});
    auto later = ctx.create_timer();
    later.arm_at(start + 9us);
    app.respond(event::sim::feed_finished{start});
    REQUIRE(ctx.updates.size() == 1);
    CHECK(ctx.updates.front().value.state == order_state::rejected);
    CHECK_FALSE(ctx.find_order(id));
    CHECK(ctx.account(btc).quote.locked == 0);
    CHECK(ctx.account(btc).quote.available() == 1000);
    CHECK_FALSE(ctx.account(btc).pnl());
    CHECK(later.is_armed());
}

TEST_CASE("Unfunded orders are rejected locally before the gateway can spend reserved or depleted balances")
{
    settings config{{{0}, {0}}};
    config.account_manager.balances.at(symbol{"okx_spot.BTC-USDT"}) = {"BTC", "USDT", {0}, {102}};
    relay<simulation> app{config};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto& account = ctx.account(btc);
    const auto reject = [&](side direction, int price, int qty = 1)
    {
        const auto before = ctx.updates.size();
        const auto id = ctx.place_limit(btc, direction, ob::price{price}, ob::qty{qty});
        REQUIRE(ctx.updates.size() == before + 1);
        CHECK(ctx.updates.back().value.id == id);
        CHECK(ctx.updates.back().value.state == order_state::rejected);
        CHECK_FALSE(ctx.find_order(id));
    };

    reject(side::sell, 98);
    reject(side::buy, 100, 2);
    const auto buy = ctx.place_limit(btc, side::buy, ob::price{102}, ob::qty{1});
    CHECK(account.quote.available() == 0);
    reject(side::buy, 102);
    reject(side::sell, 98);
    ctx.update_time(start + 1us);
    CHECK_FALSE(ctx.find_order(buy));
    CHECK(account.quote.total == 0);
    CHECK(account.base.available() == 1);
    reject(side::buy, 102);
    reject(side::sell, 98, 2);

    const auto sell = ctx.place_limit(btc, side::sell, ob::price{97}, ob::qty{1});
    CHECK(account.base.locked == 1);
    reject(side::sell, 98);
    ctx.update_time(start + 2us);
    CHECK_FALSE(ctx.find_order(sell));
    CHECK(account.base.total == 0);
    CHECK(account.base.locked == 0);
    CHECK(account.quote.available() == 98);
    REQUIRE(account.pnl());
    CHECK(*account.pnl() == -4);
    reject(side::sell, 98);
    reject(side::buy, 99);
    CHECK(ctx.account(eth).quote.available() == 100);
}

TEST_CASE("Inventory P&L uses the first and last valid midpoints of its own instrument")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    const auto& account = ctx.account(btc);
    auto& book = ctx.books[btc.id];

    book.asks.front().price = ob::price{98};
    app.respond(event::finish_ob_update{});
    CHECK_FALSE(account.pnl());
    book.asks.front().price = ob::price{102};
    app.respond(event::finish_ob_update{});
    book.bids.front().price = ob::price{100};
    app.respond(event::finish_ob_update{});
    book.asks.front().price = ob::price{99};
    app.respond(event::finish_ob_update{});
    book.clear();
    app.respond(event::finish_ob_update{});
    ctx.active = eth;
    app.respond(event::finish_ob_update{});

    CHECK(account.first_mid == 100);
    CHECK(account.last_mid == 101);
    REQUIRE(account.pnl());
    CHECK(*account.pnl() == 9);
}

TEST_CASE("A sell limit sweeps native bids only through its limit, then rests ahead of a worse ask")
{
    relay<simulation> app{settings{}};
    auto& ctx = app.ctx();
    app.respond(event::sim::feed_started{start});
    auto& book = ctx.books[btc.id];
    book.bids.push_back(*book.construct(ob::price{97}, ob::qty{2}));
    book.bids.push_back(*book.construct(ob::price{96}, ob::qty{3}));
    const auto worse = ctx.place_limit(btc, side::sell, ob::price{100}, ob::qty{1});
    const auto better = ctx.place_limit(btc, side::sell, ob::price{97}, ob::qty{8});
    ctx.update_time(start + 9us);
    REQUIRE(ctx.updates.size() == 4);
    CHECK(ctx.updates[2].report.fill_price == ob::price{98});
    CHECK(ctx.updates[2].report.fill_qty == ob::qty{5});
    CHECK(ctx.updates[3].report.fill_price == ob::price{97});
    CHECK(ctx.updates[3].value.remaining == ob::qty{1});
    app.respond(event::trade{{}, ob::price{100}, ob::qty{1}, side::buy, "a"});
    ctx.update_time(start + 15us);
    REQUIRE(ctx.updates.size() == 5);
    CHECK(ctx.updates.back().value.id == better);
    CHECK(ctx.updates.back().report.fill_price == ob::price{97});
    CHECK_FALSE(ctx.find_order(better));
    CHECK(ctx.find_order(worse));
}
