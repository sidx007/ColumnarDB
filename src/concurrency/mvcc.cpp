/// @file mvcc.cpp
/// @brief Implementation of MVCC version chain management and transactions.

#include "concurrency/mvcc.hpp"
#include "concurrency/epoch_gc.hpp"
#include <algorithm>
#include <cstring>
#include <cassert>

namespace columnardb {

MVCCManager::MVCCManager(EpochGC* gc) : gc_(gc) {}
MVCCManager::~MVCCManager() {
    // Clean up version data
    for (auto& ver : all_versions_) {
        if (ver->data_ptr) {
            std::free(ver->data_ptr);
            ver->data_ptr = nullptr;
        }
    }
}

VersionRecord* MVCCManager::alloc_version() {
    auto ver = std::make_unique<VersionRecord>();
    auto* ptr = ver.get();
    all_versions_.push_back(std::move(ver));
    return ptr;
}

TxnContext* MVCCManager::begin_txn() {
    std::lock_guard<std::mutex> lock(txn_lock_);
    auto txn = std::make_unique<TxnContext>();
    txn->txn_id = global_ts_.fetch_add(1, std::memory_order_acq_rel);
    txn->read_ts = txn->txn_id;
    txn->state = TxnState::ACTIVE;
    auto* ptr = txn.get();
    transactions_.push_back(std::move(txn));
    return ptr;
}

bool MVCCManager::commit(TxnContext* txn) {
    if (txn->state != TxnState::ACTIVE) return false;

    TxnId commit_ts = global_ts_.fetch_add(1, std::memory_order_acq_rel);

    // Set begin_ts for all written versions
    for (auto& [chain, ver] : txn->write_set) {
        std::lock_guard<std::mutex> lock(chain->mtx);
        ver->begin_ts = commit_ts;
        // Set end_ts on the previous version
        if (ver->next) {
            ver->next->end_ts = commit_ts;
        }
    }

    txn->state = TxnState::COMMITTED;
    return true;
}

void MVCCManager::rollback(TxnContext* txn) {
    if (txn->state != TxnState::ACTIVE) return;

    // Remove written versions from chains
    for (auto& [chain, ver] : txn->write_set) {
        std::lock_guard<std::mutex> lock(chain->mtx);
        if (chain->head == ver) {
            chain->head = ver->next;
        }
        // Free the data
        if (ver->data_ptr) {
            if (gc_) {
                void* ptr = ver->data_ptr;
                ver->data_ptr = nullptr;
                gc_->defer_free(gc_->current_epoch(), [ptr]() {
                    std::free(ptr);
                });
            } else {
                std::free(ver->data_ptr);
                ver->data_ptr = nullptr;
            }
        }
    }

    txn->state = TxnState::ABORTED;
}

void* MVCCManager::read(TxnContext* txn, VersionChain& chain) const {
    std::lock_guard<std::mutex> lock(chain.mtx);
    VersionRecord* ver = chain.head;
    while (ver) {
        if (ver->begin_ts <= txn->read_ts && txn->read_ts < ver->end_ts) {
            return ver->data_ptr;
        }
        ver = ver->next;
    }
    return nullptr;
}

bool MVCCManager::write(TxnContext* txn, VersionChain& chain, void* data, size_t size) {
    std::lock_guard<std::mutex> lock(chain.mtx);

    // First-writer-wins: check if another uncommitted writer exists
    VersionRecord* current = chain.head;
    if (current && current->end_ts == TXN_TS_MAX && current->txn_id != txn->txn_id) {
        // Check if it's from an active transaction (conflict!)
        // Simple heuristic: if begin_ts is 0 (not yet committed), it's in-flight
        if (current->begin_ts == 0 || current->begin_ts > txn->read_ts) {
            return false; // Write-write conflict
        }
    }

    // Allocate new version
    auto* ver = alloc_version();
    ver->txn_id = txn->txn_id;
    ver->begin_ts = 0; // Will be set on commit
    ver->end_ts = TXN_TS_MAX;

    // Copy data
    ver->data_ptr = std::malloc(size);
    std::memcpy(ver->data_ptr, data, size);
    ver->data_size = size;

    // Link into chain
    ver->next = chain.head;
    chain.head = ver;

    // Record in write set
    txn->write_set.push_back({&chain, ver});
    return true;
}

VersionChain* MVCCManager::create_chain(TxnContext* txn, void* data, size_t size) {
    auto chain = std::make_unique<VersionChain>();
    auto* chain_ptr = chain.get();

    auto* ver = alloc_version();
    ver->txn_id = txn->txn_id;
    ver->begin_ts = 0;
    ver->end_ts = TXN_TS_MAX;
    ver->data_ptr = std::malloc(size);
    std::memcpy(ver->data_ptr, data, size);
    ver->data_size = size;

    chain_ptr->head = ver;
    txn->write_set.push_back({chain_ptr, ver});

    std::lock_guard<std::mutex> lock(txn_lock_);
    chains_.push_back(std::move(chain));
    return chain_ptr;
}

size_t MVCCManager::active_txn_count() const {
    size_t count = 0;
    for (auto& txn : transactions_) {
        if (txn->state == TxnState::ACTIVE) count++;
    }
    return count;
}

std::vector<VersionRecord*> MVCCManager::get_reclaimable(TxnId safe_ts) {
    std::vector<VersionRecord*> result;
    for (auto& ver : all_versions_) {
        if (ver->end_ts < safe_ts && ver->data_ptr) {
            result.push_back(ver.get());
        }
    }
    return result;
}

} // namespace columnardb
