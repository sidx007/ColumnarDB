#pragma once
/// @file mvcc.hpp
/// @brief Multi-Version Concurrency Control with version chains and transactions.

#include <cstdint>
#include <atomic>
#include <memory>
#include <vector>
#include <mutex>
#include <optional>
#include <functional>
#include <unordered_map>

namespace columnardb {

class EpochGC;

/// @brief Transaction ID / timestamp type
using TxnId = uint64_t;
constexpr TxnId TXN_ID_INVALID = 0;
constexpr TxnId TXN_TS_MAX = UINT64_MAX;

/// @brief A version record in the version chain
struct VersionRecord {
    TxnId txn_id;       ///< Transaction that created this version
    TxnId begin_ts;     ///< Visible from this timestamp
    TxnId end_ts;       ///< Invisible from this timestamp (MAX = still active)
    void* data_ptr;     ///< Pointer to the row data
    size_t data_size;   ///< Size of the data
    VersionRecord* next;///< Next (older) version in the chain

    VersionRecord()
        : txn_id(0), begin_ts(0), end_ts(TXN_TS_MAX)
        , data_ptr(nullptr), data_size(0), next(nullptr) {}
};

/// @brief Version chain head for a single row
struct VersionChain {
    VersionRecord* head = nullptr;  ///< Most recent version
    std::mutex mtx;                 ///< Protects the chain
};

/// @brief Transaction state
enum class TxnState {
    ACTIVE,
    COMMITTED,
    ABORTED
};

/// @brief Transaction context
struct TxnContext {
    TxnId txn_id;
    TxnId read_ts;          ///< Snapshot timestamp for reads
    TxnState state = TxnState::ACTIVE;
    std::vector<std::pair<VersionChain*, VersionRecord*>> write_set;
};

/// @brief MVCC manager — manages transactions and version chains
class MVCCManager {
public:
    explicit MVCCManager(EpochGC* gc = nullptr);
    ~MVCCManager();

    /// @brief Begin a new transaction
    TxnContext* begin_txn();

    /// @brief Commit a transaction
    bool commit(TxnContext* txn);

    /// @brief Rollback/abort a transaction
    void rollback(TxnContext* txn);

    /// @brief Read the visible version of a row for the given transaction
    void* read(TxnContext* txn, VersionChain& chain) const;

    /// @brief Write a new version of a row (first-writer-wins conflict detection)
    bool write(TxnContext* txn, VersionChain& chain, void* data, size_t size);

    /// @brief Create a new version chain with initial data
    VersionChain* create_chain(TxnContext* txn, void* data, size_t size);

    /// @brief Current global timestamp
    TxnId current_ts() const { return global_ts_.load(std::memory_order_acquire); }

    /// @brief Number of active transactions
    size_t active_txn_count() const;

    /// @brief Get all version records eligible for GC (end_ts < safe_ts)
    std::vector<VersionRecord*> get_reclaimable(TxnId safe_ts);

private:
    std::atomic<TxnId> global_ts_{1};
    std::mutex txn_lock_;
    std::vector<std::unique_ptr<TxnContext>> transactions_;
    std::vector<std::unique_ptr<VersionChain>> chains_;
    std::vector<std::unique_ptr<VersionRecord>> all_versions_;
    EpochGC* gc_ = nullptr;

    /// @brief Allocate a new version record
    VersionRecord* alloc_version();
};

} // namespace columnardb
