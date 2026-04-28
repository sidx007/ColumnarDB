/// @file epoch_gc.cpp
/// @brief Implementation of epoch-based garbage collection.

#include "concurrency/epoch_gc.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace columnardb {

EpochGC::EpochGC() = default;

EpochGC::~EpochGC() {
    stop_gc_thread();
    // Run final GC
    gc();
}

size_t EpochGC::register_thread() {
    size_t slot = next_slot_.fetch_add(1, std::memory_order_relaxed);
    if (slot >= MAX_EPOCH_THREADS) {
        // Wrap around and find a free slot
        for (size_t i = 0; i < MAX_EPOCH_THREADS; i++) {
            bool expected = false;
            if (slots_[i].active.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                return i;
            }
        }
        throw std::runtime_error("Too many threads registered with EpochGC");
    }
    slots_[slot].active.store(true, std::memory_order_release);
    return slot;
}

void EpochGC::unregister_thread(size_t slot) {
    slots_[slot].epoch.store(UINT64_MAX, std::memory_order_release);
    slots_[slot].active.store(false, std::memory_order_release);
}

void EpochGC::enter_epoch(size_t slot) {
    slots_[slot].epoch.store(global_epoch_.load(std::memory_order_acquire),
                             std::memory_order_release);
}

void EpochGC::exit_epoch(size_t slot) {
    slots_[slot].epoch.store(UINT64_MAX, std::memory_order_release);
}

void EpochGC::advance_epoch() {
    global_epoch_.fetch_add(1, std::memory_order_acq_rel);
}

uint64_t EpochGC::safe_epoch() const {
    uint64_t min_epoch = UINT64_MAX;
    for (size_t i = 0; i < MAX_EPOCH_THREADS; i++) {
        if (slots_[i].active.load(std::memory_order_acquire)) {
            uint64_t e = slots_[i].epoch.load(std::memory_order_acquire);
            if (e < min_epoch) min_epoch = e;
        }
    }
    return min_epoch;
}

void EpochGC::defer_free(uint64_t epoch, std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(gc_lock_);
    deferred_.push_back({epoch, std::move(callback)});
}

void EpochGC::gc() {
    uint64_t safe = safe_epoch();
    std::lock_guard<std::mutex> lock(gc_lock_);

    auto it = std::remove_if(deferred_.begin(), deferred_.end(),
        [safe](const DeferredFree& df) {
            if (df.epoch < safe) {
                df.callback();
                return true;
            }
            return false;
        });
    deferred_.erase(it, deferred_.end());
}

void EpochGC::start_gc_thread(std::chrono::milliseconds interval) {
    if (gc_running_.exchange(true)) return;
    gc_thread_ = std::thread([this, interval]() {
        while (gc_running_.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(interval);
            advance_epoch();
            gc();
        }
    });
}

void EpochGC::stop_gc_thread() {
    gc_running_.store(false, std::memory_order_release);
    if (gc_thread_.joinable()) {
        gc_thread_.join();
    }
}

} // namespace columnardb
