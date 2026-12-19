# Cache-Aligned Lock-Free L3 Order Book Arena (C++20)

Zero-heap-allocation Level-3 Order Book engineered for sub-microsecond market-making and microstructure research.

## Key Engineering Primitives
- **Pre-Allocated Slab Arena (`alignas(64) OrderNode`)**: Eliminates `malloc`/`free` tail latency on the hot path.
- **Intrusive Price-Level FIFO Queues**: O(1) order insertion and cancellation via index-linked `prev`/`next` pointers.
- **Open-Addressed Order Hash Map**: Power-of-two probing with SplitMix64 hashing — zero `std::unordered_map` node allocations.
- **64-Bit Hardware Bitscan BBO (`std::countl_zero` / `std::countr_zero`)**: Constant-time Best Bid / Best Ask discovery across 4,096 dense price ticks plus live L1 order-book imbalance.

Author: **Samartha Tilwankar** ([samartha.online](https://samartha.online))
