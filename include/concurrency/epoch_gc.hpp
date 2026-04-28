#pragma once
/// @file epoch_gc.hpp
/// @brief Epoch-based garbage collection for safe memory reclamation.

#include <cstdint>
#include <atomic>
#include <vector>
#include <mutex>
#include <thread>
#include <functional>

namespace columnardb {

/// @brief Maximum number of threads tracked by the epoch GC
constexpr size_t MAX_EPOCH_THREADS = 64;

/// @brief Epoch-based garbage collector for reclaiming old version records.
///
/// Each thread registers its current epoch. The safe epoch is the minimum
/// across all active threads. Records with end_ts < safe_epoch can be reclaimed.
class EpochGC {
public:
    EpochGC();
    ~EpochGC();

    /// @brief Register the current thread and return its slot index
    size_t register_thread();

    /// @brief Unregister a thread
    void unregister_thread(size_t slot);

    /// @brief Enter an epoch (call at start of operation)
    void enter_epoch(size_t slot);

    /// @brief Exit an epoch (call at end of operation)
    void exit_epoch(size_t slot);

    /// @brief Advance the global epoch
    void advance_epoch();

    /// @brief Get the current global epoch
    uint64_t current_epoch() const { return global_epoch_.load(std::memory_order_acquire); }

    /// @brief Compute the safe epoch (min across all active threads)
    uint64_t safe_epoch() const;

    /// @brief Add a deferred free callback
    void defer_free(uint64_t epoch, std::function<void()> callback);

    /// @brief Reclaim all garbage up to safe epoch
    void gc();

    /// @brief Start background GC thread
    void start_gc_thread(std::chrono::milliseconds interval = std::chrono::milliseconds(100));

    /// @brief Stop background GC thread
    void stop_gc_thread();

private:
    struct alignas(64) EpochSlot {
        std::atomic<uint64_t> epoch{UINT64_MAX};
        std::atomic<bool> active{false};
    };

    std::array<EpochSlot, MAX_EPOCH_THREADS> slots_;
    std::atomic<uint64_t> global_epoch_{0};
    std::atomic<size_t> next_slot_{0};

    struct DeferredFree {
        uint64_t epoch;
        std::function<void()> callback;
    };

    std::mutex gc_lock_;
    std::vector<DeferredFree> deferred_;

    std::atomic<bool> gc_running_{false};
    std::thread gc_thread_;
};

/// @brief RAII guard for epoch enter/exit
class EpochGuard {
public:
    EpochGuard(EpochGC& gc, size_t slot) : gc_(gc), slot_(slot) {
        gc_.enter_epoch(slot_);
    }
    ~EpochGuard() { gc_.exit_epoch(slot_); }
    EpochGuard(const EpochGuard&) = delete;
    EpochGuard& operator=(const EpochGuard&) = delete;
private:
    EpochGC& gc_;
    size_t slot_;
};

} // namespace columnardb
