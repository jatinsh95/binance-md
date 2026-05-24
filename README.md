# binance-lob-capture

Connects to Binance public WebSocket combined streams, writes a **market-data CSV audit file** (one row per inbound event), and maintains a **local order book (LOB)** that emits snapshots to a second CSV after every applied event.

Supports **Spot** and **USD-M Futures** venues, multiple symbols, graceful reconnect with epoch tracking, a **replay mode** (regenerate orderbook CSV from a saved market-data CSV without any network), and a unit-test suite.

---

## Table of Contents

1. [Compiler & Standard](#compiler--standard)
2. [Dependencies](#dependencies)
3. [Build — macOS](#build--macos)
4. [Build — Linux](#build--linux)
5. [CLI Reference](#cli-reference)
6. [Output File Naming](#output-file-naming)
7. [Design Notes](#design-notes)
   - Threading & I/O
   - Timestamp Policy
   - Integer Scaling
   - Reconnect / Gap Handling
   - Order Book Algorithm
8. [CSV Schema](#csv-schema)
9. [Sample Run](#sample-run)
10. [Running Tests](#running-tests)
11. [Replay Mode](#replay-mode)
12. [How to Submit on GitHub](#how-to-submit-on-github)

---

## Compiler & Standard

| Item | Value |
|------|-------|
| C++ standard | **C++17** |
| macOS compiler | Homebrew LLVM `clang++` ≥ 15 (or Xcode 15 `clang++`) |
| Linux compiler | `g++-12` (also tested with `clang-15`) |
| Build system | CMake ≥ 3.16 + Ninja |

---

## Dependencies

| Library | Purpose | macOS (Homebrew) | Linux (apt) |
|---------|---------|-----------------|-------------|
| Boost.Beast + Boost.Asio | WebSocket / TLS async I/O | `boost` | `libboost-all-dev` |
| OpenSSL ≥ 3 | TLS for `wss://` | `openssl@3` | `libssl-dev` |
| zlib | Beast uses zlib | `zlib` | `zlib1g-dev` |
| CMake + Ninja | Build | `cmake ninja` | `cmake ninja-build` |
| LLVM / GCC | Compiler | `llvm` | `g++-12` |

No vendored or network-fetched headers; everything comes from your system package manager.

---

## Build — macOS

### Step 1 — Install Xcode Command Line Tools (one-time)

```bash
xcode-select --install
```

### Step 2 — Install Homebrew dependencies

```bash
bash scripts/install_deps_macos.sh
```

This runs `brew install cmake ninja llvm openssl@3 boost zlib`.

### Step 3 — Build

```bash
bash scripts/build_macos.sh          # Release (default)
bash scripts/build_macos.sh Debug    # Debug build (no sanitizers on macOS)
```

The build script auto-detects `brew --prefix`, sets `CC`/`CXX` to Homebrew LLVM clang, and passes `OPENSSL_ROOT_DIR` and `BOOST_ROOT` to CMake so they are found correctly.

### Manual cmake invocation (if you prefer)

```bash
BREW=$(brew --prefix)
cmake -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="${BREW}/opt/llvm/bin/clang++" \
    -DCMAKE_CXX_FLAGS="-Wall -Wextra -O2" \
    -DOPENSSL_ROOT_DIR="${BREW}/opt/openssl@3" \
    -DBOOST_ROOT="${BREW}/opt/boost"

cmake --build build --parallel
```

Binary: `./build/binance_capture`

---

## Build — Linux (Ubuntu 22.04 / Debian)

### Step 1 — Install dependencies

```bash
sudo bash scripts/install_deps_linux.sh
```

### Step 2 — Build

```bash
bash scripts/build_linux.sh          # Release
bash scripts/build_linux.sh Debug    # Debug + ASan/UBSan
```

### Manual cmake invocation

```bash
cmake -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER=g++-12 \
    -DCMAKE_CXX_FLAGS="-Wall -Wextra -O2"

cmake --build build --parallel
```

---

## CLI Reference

```
./build/binance_capture [OPTIONS]

Options:
  --venue   spot|usdm          Venue to connect to (default: spot)
  --symbols SYM1,SYM2,...      Comma-separated uppercase symbols (e.g. BTCUSDT,ETHUSDT)
  --output-dir DIR             Directory for CSV output (default: ./output, auto-created)
  --duration SECONDS           Stop after N seconds; 0 = run until Ctrl-C (default: 0)
  --replay FILE                Replay a market_data CSV instead of connecting live
  -h, --help                   Show this help
```

### Examples

```bash
# Single symbol, spot, 2-minute capture
./build/binance_capture \
    --venue spot \
    --symbols BTCUSDT \
    --duration 120 \
    --output-dir ./output

# Multi-symbol
./build/binance_capture \
    --venue spot \
    --symbols BTCUSDT,ETHUSDT \
    --output-dir ./output

# USD-M futures
./build/binance_capture \
    --venue usdm \
    --symbols BTCUSDT \
    --output-dir ./output

# Replay saved data → regenerate orderbook CSV (no network)
./build/binance_capture \
    --replay ./output/market_data_spot_BTCUSDT_2025-01-15.csv \
    --output-dir ./output_replay
```

---

## Output File Naming

```
<output-dir>/
  market_data_<venue>_<SYMBOL>_<UTC-date>.csv         ← market data dump
  market_data_<venue>_<SYMBOL>_<UTC-date>_orderbook.csv ← LOB snapshots
```

Example:
```
output/
  market_data_spot_BTCUSDT_2025-01-15.csv
  market_data_spot_BTCUSDT_2025-01-15_orderbook.csv
```

Multi-symbol runs produce one pair of files **per symbol**. The `venue` and `SYMBOL` are embedded in the filename; no extra `symbol` column is needed in single-symbol files (but `symbol` is always a column in the market data CSV for multi-symbol consistency).

---

## Design Notes

### Threading & I/O

```
┌─────────────────────────────────────────────┐
│  Main thread                                │
│  - Parses args, initialises writers         │
│  - Runs metrics ticker (every 5 s)          │
│  - Waits on SIGINT / duration               │
└───────────────────┬─────────────────────────┘
                    │  start() / stop()
┌───────────────────▼─────────────────────────┐
│  Network thread  (Boost.Asio io_context)    │
│  - TLS WebSocket connection                 │
│  - Synchronous Beast read loop              │
│  - Parses envelope (stream name → kind)     │
│  - Calls MessageCb under states_mu          │
│    → market_data_writer.write()             │
│    → order_book.apply_*()                   │
│       └→ lob_writer.write() via callback    │
└─────────────────────────────────────────────┘
```

**Lock:** A single `std::mutex` (`states_mu`) serialises the callback. This is deliberately simple and correct. The lock is not on the critical sub-microsecond path for this assignment; for a true HFT pipeline the next step would be an SPSC queue (e.g. a ring buffer) between the network thread and a dedicated writer thread, eliminating the mutex entirely. That refactor is straightforward given the current callback boundary.

**File I/O:** Writes go directly to `std::ofstream` (kernel-buffered). Every 5 seconds the main thread calls `flush()` to make data visible mid-run. A dedicated I/O thread with a ring buffer is the correct next step for multi-symbol high-rate scenarios.

**Beast flat_buffer** is pre-reserved (`reserve(64KB)`) to avoid per-message reallocation on typical depth payloads (≈1–8 KB).

### Timestamp Policy

**Wall-clock receive time** — the timestamp is taken immediately after `wss.read()` returns, using `std::chrono::system_clock` in nanoseconds:

```
recv_ns  = system_clock::now().time_since_epoch() in nanoseconds
recv_tsec  = recv_ns / 1_000_000_000     (int64)
recv_tnsec = recv_ns % 1_000_000_000     (int32, range [0, 999_999_999])
```

This measures the latency from wire to process, which is the HFT-relevant quantity. The same `recv_ts` struct is passed through to the orderbook CSV row for that event so both files are consistently stamped.

Alternative (Binance event time) was not chosen because it reflects exchange time, not receive time, and is only millisecond-resolution.

### Integer Scaling

Binance sends all prices and quantities as decimal **strings** (e.g. `"29000.50"`, `"0.00142"`). These are converted to **fixed-point int64** using scale factor **10^8 (100,000,000)**:

```
price_ticks = round(price_string_as_double × 10^8)
qty_ticks   = round(qty_string_as_double   × 10^8)
```

This is lossless for up to **8 decimal places**, which covers all Binance instruments. The conversion is done with a hand-rolled integer parser (no `strtod`, no `double` intermediary on the critical JSON→LOB path) to avoid floating-point rounding and locale issues.

**Example:**
| String | Ticks (×10^8) |
|--------|--------------|
| `"29000.00"` | `2_900_000_000_000` |
| `"0.00000001"` | `1` |
| `"43250.75"` | `4_325_075_000_000` |

### Reconnect / Gap Handling

| Event | Behaviour |
|-------|-----------|
| WebSocket disconnect | Reconnect with exponential back-off (1 s, 2 s, 4 s … cap 30 s) |
| Each reconnect | `conn_epoch++`, `conn_seq` reset to 0 |
| Depth diff before `depth5` seed | Silently dropped (not yet seeded) |
| `depth5` received | Full book reset + reseed from snapshot |
| Sequence gap (`U > last_u + 1`) | `seq_gaps` counter incremented; book reset to un-seeded state; waits for next `depth5` to reseed |
| Stale diff (`u < last_u`) | Silently discarded |

The `conn_epoch` column in the market-data CSV lets a downstream consumer detect reconnect boundaries. A gap in `conn_seq` within the same epoch signals a parsing failure, not a reconnect.

**U / u / pu semantics (per Binance docs):**
- `U` = first update ID in this event
- `u` = last update ID in this event
- We track `last_u` and require `U ≤ last_u + 1` for contiguous application.

### Order Book Algorithm

```
Bids: std::map<int64_t, int64_t, std::greater<>>   // best bid = begin()
Asks: std::map<int64_t, int64_t>                    // best ask = begin()
```

- **depth5** → `clear()` + repopulate from snapshot. O(5 log 5) = O(1).
- **depth_diff** → for each `[price, qty]` pair: `qty==0` → `erase(price)`, else `map[price]=qty`. O(k log N) where k = levels in diff (typically 1–10), N = total levels.
- **top5 extraction** → iterate first 5 entries of each map. O(5).

Trade-off vs. a flat sorted array: `std::map` has higher constant factor but simpler correctness guarantees for arbitrary insertions/deletions. For a production book you'd use a flat sorted vector or a purpose-built price-level structure.

### Instrument ID

`id` in the orderbook CSV is a **stable numeric instrument ID** for the session, derived as:

```cpp
id = polynomial_hash(symbol_string) % INT32_MAX
   = (sum of char_i * 31^i) % INT32_MAX  (sign-adjusted to non-negative)
```

This gives a deterministic, collision-unlikely integer for any symbol string. It is session-stable (same symbol → same id on every run). Documented here per spec.

**Event type mapping** (the `type` column, single ASCII char):

| Char | Meaning |
|------|---------|
| `S`  | depth5 snapshot (book seeded/reset) |
| `D`  | depthUpdate differential event applied |
| `T`  | trade annotation (book unchanged) |

`side` column is `N` for all current events (depth updates are symmetric; trade side annotation is not implemented in the LOB).

---

## CSV Schema

### market_data_*.csv

```
recv_tsec,recv_tnsec,venue,stream_kind,shard_id,conn_epoch,conn_seq,symbol,payload_json
```

| Column | Type | Description |
|--------|------|-------------|
| `recv_tsec` | int64 | Seconds part of wall-clock receive time |
| `recv_tnsec` | int32 | Nanosecond remainder [0, 999_999_999] |
| `venue` | str | `spot` or `usdm` |
| `stream_kind` | str | `depth_diff`, `depth5`, or `trade` |
| `shard_id` | uint32 | Shard index (0 for single connection) |
| `conn_epoch` | uint32 | Incremented on each reconnect |
| `conn_seq` | uint64 | Monotonic within (shard_id, conn_epoch) |
| `symbol` | str | Uppercase, e.g. `BTCUSDT` |
| `payload_json` | str | Inner Binance data object, RFC 4180-escaped |

### *_orderbook.csv

```
tsec,tnsec,seqNo,id,type,side,bid0,bid1,bid2,bid3,bid4,bid_size0,bid_size1,bid_size2,bid_size3,bid_size4,ask0,ask1,ask2,ask3,ask4,ask_size0,ask_size1,ask_size2,ask_size3,ask_size4
```

26 data columns per row. Prices and sizes are int64 scaled by 10^8.

---

## Sample Run

```bash
mkdir -p output
./build/binance_capture --venue spot --symbols BTCUSDT --duration 30 --output-dir ./output
```

Expected console output:
```
[init] symbol=BTCUSDT md=output/market_data_spot_BTCUSDT_2025-01-15.csv lob=output/market_data_spot_BTCUSDT_2025-01-15_orderbook.csv
[mode] LIVE venue=spot symbols=BTCUSDT
[metrics] msgs=47 depth_diff=20 depth5=10 trade=17 parse_err=0 seq_gaps=0 reconnects=0 rows_market=47 rows_lob=30
[main] Shutting down…
[metrics] final: msgs=142 depth_diff=61 depth5=30 trade=51 ...
```

Verify column count:
```bash
# Market data: 9 columns
awk -F',' 'NR==1{print NF}' output/market_data_spot_BTCUSDT_*.csv
# Expected: 9

# Orderbook: 26 columns
awk -F',' 'NR==2{print NF}' output/market_data_spot_BTCUSDT_*_orderbook.csv
# Expected: 26
```

---

## Running Tests

```bash
cmake --build build --target unit_tests
ctest --test-dir build --output-on-failure
```

Or run directly:
```bash
./build/tests/unit_tests
```

Tests cover:
- `depth5` seeding and top-of-book extraction
- Diff add / remove / zero-qty semantics
- Sequence gap detection and book reset
- Top-5 cap (6th level not in snapshot)
- RFC 4180 CSV quoting
- Integer price/qty scaling (8 decimal places)

---

## Replay Mode

Replay reads a previously captured `market_data_*.csv` and re-delivers every row through the same LOB + CSV pipeline — **no network connection required**. This lets reviewers regenerate `*_orderbook.csv` from saved data deterministically.

```bash
./build/binance_capture \
    --replay ./output/market_data_spot_BTCUSDT_2025-01-15.csv \
    --output-dir ./output_replay
```

The venue and symbol are inferred from each CSV row's columns, so no `--venue` or `--symbols` flags are needed in replay mode.

---

## How to Submit on GitHub

### 1. Initialise and push

```bash
cd binance-lob-capture

git init
git add .
git commit -m "Initial submission: Binance WebSocket capture + LOB"

# Create a new repo on GitHub (via web UI or gh CLI), then:
git remote add origin https://github.com/<your-username>/binance-lob-capture.git
git branch -M main
git push -u origin main
```

### 2. Verify .gitignore excludes build artifacts and CSVs

```bash
# These should produce NO output:
git status --short | grep "build/"
git status --short | grep "\.csv"
git grep -i "api_key\|secret\|password"   # must be empty
```

### 3. Tag your submission

```bash
git tag -a v1.0.0 -m "Submission v1.0.0"
git push origin v1.0.0
```

### 4. Reviewer checklist

| Step | Command |
|------|---------|
| Build from clean | `bash scripts/build_macos.sh` or `bash scripts/build_linux.sh` |
| Live 300s capture | `./build/binance_capture --venue spot --symbols BTCUSDT --duration 300` |
| Column count check | `awk -F',' 'NR==2{print NF}' *_orderbook.csv` → **26** |
| No secrets in repo | `git grep -i "api_key\|secret\|password"` → **empty** |
| Replay works | `./build/binance_capture --replay output/[filename.csv] --output-dir ./replay_out` |
| Tests pass | `ctest --test-dir build --output-on-failure` |
