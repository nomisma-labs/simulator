# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

@0x982fa50601fd0231;

# One unpacked, stream-framed Cap’n Proto message per binary WebSocket message.
# /         Server sends Snapshot every 100 ms. Slow readers may skip revisions.
# /control  Client sends Request, server replies with Response on the same socket.
# Monetary values and quantities are base-10 strings. Absent valuations are
# unavailable, never an implicit zero. Balances use their own asset units.

const bookDepth :UInt16 = 10;

# One coherent sample of a single instrument and its account.
struct Snapshot {
  runId @0 :UInt64;          # Server start time in Unix microseconds.
  revision @1 :UInt64;       # Publication tick, independent of order sequence.
  symbol @2 :Text;           # Qualified simulator instrument.
  status @3 :Status;
  bookTimeUs @4 :Int64;      # Simulated delivery time, zero before the first book.
  bids @5 :List(Level);      # Best first, at most bookDepth levels per side.
  asks @6 :List(Level);
  lastOrderSeq @7 :UInt64;   # Last report included in the sampled state, zero at startup.
  orders @8 :List(OrderEvent);  # Oldest first, retained tail on connection, then new events.

  account @9 :Account;
  equity @10 :Text;          # Cash plus inventory at the last valid mid, in reportingAsset.
  pnl @11 :Text;             # Change in marked equity since the start of this run.
  reportingAsset @12 :Text;
  configVersion @13 :UInt64; # Independent of revision. Starts at 1 for each run.

  enum Status {
    starting @0;
    trading @1;
    nonTradable @2;
    finished @3;
    failed @4;
    stopping @5;             # No new orders. Waiting for outstanding orders to settle.
    stopped @6;              # Replay and account valuation continue. Inventory is retained.
  }
}

struct Account {
  base @0 :Balance;          # Inventory, e.g. BTC.
  quote @1 :Balance;         # Cash, e.g. USDT.
}

struct Balance {
  asset @0 :Text;
  total @1 :Text;            # Includes locked funds.
  available @2 :Text;
  locked @3 :Text;
}

struct Level {
  price @0 :Text;
  quantity @1 :Text;
}

struct OrderEvent {
  seq @0 :UInt64;            # Starts at 1 within a run.
  orderId @1 :UInt64;
  timeUs @2 :Int64;          # Simulated delivery time, Unix microseconds.
  exchangeUs @3 :Int64;      # Simulated exchange time, Unix microseconds.
  kind @4 :Kind;
  side @5 :Side;
  limitPrice @6 :Text;
  quantity @7 :Text;         # Original size.
  remaining @8 :Text;
  fillPrice @9 :Text;        # Empty except on fills.
  fillQuantity @10 :Text;

  enum Kind {
    accepted @0;
    rejected @1;
    fill @2;
    cancelled @3;
    cancelRejected @4;
  }

  enum Side {
    buy @0;
    sell @1;
  }
}

# Use the observed runId and a unique, non-empty requestId. A retry reuses
# both IDs and the identical operation. A stale run must never be modified.
struct Request {
  runId @0 :UInt64;
  requestId @1 :Text;
  union {
    invalid @2 :Void;        # An omitted operation must not start trading.
    startStrategy @3 :Void;
    stopStrategy @4 :Void;
    getStrategyConfig @5 :Void;
    setStrategyConfig @6 :ConfigUpdate;
  }
}

# Apply all replacements to the current strategy settings in memory or none.
# An accepted update increments configVersion once. No other app settings
# or files are writable through this API.
struct ConfigUpdate {
  expectedVersion @0 :UInt64;
  fields @1 :List(Field);

  struct Field {
    path @0 :Text;           # JSON Pointer relative to the strategy config.
    valueJson @1 :Text;      # One complete JSON value, preserving its type.
  }
}

# One reply per request. An applied stop may still be settling orders.
# Use Snapshot.status to observe the transition from stopping to stopped.
struct Response {
  runId @0 :UInt64;          # Current server run.
  requestId @1 :Text;        # Echoed from Request.
  configVersion @2 :UInt64;  # Effective version at the time of this result.
  union {
    invalid @3 :Void;
    applied @4 :Void;        # Start, stop or configuration change.
    configJson @5 :Text;     # Complete strategy JSON object for getStrategyConfig.
    error @6 :Error;
  }

  struct Error {
    code @0 :Code;
    detail @1 :Text;

    enum Code {
      invalidRequest @0;
      staleRun @1;
      invalidState @2;
      staleConfig @3;
      invalidConfig @4;
      busy @5;
    }
  }
}
