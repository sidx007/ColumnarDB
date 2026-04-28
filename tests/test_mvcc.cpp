/// @file test_mvcc.cpp
/// @brief Tests for MVCC version chains and transactions.

#include "test_framework.hpp"
#include "concurrency/mvcc.hpp"
#include "concurrency/epoch_gc.hpp"
#include "concurrency/lock_free_queue.hpp"
#include <thread>
#include <cstring>

using namespace columnardb;
using namespace columnardb::test;

TEST_CASE(mvcc_begin_txn) {
    MVCCManager mgr;
    auto* txn = mgr.begin_txn();
    ASSERT_TRUE(txn != nullptr);
    ASSERT_EQ(txn->state, TxnState::ACTIVE);
    ASSERT_GT(txn->txn_id, 0u);
}

TEST_CASE(mvcc_write_read) {
    MVCCManager mgr;
    auto* txn1 = mgr.begin_txn();

    int32_t data = 42;
    auto* chain = mgr.create_chain(txn1, &data, sizeof(data));
    ASSERT_TRUE(chain != nullptr);

    mgr.commit(txn1);

    // New transaction should see the committed value
    auto* txn2 = mgr.begin_txn();
    void* result = mgr.read(txn2, *chain);
    ASSERT_TRUE(result != nullptr);
    ASSERT_EQ(*static_cast<int32_t*>(result), 42);
    mgr.commit(txn2);
}

TEST_CASE(mvcc_snapshot_isolation) {
    MVCCManager mgr;

    // T1 writes a value
    auto* t1 = mgr.begin_txn();
    int32_t v1 = 100;
    auto* chain = mgr.create_chain(t1, &v1, sizeof(v1));
    mgr.commit(t1);

    // T2 starts reading (takes snapshot)
    auto* t2 = mgr.begin_txn();

    // T3 writes a new value
    auto* t3 = mgr.begin_txn();
    int32_t v2 = 200;
    mgr.write(t3, *chain, &v2, sizeof(v2));
    mgr.commit(t3);

    // T2 should still see v1 (100) due to snapshot isolation
    void* result = mgr.read(t2, *chain);
    ASSERT_TRUE(result != nullptr);
    ASSERT_EQ(*static_cast<int32_t*>(result), 100);

    mgr.commit(t2);

    // A new transaction should see v2 (200)
    auto* t4 = mgr.begin_txn();
    result = mgr.read(t4, *chain);
    ASSERT_TRUE(result != nullptr);
    ASSERT_EQ(*static_cast<int32_t*>(result), 200);
    mgr.commit(t4);
}

TEST_CASE(mvcc_rollback) {
    MVCCManager mgr;

    auto* t1 = mgr.begin_txn();
    int32_t v1 = 50;
    auto* chain = mgr.create_chain(t1, &v1, sizeof(v1));
    mgr.commit(t1);

    // T2 writes then rolls back
    auto* t2 = mgr.begin_txn();
    int32_t v2 = 999;
    mgr.write(t2, *chain, &v2, sizeof(v2));
    mgr.rollback(t2);

    // T3 should see original value
    auto* t3 = mgr.begin_txn();
    void* result = mgr.read(t3, *chain);
    ASSERT_TRUE(result != nullptr);
    ASSERT_EQ(*static_cast<int32_t*>(result), 50);
    mgr.commit(t3);
}

TEST_CASE(mvcc_txn_state) {
    MVCCManager mgr;
    auto* txn = mgr.begin_txn();
    ASSERT_EQ(txn->state, TxnState::ACTIVE);

    mgr.commit(txn);
    ASSERT_EQ(txn->state, TxnState::COMMITTED);

    auto* txn2 = mgr.begin_txn();
    mgr.rollback(txn2);
    ASSERT_EQ(txn2->state, TxnState::ABORTED);
}

// ─── Epoch GC Tests ─────────────────────────────────────────────────

TEST_CASE(epoch_gc_basic) {
    EpochGC gc;
    auto slot = gc.register_thread();
    ASSERT_EQ(gc.current_epoch(), 0u);

    gc.advance_epoch();
    ASSERT_EQ(gc.current_epoch(), 1u);

    gc.unregister_thread(slot);
}

TEST_CASE(epoch_gc_safe_epoch) {
    EpochGC gc;
    auto s1 = gc.register_thread();
    auto s2 = gc.register_thread();

    gc.advance_epoch(); // epoch = 1
    gc.enter_epoch(s1); // s1 enters epoch 1
    gc.advance_epoch(); // epoch = 2
    gc.enter_epoch(s2); // s2 enters epoch 2

    // Safe epoch = min(1, 2) = 1
    ASSERT_EQ(gc.safe_epoch(), 1u);

    gc.exit_epoch(s1);
    // Now safe epoch should be 2
    ASSERT_EQ(gc.safe_epoch(), 2u);

    gc.exit_epoch(s2);
    gc.unregister_thread(s1);
    gc.unregister_thread(s2);
}

TEST_CASE(epoch_gc_deferred_free) {
    EpochGC gc;
    auto slot = gc.register_thread();

    bool freed = false;
    gc.defer_free(0, [&freed]() { freed = true; });

    gc.advance_epoch();
    gc.advance_epoch();
    gc.gc();

    ASSERT_TRUE(freed);
    gc.unregister_thread(slot);
}

// ─── Lock-Free Queue Tests ──────────────────────────────────────────

TEST_CASE(lfqueue_basic) {
    LockFreeQueue<int> queue;
    ASSERT_TRUE(queue.empty());

    queue.enqueue(42);
    ASSERT_FALSE(queue.empty());

    auto val = queue.dequeue();
    ASSERT_TRUE(val.has_value());
    ASSERT_EQ(*val, 42);
    ASSERT_TRUE(queue.empty());
}

TEST_CASE(lfqueue_order) {
    LockFreeQueue<int> queue;
    for (int i = 0; i < 100; i++) queue.enqueue(i);
    for (int i = 0; i < 100; i++) {
        auto val = queue.dequeue();
        ASSERT_TRUE(val.has_value());
        ASSERT_EQ(*val, i);
    }
}

TEST_CASE(lfqueue_concurrent) {
    LockFreeQueue<int> queue;
    constexpr int N = 10000;

    // Multiple producers
    std::vector<std::thread> producers;
    for (int t = 0; t < 4; t++) {
        producers.emplace_back([&queue, t]() {
            for (int i = 0; i < N; i++) {
                queue.enqueue(t * N + i);
            }
        });
    }
    for (auto& t : producers) t.join();

    // Single consumer drains all
    int count = 0;
    while (queue.dequeue()) count++;
    ASSERT_EQ(count, 4 * N);
}

int main() {
    return run_all_tests("MVCC/Concurrency");
}
