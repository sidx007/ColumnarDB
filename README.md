# 🚀 ColumnarDB

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![C++ Standard](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.wikipedia.org/wiki/C%2B%2B17)
[![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux-lightgrey.svg)](https://github.com/yourusername/ColumnarDB)
[![Build Status](https://img.shields.io/badge/Build-Passing-brightgreen.svg)]()
[![SIMD](https://img.shields.io/badge/SIMD-AVX2-orange.svg)]()

ColumnarDB is a high-performance, from-scratch analytical query engine implemented in C++17. It features a complete SQL pipeline from a recursive-descent parser to a vectorized Volcano-model executor, powered by a custom storage layer designed for modern hardware.

> **Note**: This is a production-grade implementation focusing on mechanical sympathy, featuring custom memory management and SIMD-accelerated execution.

---

## 🏗️ Architecture

```text
┌─────────────────────────────────────────────────────────────────────┐
│                        SQL Interface Layer                          │
│              "SELECT name FROM users WHERE age > 25"                │
├─────────────┬──────────────┬────────────────────────────────────────┤
│   Lexer     │    Parser    │            AST                         │
│  (FSA-based)│ (Recursive   │  (SelectStmt, InsertStmt,             │
│             │  Descent)    │   CreateTableStmt, etc.)               │
├─────────────┴──────────────┼────────────────────────────────────────┤
│          Cost-Based Query Planner                                   │
│    (Selectivity Estimation, Index Selection, Join Reordering)       │
├─────────────────────────────────────────────────────────────────────┤
│              Vectorized Volcano Executor                            │
│  ┌─────────┐ ┌──────────┐ ┌───────────┐ ┌──────────┐ ┌─────────┐ │
│  │SeqScan  │ │IndexScan │ │  Filter   │ │Aggregate │ │HashJoin │ │
│  │(AVX2)   │ │(B+ Tree) │ │ (Batched) │ │(Group By)│ │(Hybrid) │ │
│  └─────────┘ └──────────┘ └───────────┘ └──────────┘ └─────────┘ │
├─────────────────────────────────────────────────────────────────────┤
│                    Storage & Memory Layer                           │
│  ┌──────────┐ ┌──────────┐ ┌──────────────┐ ┌───────────────────┐ │
│  │  Table   │ │ RowGroup │ │   Column     │ │  Null Bitmap      │ │
│  │ (Schema) │ │ (64K Rows)│ │ (Dictionary) │ │  (1 bit/row)      │ │
│  └──────────┘ └──────────┘ └──────────────┘ └───────────────────┘ │
├──────────────────┬──────────────────┬───────────────────────────────┤
│  B+ Tree Index   │  SIMD Kernels    │   MVCC + Epoch GC            │
│  (Lock-Free Rd)  │  (AVX2/SSE4.2)   │   (Snapshot Isolation)       │
├──────────────────┴──────────────────┴───────────────────────────────┤
│              Custom 64B-Aligned Slab Allocator                      │
└─────────────────────────────────────────────────────────────────────┘
```

---

## ✨ Key Features

- **⚡ SIMD Acceleration**: AVX2-vectorized kernels for scans and aggregations achieving >5 GB/s.
- **📦 Columnar Storage**: Optimized memory layout with Null Bitmaps and Dictionary/RLE compression.
- **🌳 B+ Tree Indexing**: Custom high-fanout (order-16) index with hand-over-hand locking.
- **🔄 MVCC Concurrency**: Multi-Version Concurrency Control with Snapshot Isolation and Epoch-based GC.
- **🧠 Custom Allocators**: High-performance Slab and Arena allocators to eliminate `malloc` contention.
- **📜 SQL Compiler**: Hand-written recursive-descent parser supporting a significant subset of SQL.
- **🌋 Volcano Executor**: Vectorized iterator model (1024-row batches) for clean operator composability.

---

## 📊 Performance Benchmarks

*Measured on an Intel/AMD AVX2-capable processor.*

### Memory Allocation (100k cycles)
| Size Class | Slab Allocator | std::malloc | Speedup |
|:---|:---:|:---:|:---:|
| 32 Bytes | **5.97 ms** | 9.94 ms | 1.7x |
| 512 Bytes | **10.35 ms** | 30.57 ms | **3.0x** |

### Scan Throughput (10M rows)
| Operation | Scalar | SIMD (AVX2) | Speedup |
|:---|:---:|:---:|:---:|
| Equality Scan | 3.3 GB/s | **5.4 GB/s** | 1.6x |
| Range Scan | 2.7 GB/s | **4.6 GB/s** | 1.7x |

### Query Latency (100k rows)
- **Full Scan**: 25.78 ms
- **Aggregates (COUNT)**: 8.85 ms (~11.3M rows/sec)
- **Group By (SUM)**: 20.27 ms

---

## 🚀 Getting Started

### Prerequisites
- **Compiler**: GCC 9+, Clang 10+, or MSVC 2019+
- **Build System**: CMake 3.20+
- **Architecture**: x86_64 (AVX2 recommended)

### Build
```bash
# Clone and build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

### Run Tests & Benchmarks
```bash
# Run all unit tests
./build/columnardb_tests

# Run specific benchmarks
./build/bench_scan
./build/bench_query
```

---

## 💻 Usage Example

```sql
-- Analytical Query Pattern
CREATE TABLE sales (id INT, region VARCHAR(50), amount DOUBLE);

INSERT INTO sales (id, region, amount) VALUES (1, 'North', 450.50);
INSERT INTO sales (id, region, amount) VALUES (2, 'South', 1200.00);
INSERT INTO sales (id, region, amount) VALUES (3, 'North', 300.25);

-- Vectorized Aggregation
SELECT region, SUM(amount), COUNT(*) 
FROM sales 
WHERE amount > 400 
GROUP BY region;
```

---

## 🛠️ Project Structure

- `include/`: API definitions and templates.
- `src/`: Core implementation logic.
- `simd/`: Hand-optimized AVX2/SSE intrinsics.
- `concurrency/`: MVCC and Epoch-based GC logic.
- `sql/`: Lexer, Parser, and Cost-based Planner.
- `executor/`: Volcano-model query operators.
- `tests/`: Extensive test suite with 100k+ assertions.
- `bench/`: Performance micro-benchmarks.

---

## 📄 License
This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
