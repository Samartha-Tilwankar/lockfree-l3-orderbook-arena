#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <vector>

namespace infra::lob {

enum class Side : std::uint8_t { Bid = 0, Ask = 1 };

struct alignas(64) OrderNode {
  std::uint64_t order_id{0};
  std::uint32_t price_tick{0};
  std::uint32_t qty{0};
  Side side{Side::Bid};
  bool active{false};
  std::int32_t prev{-1};
  std::int32_t next{-1};
};

struct PriceLevel {
  std::int32_t head{-1};
  std::int32_t tail{-1};
  std::uint64_t total_qty{0};
  std::uint32_t order_count{0};
};

/// Zero-allocation L3 Order Book with pre-allocated Slab Arena, intrusive price-level queues,
/// open-addressed power-of-two order hash table, and 64-bit hardware bitscan BBO lookup.
template <std::size_t MaxTicks = 4096, std::size_t PoolCapacity = 65536>
class L3OrderBookArena {
  static_assert((MaxTicks % 64) == 0, "MaxTicks must be a multiple of 64");
  static_assert((PoolCapacity & (PoolCapacity - 1)) == 0, "PoolCapacity must be a power of 2");

 public:
  static constexpr std::size_t kBitmapWords = MaxTicks / 64;
  static constexpr std::size_t kHashCap = PoolCapacity * 2;
  static constexpr std::size_t kHashMask = kHashCap - 1;

  explicit L3OrderBookArena(std::uint32_t base_tick = 10000)
      : base_tick_(base_tick),
        pool_(PoolCapacity),
        free_stack_(PoolCapacity),
        hash_keys_(kHashCap, 0),
        hash_vals_(kHashCap, -1) {
    for (std::size_t i = 0; i < PoolCapacity; ++i) {
      free_stack_[i] = static_cast<std::int32_t>(PoolCapacity - 1 - i);
    }
    free_top_ = static_cast<std::int32_t>(PoolCapacity);
  }

  bool add_order(std::uint64_t order_id, Side side, std::uint32_t price_tick, std::uint32_t qty) noexcept {
    if (qty == 0 || price_tick < base_tick_ || price_tick >= base_tick_ + MaxTicks) return false;
    if (free_top_ <= 0) return false;

    const std::int32_t idx = free_stack_[--free_top_];
    OrderNode& node = pool_[static_cast<std::size_t>(idx)];
    node.order_id = order_id;
    node.price_tick = price_tick;
    node.qty = qty;
    node.side = side;
    node.active = true;
    node.prev = -1;
    node.next = -1;

    const std::size_t off = price_tick - base_tick_;
    PriceLevel& lvl = (side == Side::Bid) ? bids_[off] : asks_[off];
    if (lvl.tail == -1) {
      lvl.head = idx;
      lvl.tail = idx;
      set_bit(side, off);
    } else {
      pool_[static_cast<std::size_t>(lvl.tail)].next = idx;
      node.prev = lvl.tail;
      lvl.tail = idx;
    }
    lvl.total_qty += qty;
    ++lvl.order_count;
    hash_insert(order_id, idx);
    return true;
  }

  bool cancel_order(std::uint64_t order_id) noexcept {
    const std::int32_t idx = hash_find(order_id);
    if (idx < 0) return false;
    OrderNode& node = pool_[static_cast<std::size_t>(idx)];
    if (!node.active) return false;

    const std::size_t off = node.price_tick - base_tick_;
    PriceLevel& lvl = (node.side == Side::Bid) ? bids_[off] : asks_[off];

    if (node.prev >= 0) pool_[static_cast<std::size_t>(node.prev)].next = node.next;
    else lvl.head = node.next;

    if (node.next >= 0) pool_[static_cast<std::size_t>(node.next)].prev = node.prev;
    else lvl.tail = node.prev;

    lvl.total_qty -= node.qty;
    --lvl.order_count;
    if (lvl.order_count == 0) clear_bit(node.side, off);

    node.active = false;
    hash_erase(order_id);
    free_stack_[free_top_++] = idx;
    return true;
  }

  std::uint32_t best_bid_tick() const noexcept {
    for (int w = static_cast<int>(kBitmapWords) - 1; w >= 0; --w) {
      const std::uint64_t word = bid_bitmap_[static_cast<std::size_t>(w)];
      if (word != 0) {
        const int bit = 63 - std::countl_zero(word);
        return base_tick_ + static_cast<std::uint32_t>(w * 64 + bit);
      }
    }
    return 0;
  }

  std::uint32_t best_ask_tick() const noexcept {
    for (std::size_t w = 0; w < kBitmapWords; ++w) {
      const std::uint64_t word = ask_bitmap_[w];
      if (word != 0) {
        const int bit = std::countr_zero(word);
        return base_tick_ + static_cast<std::uint32_t>(w * 64 + bit);
      }
    }
    return std::numeric_limits<std::uint32_t>::max();
  }

  double top_of_book_imbalance() const noexcept {
    const auto bb = best_bid_tick();
    const auto ba = best_ask_tick();
    if (bb == 0 || ba == std::numeric_limits<std::uint32_t>::max()) return 0.0;
    const double bq = static_cast<double>(bids_[bb - base_tick_].total_qty);
    const double aq = static_cast<double>(asks_[ba - base_tick_].total_qty);
    return (bq + aq > 0.0) ? (bq - aq) / (bq + aq) : 0.0;
  }

 private:
  void set_bit(Side s, std::size_t off) noexcept {
    auto& bm = (s == Side::Bid) ? bid_bitmap_ : ask_bitmap_;
    bm[off >> 6] |= (1ull << (off & 63));
  }

  void clear_bit(Side s, std::size_t off) noexcept {
    auto& bm = (s == Side::Bid) ? bid_bitmap_ : ask_bitmap_;
    bm[off >> 6] &= ~(1ull << (off & 63));
  }

  static std::size_t mix64(std::uint64_t k) noexcept {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return static_cast<std::size_t>(k);
  }

  void hash_insert(std::uint64_t key, std::int32_t val) noexcept {
    std::size_t slot = mix64(key) & kHashMask;
    while (hash_keys_[slot] != 0 && hash_keys_[slot] != key) {
      slot = (slot + 1) & kHashMask;
    }
    hash_keys_[slot] = key;
    hash_vals_[slot] = val;
  }

  std::int32_t hash_find(std::uint64_t key) const noexcept {
    std::size_t slot = mix64(key) & kHashMask;
    while (hash_keys_[slot] != 0) {
      if (hash_keys_[slot] == key) return hash_vals_[slot];
      slot = (slot + 1) & kHashMask;
    }
    return -1;
  }

  void hash_erase(std::uint64_t key) noexcept {
    std::size_t slot = mix64(key) & kHashMask;
    while (hash_keys_[slot] != 0) {
      if (hash_keys_[slot] == key) {
        hash_vals_[slot] = -1;
        return;
      }
      slot = (slot + 1) & kHashMask;
    }
  }

  std::uint32_t base_tick_;
  std::vector<OrderNode> pool_;
  std::vector<std::int32_t> free_stack_;
  std::int32_t free_top_{0};
  std::vector<std::uint64_t> hash_keys_;
  std::vector<std::int32_t> hash_vals_;
  std::array<PriceLevel, MaxTicks> bids_{};
  std::array<PriceLevel, MaxTicks> asks_{};
  std::array<std::uint64_t, kBitmapWords> bid_bitmap_{};
  std::array<std::uint64_t, kBitmapWords> ask_bitmap_{};
};

}  // namespace infra::lob
