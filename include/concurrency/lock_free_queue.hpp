#pragma once
/// @file lock_free_queue.hpp
/// @brief MPSC (Multi-Producer Single-Consumer) lock-free queue using CAS.

#include <atomic>
#include <optional>
#include <memory>

namespace columnardb {

/// @brief Lock-free MPSC queue node
template<typename T>
struct LFQNode {
    T data;
    std::atomic<LFQNode*> next{nullptr};

    LFQNode() = default;
    explicit LFQNode(T val) : data(std::move(val)) {}
};

/// @brief Multi-Producer Single-Consumer lock-free queue
///
/// Uses a sentinel node and CAS operations for thread-safe enqueue.
/// Only one thread should dequeue at a time.
template<typename T>
class LockFreeQueue {
public:
    LockFreeQueue() {
        auto* sentinel = new LFQNode<T>();
        head_.store(sentinel, std::memory_order_relaxed);
        tail_.store(sentinel, std::memory_order_relaxed);
    }

    ~LockFreeQueue() {
        // Drain remaining nodes
        while (dequeue()) {}
        delete head_.load(std::memory_order_relaxed);
    }

    // Non-copyable
    LockFreeQueue(const LockFreeQueue&) = delete;
    LockFreeQueue& operator=(const LockFreeQueue&) = delete;

    /// @brief Enqueue a value (thread-safe, lock-free)
    void enqueue(T value) {
        auto* node = new LFQNode<T>(std::move(value));
        LFQNode<T>* prev_tail = tail_.exchange(node, std::memory_order_acq_rel);
        prev_tail->next.store(node, std::memory_order_release);
    }

    /// @brief Dequeue a value (single-consumer only)
    std::optional<T> dequeue() {
        LFQNode<T>* head = head_.load(std::memory_order_acquire);
        LFQNode<T>* next = head->next.load(std::memory_order_acquire);
        if (!next) return std::nullopt;

        head_.store(next, std::memory_order_release);
        T data = std::move(next->data);
        delete head;
        return data;
    }

    /// @brief Check if queue is empty (approximate — may have races)
    bool empty() const {
        LFQNode<T>* head = head_.load(std::memory_order_acquire);
        return head->next.load(std::memory_order_acquire) == nullptr;
    }

private:
    std::atomic<LFQNode<T>*> head_;
    std::atomic<LFQNode<T>*> tail_;
};

} // namespace columnardb
