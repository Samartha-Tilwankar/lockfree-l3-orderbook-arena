#include "l3_orderbook_arena.hpp"
#include <chrono>
#include <iostream>

using namespace infra::lob;

int main() {
  L3OrderBookArena<4096, 65536> book(10000);
  constexpr std::uint64_t kOrders = 40'000;

  const auto t0 = std::chrono::steady_clock::now();
  for (std::uint64_t i = 1; i <= kOrders; ++i) {
    const Side side = (i % 2 == 0) ? Side::Bid : Side::Ask;
    const std::uint32_t px = (side == Side::Bid) ? (11950 - static_cast<std::uint32_t>(i % 40))
                                                 : (11955 + static_cast<std::uint32_t>(i % 40));
    (void)book.add_order(i, side, px, 100 + static_cast<std::uint32_t>(i % 50));
  }
  for (std::uint64_t i = 1; i <= kOrders / 2; ++i) {
    (void)book.cancel_order(i);
  }
  const auto t1 = std::chrono::steady_clock::now();
  const auto total_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
  const double ops_per_sec = (static_cast<double>(kOrders * 1.5) / static_cast<double>(total_ns)) * 1e9;

  std::cout << "Cache-Aligned L3 Order Book Arena Benchmark\n"
            << "Best Bid Tick: " << book.best_bid_tick()
            << " | Best Ask Tick: " << book.best_ask_tick()
            << " | L1 Imbalance: " << book.top_of_book_imbalance() << "\n"
            << "Throughput: " << (ops_per_sec / 1e6) << "M ops/sec\n";
  return 0;
}
