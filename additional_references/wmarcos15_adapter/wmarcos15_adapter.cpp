/*
 * wmarcos15_adapter.cpp - matching_engine_api.h backed by wmarcos15/OrderBook.
 *
 * OrderBook: https://github.com/wmarcos15/OrderBook (C++20, single-threaded).
 *
 * The book chooses its own order IDs, counting up from 1, so two flat arrays
 * translate between the harness's IDs and the book's. Every call returns a
 * result with the trades it made and the state of the order, and the reports
 * are built from that result. No source patch is needed.
 */

#include <cstdint>
#include <memory>
#include <vector>

#include "matching_engine_api.h"
#include "orderbook/orderbook.hpp"

#if defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

using namespace orderbook;

namespace {

// The book never matches two orders of one owner, so each side has its own
constexpr OwnerID BUYER  = 1;
constexpr OwnerID SELLER = 2;

const me_transport_t* transport_ = nullptr;
void* sink_ = nullptr;

std::unique_ptr<OrderBook> book_;
std::vector<OrderID> bookIDs_;           // by harness ID, 0 if never seen
std::vector<std::uint64_t> harnessIDs_;  // by book ID

void pause() {
#if defined(__x86_64__) || defined(__i386__)
    _mm_pause();
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#endif
}

void push(const me_report_t& report) {
    while (!transport_->push(sink_, &report)) pause();
}

void pushReport(me_report_type_t type, std::uint64_t sequence, std::uint64_t id, std::uint8_t side = 0,
                std::int64_t price = 0, std::uint32_t quantity = 0) {
    me_report_t report {};
    report.type = type;
    report.side = side;
    report.sequence_number = sequence;
    report.order_id = id;
    report.price_ticks = price;
    report.quantity = quantity;
    push(report);
}

void pushTrades(const Trades& trades, std::uint64_t sequence, std::uint64_t takerID, std::uint8_t side) {
    for (const Trade& trade : trades) {
        me_report_t report {};
        report.type = ME_TRADE;
        report.side = side;
        report.sequence_number = sequence;
        report.price_ticks = trade.price;
        report.quantity = static_cast<std::uint32_t>(trade.quantity);
        report.maker_order_id = harnessIDs_[side == 0 ? trade.askID : trade.bidID];
        report.taker_order_id = takerID;
        report.order_id = report.maker_order_id;
        push(report);
    }
}

void link(std::uint64_t harnessID, OrderID bookID) {
    if (harnessID >= bookIDs_.size()) bookIDs_.resize(harnessID * 2 + 1);
    if (bookID >= harnessIDs_.size()) harnessIDs_.resize(bookID * 2 + 1);

    bookIDs_[harnessID] = bookID;
    harnessIDs_[bookID] = harnessID;
}

// 0 is never an ID in the book, so an ID the adapter has not seen is not resting
OrderID bookIDOf(std::uint64_t harnessID) {
    return harnessID < bookIDs_.size() ? bookIDs_[harnessID] : 0;
}

} // namespace

extern "C" {

void engine_init(uint64_t, const me_transport_t* transport, void* report_sink) {
    transport_ = transport;
    sink_ = report_sink;

    book_ = std::make_unique<OrderBook>();
    bookIDs_.assign(1u << 21, 0);
    harnessIDs_.assign(1u << 21, 0);
}

void engine_shutdown(void) {
    book_.reset();
}

void engine_flush(void) {}

void engine_on_new_order(const new_order_t* order) {
    pushReport(ME_ORDER_ACK, order->sequence_number, order->order_id, order->side, order->price_ticks, order->quantity);

    const bool buy = order->side == 0;
    const OrderResult result = book_->addOrder(buy ? BUYER : SELLER, order->ioc ? OrderType::IOC : OrderType::GTC,
                                               buy ? Side::buy : Side::sell, static_cast<Price>(order->price_ticks),
                                               order->quantity);

    link(order->order_id, result.orderID);
    pushTrades(result.trades, order->sequence_number, order->order_id, order->side);

    // What an IOC could not fill
    if (result.state == OrderState::cancelled) {
        pushReport(ME_CANCEL_ACK, order->sequence_number, order->order_id, order->side, order->price_ticks,
                   static_cast<std::uint32_t>(order->quantity - result.filledQuantity));
    }
}

void engine_on_cancel(const cancel_t* cancel) {
    const OrderID id = bookIDOf(cancel->order_id);
    const Order* order = book_->getOrder(id);

    if (order == nullptr) {
        pushReport(ME_CANCEL_REJECT, cancel->sequence_number, cancel->order_id);
        return;
    }

    // The order is gone after the cancel, so its fields are read first
    const std::uint8_t side = order->getSide() == Side::buy ? 0 : 1;
    const Price price = order->getPrice();
    const auto quantity = static_cast<std::uint32_t>(order->getRemainingQuantity());

    book_->cancelOrder(id);
    pushReport(ME_CANCEL_ACK, cancel->sequence_number, cancel->order_id, side, price, quantity);
}

void engine_on_modify(const modify_t* modify) {
    const OrderResult result = book_->modifyOrder(bookIDOf(modify->order_id),
                                                  static_cast<Price>(modify->new_price_ticks), modify->new_quantity);

    if (result.state == OrderState::rejected) {
        pushReport(ME_MODIFY_REJECT, modify->sequence_number, modify->order_id);
        return;
    }

    // A replaced order has a new ID in the book
    link(modify->order_id, result.orderID);
    pushReport(ME_MODIFY_ACK, modify->sequence_number, modify->order_id, modify->side, modify->new_price_ticks,
               modify->new_quantity);
    pushTrades(result.trades, modify->sequence_number, modify->order_id, modify->side);
}

int64_t engine_query_best_bid(void) {
    const Order* best = book_->getBestBid();
    return best != nullptr ? best->getPrice() : INT64_MIN;
}

int64_t engine_query_best_ask(void) {
    const Order* best = book_->getBestAsk();
    return best != nullptr ? best->getPrice() : INT64_MAX;
}

uint64_t engine_query_depth_at(int64_t price_ticks, uint8_t side) {
    const BookConfig& config = book_->getBookConfig();
    if (price_ticks < config.minPrice || price_ticks > config.maxPrice) return 0;

    return book_->getLevelQuantity(side == 0 ? Side::buy : Side::sell, static_cast<Price>(price_ticks));
}

} // extern "C"
