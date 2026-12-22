# wmarcos15_adapter — integration example

Wraps [wmarcos15/OrderBook](https://github.com/wmarcos15/OrderBook) behind
`api/matching_engine_api.h`. The engine is a price-time-priority limit order
book and matching engine in C++20.

Pinned commit:
- `wmarcos15/OrderBook` — `266bd6406aa49b19457115ff7defe66cdb1b0ecb` (v3.0.0)

This adapter is one of the worked examples in `additional_references/` —
none are baselines and none are maintained. See `CORRECTNESS_FINDINGS.md` at the
repository root for the observations the harness produced against this
snapshot.

## Engine shape

A small library, two source files and headers, with no dependencies. One
`OrderBook` is one instrument. It is single-threaded and matches on the calling
thread. Levels near the market live in an array of 65,536 prices that follows
the market, with a bitmap per side to find the next best price; prices further
away live in two maps.

Native APIs used by the adapter:

- `OrderBook::addOrder(owner, type, side, price, quantity)`: matches, then
  rests what is left of a `GTC` order or cancels what is left of an `IOC`.
- `OrderBook::modifyOrder(id, price, quantity)`: shrinks the order in place if
  only its quantity goes down; otherwise cancels it and adds a new one, which
  matches first.
- `OrderBook::cancelOrder(id)`: rejected if the order is not resting.
- `OrderBook::getOrder(id)`: a resting order, or `nullptr`.
- `OrderBook::getBestBid()`, `getBestAsk()` and `getLevelQuantity(side, price)`.

`addOrder` and `modifyOrder` return an `OrderResult` with the order's ID, its
state and the trades of the call, in match order. There are no callbacks.

## Adapter strategy

- **IDs.** The book chooses its own order IDs, counting up from 1. Two flat
  arrays translate between them and the harness's. A modify that replaces the
  order gives it a new ID in the book, and the adapter links the harness's ID to
  it.
- **Trades** come from the result's list, one `ME_TRADE` each.
- **IOC** is native. A result with state `cancelled` means part of the order was
  not filled, and the adapter emits the `CancelAck` for it.
- **Modify** is native. The book decides whether the order is resting: a
  `rejected` result becomes a `ModifyReject`.
- **Cancel** reads the resting order first, for the side, price and quantity of
  the `CancelAck`. If the book has no such order, it emits a `CancelReject`.
- **Owners.** The book never trades two orders of the same owner with each
  other, and the workload has no owners, so buys and sells get one owner each.
- **`engine_query_*`** go straight to the book. The adapter keeps no copy of it.
- Prices are 32-bit in the book, which covers the workload's ticks.
- No source patch.

## Verification

On Linux arm64 with GCC 15, against this repository at
`424e4e5649652febb5b0c4c80859d74c4654131e`:

- **canonical scenarios, `--mode audit`:** verdict VALID on all five, 192 of 192
  state checks match Liquibook;
- **`scripts/conformance_check.py`:** CONFORMANT, report stream on 34 cases and
  book state on 33;
- **`scripts/validate_seeds.py --seeds 20 --sample-seed 2786741627`:** 100 of 100
  runs (20 seeds, five scenarios) match the published hashes.

## Build / run

```bash
bash additional_references/wmarcos15_adapter/build.sh
./harness --engine wmarcos15_adapter.so --scenario normal --mode audit
```

`build.sh` clones wmarcos15/OrderBook into `third_party/wmarcos15_orderbook/` at
the pinned commit and compiles its two source files with this adapter into
`wmarcos15_adapter.so` at the repo root. Set `ME_WMARCOS15_SRC` to use an
existing checkout instead of cloning.
