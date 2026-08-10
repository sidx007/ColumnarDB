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

- **⚡ SIMD Acceleration**: AVX2-vectorized kernels for scans achieving up to **4.1 GB/s** throughput.
- **📦 Columnar Storage**: Optimized memory layout with Null Bitmaps and Dictionary/RLE compression (~9:1 for low-cardinality strings).
- **🌳 B+ Tree Indexing**: Custom high-fanout (order-16) index with hand-over-hand locking.
- **🔄 MVCC Concurrency**: Multi-Version Concurrency Control with Snapshot Isolation and Epoch-based GC.
- **🧠 Custom Allocators**: Slab and Arena allocators outperforming `malloc` by **1.3–4.2×** (measured on 100K-cycle benchmarks).
- **📜 SQL Compiler**: Hand-written recursive-descent parser supporting a significant subset of SQL.
- **🌋 Volcano Executor**: Vectorized iterator model (1024-row batches) for clean operator composability. Filters + aggregations process **3–5M rows/s** on a laptop-class CPU.

---

## 📊 Performance Benchmarks

All measurements taken on an **Intel Core i5-8365U @ 1.90 GHz (4C/8T)** with MSVC AVX2, C++17, Release build.

### Scan Throughput (10M int32 rows)
| Operation | Scalar | SIMD (AVX2) | Speedup |
|:---|:---:|:---:|:---:|
| Equality Scan | 3.2 GB/s | **4.1 GB/s** | 1.3x |
| Range Scan | 2.5 GB/s | **2.6 GB/s** | 1.0x |
| Bitmap AND (156K words) | — | **37.4 GB/s** | — |

### Query Latency (100K rows, 4-column table)
| Query | Latency | Throughput |
|:---|:---:|:---:|
| `SELECT id, value FROM bench` (full scan) | 49.76 ms | 2.0M rows/s |
| `SELECT id FROM bench WHERE value > 500` | 33.66 ms | 3.0M rows/s |
| `SELECT COUNT(*) FROM bench` | 20.21 ms | 4.9M rows/s |
| `SELECT category, SUM(value) … GROUP BY category` | 51.54 ms | 1.9M rows/s |
| `SELECT id FROM bench LIMIT 100` | **0.27 ms** | — |

### Memory Allocation (100K alloc/free cycles)
| Size Class | Slab Allocator | std::malloc | Speedup |
|:---|:---:|:---:|:---:|
| 8 B | **6.88 ms** | 8.94 ms | 1.3x |
| 16 B | **7.00 ms** | 10.30 ms | 1.5x |
| 32 B | **7.96 ms** | 12.79 ms | 1.6x |
| 64 B | **6.81 ms** | 15.18 ms | 2.2x |
| 128 B | **8.30 ms** | 23.00 ms | 2.8x |
| 256 B | **16.47 ms** | 32.90 ms | 2.0x |
| 512 B | **11.75 ms** | 48.98 ms | **4.2x** |

### Compression (10M rows)
| Data Pattern | Dictionary | RLE | Notes |
|:---|:---:|:---:|:---|
| int32 — 100 distinct | ~200 ms (1:1) | ~172 ms | RLE shines on sorted data (up to ~100:1) |
| int32 — unique | ~1479 ms | ~177 ms | Dict overhead on high-cardinality data |
| VARCHAR — 26 distinct | ~977 ms (~9:1) | ~1161 ms | String overhead eliminated via index |

### Data Ingestion
| Operation | Rate |
|:---|:---:|
| Bulk insert (4 INT columns, direct API) | **2.7M rows/s** |

---

## 🚀 Getting Started

### Prerequisites
- **Compiler**: GCC 9+, Clang 10+, or MSVC 2019+
- **Build System**: CMake 3.20+
- **Architecture**: x86_64 (AVX2 recommended)

### Build

**Linux / macOS**
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

**Windows (PowerShell)**
```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Run Tests & Benchmarks

**Linux / macOS**
```bash
# Run individual test suites
./build/test_column
./build/test_executor
./build/test_sql_parser
./build/test_bplus_tree
./build/test_mvcc
./build/test_planner
./build/test_simd_kernels
./build/test_allocator
./build/test_stress

# Run benchmarks
./build/bench_scan
./build/bench_query
./build/bench_allocator
./build/bench_compress
```

**Windows (PowerShell)**
```powershell
# Run individual test suites
.\build\test_column.exe
.\build\test_executor.exe
.\build\test_sql_parser.exe
.\build\test_bplus_tree.exe
.\build\test_mvcc.exe
.\build\test_planner.exe
.\build\test_simd_kernels.exe
.\build\test_allocator.exe
.\build\test_stress.exe

# Run benchmarks
.\build\bench_scan.exe
.\build\bench_query.exe
.\build\bench_allocator.exe
.\build\bench_compress.exe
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
