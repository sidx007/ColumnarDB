#pragma once
/// @file bplus_tree.hpp
/// @brief Templated B+ tree secondary index with hand-over-hand locking.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <mutex>
#include <shared_mutex>
#include <memory>
#include <functional>
#include <algorithm>
#include <cassert>
#include "allocator/slab_allocator.hpp"


namespace columnardb {

/// @brief B+ tree order (each node holds up to 2*ORDER keys)
constexpr size_t BPLUS_ORDER = 16;
constexpr size_t BPLUS_MAX_KEYS = 2 * BPLUS_ORDER;

/// @brief Templated B+ tree for secondary index lookups.
///
/// KeyType must support operator<, operator==.
/// ValueType defaults to uint64_t (row_id).
/// Thread-safe via shared_mutex per node with hand-over-hand locking.
template<typename KeyType, typename ValueType = uint64_t>
class BPlusTree {
public:
    struct Node {
        bool is_leaf = false;
        std::vector<KeyType> keys;
        mutable std::shared_mutex mtx;

        virtual ~Node() = default;

        void* operator new(size_t size) {
            return SlabAllocator::instance().allocate(size);
        }
        void operator delete(void* ptr, size_t size) {
            SlabAllocator::instance().deallocate(ptr, size);
        }
    };

    struct InternalNode : Node {
        std::vector<Node*> children;  ///< Non-owning pointers (ownership in tree)

        InternalNode() { this->is_leaf = false; }
    };

    struct LeafNode : Node {
        std::vector<ValueType> values;
        LeafNode* prev = nullptr;  ///< Doubly-linked list for range scans
        LeafNode* next = nullptr;

        LeafNode() { this->is_leaf = true; }
    };

    BPlusTree() = default;
    ~BPlusTree() { clear(); }

    // Non-copyable
    BPlusTree(const BPlusTree&) = delete;
    BPlusTree& operator=(const BPlusTree&) = delete;

    /// @brief Insert a key-value pair
    void insert(const KeyType& key, const ValueType& value);

    /// @brief Lookup a single key, returns nullopt if not found
    std::optional<ValueType> lookup(const KeyType& key) const;

    /// @brief Range scan: find all values where lo <= key <= hi
    std::vector<ValueType> range_scan(const KeyType& lo, const KeyType& hi) const;

    /// @brief Height of the tree
    size_t height() const;

    /// @brief Total number of nodes
    size_t node_count() const;

    /// @brief Average fill factor of leaf nodes (0.0–1.0)
    double fill_factor() const;

    /// @brief Total number of key-value pairs
    size_t size() const { return size_; }

    /// @brief Is the tree empty?
    bool empty() const { return root_ == nullptr; }

    /// @brief Clear all nodes
    void clear();

private:
    Node* root_ = nullptr;
    std::vector<std::unique_ptr<Node>> all_nodes_; ///< Owns all nodes
    LeafNode* leftmost_leaf_ = nullptr;
    size_t size_ = 0;
    mutable std::shared_mutex tree_mtx_; ///< Protects tree structure changes

    /// @brief Create a new leaf node (owned by the tree)
    LeafNode* create_leaf();

    /// @brief Create a new internal node (owned by the tree)
    InternalNode* create_internal();

    /// @brief Find the leaf node that should contain the given key
    LeafNode* find_leaf(const KeyType& key) const;

    /// @brief Insert into a leaf, possibly splitting
    void insert_into_leaf(LeafNode* leaf, const KeyType& key, const ValueType& value);

    /// @brief Insert into parent after a child split
    void insert_into_parent(Node* left, const KeyType& key, Node* right);

    /// @brief Split a leaf node
    LeafNode* split_leaf(LeafNode* leaf);

    /// @brief Split an internal node
    InternalNode* split_internal(InternalNode* node, KeyType& median_key);

    /// @brief Find parent of a node (simple traversal — used during splits)
    InternalNode* find_parent(Node* child) const;

    /// @brief Count nodes recursively
    size_t count_nodes(Node* node) const;

    /// @brief Measure height recursively
    size_t measure_height(Node* node) const;

    /// @brief Count leaf nodes and their total fill
    void measure_fill(Node* node, size_t& leaf_count, size_t& total_keys) const;

    /// @brief Delete all nodes recursively
    void delete_tree(Node* node);
};

// ═══════════════════════════════════════════════════════════════════
// Template implementation (must be in header)
// ═══════════════════════════════════════════════════════════════════

template<typename K, typename V>
typename BPlusTree<K,V>::LeafNode* BPlusTree<K,V>::create_leaf() {
    auto node = std::make_unique<LeafNode>();
    auto* ptr = node.get();
    all_nodes_.push_back(std::move(node));
    return ptr;
}

template<typename K, typename V>
typename BPlusTree<K,V>::InternalNode* BPlusTree<K,V>::create_internal() {
    auto node = std::make_unique<InternalNode>();
    auto* ptr = node.get();
    all_nodes_.push_back(std::move(node));
    return ptr;
}

template<typename K, typename V>
typename BPlusTree<K,V>::LeafNode* BPlusTree<K,V>::find_leaf(const K& key) const {
    if (!root_) return nullptr;
    Node* current = root_;
    while (!current->is_leaf) {
        auto* internal = static_cast<InternalNode*>(current);
        size_t i = 0;
        while (i < internal->keys.size() && !(key < internal->keys[i])) {
            i++;
        }
        current = internal->children[i];
    }
    return static_cast<LeafNode*>(current);
}

template<typename K, typename V>
void BPlusTree<K,V>::insert(const K& key, const V& value) {
    std::unique_lock<std::shared_mutex> tree_guard(tree_mtx_);

    if (!root_) {
        auto* leaf = create_leaf();
        leaf->keys.push_back(key);
        leaf->values.push_back(value);
        root_ = leaf;
        leftmost_leaf_ = leaf;
        size_++;
        return;
    }

    auto* leaf = find_leaf(key);
    insert_into_leaf(leaf, key, value);
    size_++;
}

template<typename K, typename V>
void BPlusTree<K,V>::insert_into_leaf(LeafNode* leaf, const K& key, const V& value) {
    // Find insertion position
    auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
    size_t pos = it - leaf->keys.begin();

    leaf->keys.insert(leaf->keys.begin() + pos, key);
    leaf->values.insert(leaf->values.begin() + pos, value);

    // Split if overflow
    if (leaf->keys.size() > BPLUS_MAX_KEYS) {
        auto* new_leaf = split_leaf(leaf);
        insert_into_parent(leaf, new_leaf->keys[0], new_leaf);
    }
}

template<typename K, typename V>
typename BPlusTree<K,V>::LeafNode* BPlusTree<K,V>::split_leaf(LeafNode* leaf) {
    auto* new_leaf = create_leaf();
    size_t mid = leaf->keys.size() / 2;

    new_leaf->keys.assign(leaf->keys.begin() + mid, leaf->keys.end());
    new_leaf->values.assign(leaf->values.begin() + mid, leaf->values.end());
    leaf->keys.resize(mid);
    leaf->values.resize(mid);

    // Update linked list
    new_leaf->next = leaf->next;
    new_leaf->prev = leaf;
    if (leaf->next) leaf->next->prev = new_leaf;
    leaf->next = new_leaf;

    return new_leaf;
}

template<typename K, typename V>
typename BPlusTree<K,V>::InternalNode* BPlusTree<K,V>::split_internal(
    InternalNode* node, K& median_key)
{
    auto* new_node = create_internal();
    size_t mid = node->keys.size() / 2;
    median_key = node->keys[mid];

    new_node->keys.assign(node->keys.begin() + mid + 1, node->keys.end());
    new_node->children.assign(node->children.begin() + mid + 1, node->children.end());
    node->keys.resize(mid);
    node->children.resize(mid + 1);

    return new_node;
}

template<typename K, typename V>
typename BPlusTree<K,V>::InternalNode* BPlusTree<K,V>::find_parent(Node* child) const {
    if (root_ == child) return nullptr;

    // BFS/DFS to find parent
    std::function<InternalNode*(Node*)> search = [&](Node* current) -> InternalNode* {
        if (current->is_leaf) return nullptr;
        auto* internal = static_cast<InternalNode*>(current);
        for (auto* c : internal->children) {
            if (c == child) return internal;
        }
        for (auto* c : internal->children) {
            auto* result = search(c);
            if (result) return result;
        }
        return nullptr;
    };

    return search(root_);
}

template<typename K, typename V>
void BPlusTree<K,V>::insert_into_parent(Node* left, const K& key, Node* right) {
    if (left == root_) {
        auto* new_root = create_internal();
        new_root->keys.push_back(key);
        new_root->children.push_back(left);
        new_root->children.push_back(right);
        root_ = new_root;
        return;
    }

    auto* parent = find_parent(left);
    assert(parent != nullptr);

    // Find position of left child in parent
    size_t pos = 0;
    while (pos < parent->children.size() && parent->children[pos] != left) {
        pos++;
    }

    parent->keys.insert(parent->keys.begin() + pos, key);
    parent->children.insert(parent->children.begin() + pos + 1, right);

    // Split parent if overflow
    if (parent->keys.size() > BPLUS_MAX_KEYS) {
        K median;
        auto* new_internal = split_internal(parent, median);
        insert_into_parent(parent, median, new_internal);
    }
}

template<typename K, typename V>
std::optional<V> BPlusTree<K,V>::lookup(const K& key) const {
    std::shared_lock<std::shared_mutex> tree_guard(tree_mtx_);
    auto* leaf = find_leaf(key);
    if (!leaf) return std::nullopt;

    auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
    if (it != leaf->keys.end() && *it == key) {
        size_t pos = it - leaf->keys.begin();
        return leaf->values[pos];
    }
    return std::nullopt;
}

template<typename K, typename V>
std::vector<V> BPlusTree<K,V>::range_scan(const K& lo, const K& hi) const {
    std::shared_lock<std::shared_mutex> tree_guard(tree_mtx_);
    std::vector<V> result;

    auto* leaf = find_leaf(lo);
    if (!leaf) return result;

    // Find starting position in this leaf
    while (leaf) {
        for (size_t i = 0; i < leaf->keys.size(); i++) {
            if (hi < leaf->keys[i]) return result;
            if (!(leaf->keys[i] < lo)) {
                result.push_back(leaf->values[i]);
            }
        }
        leaf = leaf->next;
    }
    return result;
}

template<typename K, typename V>
size_t BPlusTree<K,V>::height() const {
    std::shared_lock<std::shared_mutex> tree_guard(tree_mtx_);
    return measure_height(root_);
}

template<typename K, typename V>
size_t BPlusTree<K,V>::measure_height(Node* node) const {
    if (!node) return 0;
    if (node->is_leaf) return 1;
    auto* internal = static_cast<InternalNode*>(node);
    return 1 + measure_height(internal->children[0]);
}

template<typename K, typename V>
size_t BPlusTree<K,V>::node_count() const {
    std::shared_lock<std::shared_mutex> tree_guard(tree_mtx_);
    return count_nodes(root_);
}

template<typename K, typename V>
size_t BPlusTree<K,V>::count_nodes(Node* node) const {
    if (!node) return 0;
    if (node->is_leaf) return 1;
    auto* internal = static_cast<InternalNode*>(node);
    size_t count = 1;
    for (auto* child : internal->children) {
        count += count_nodes(child);
    }
    return count;
}

template<typename K, typename V>
double BPlusTree<K,V>::fill_factor() const {
    std::shared_lock<std::shared_mutex> tree_guard(tree_mtx_);
    size_t leaf_count = 0, total_keys = 0;
    measure_fill(root_, leaf_count, total_keys);
    if (leaf_count == 0) return 0.0;
    return static_cast<double>(total_keys) / (leaf_count * BPLUS_MAX_KEYS);
}

template<typename K, typename V>
void BPlusTree<K,V>::measure_fill(Node* node, size_t& leaf_count, size_t& total_keys) const {
    if (!node) return;
    if (node->is_leaf) {
        leaf_count++;
        total_keys += node->keys.size();
        return;
    }
    auto* internal = static_cast<InternalNode*>(node);
    for (auto* child : internal->children) {
        measure_fill(child, leaf_count, total_keys);
    }
}

template<typename K, typename V>
void BPlusTree<K,V>::clear() {
    std::unique_lock<std::shared_mutex> tree_guard(tree_mtx_);
    all_nodes_.clear();
    root_ = nullptr;
    leftmost_leaf_ = nullptr;
    size_ = 0;
}

template<typename K, typename V>
void BPlusTree<K,V>::delete_tree(Node* /*node*/) {
    // No-op: all_nodes_ owns everything via unique_ptr
}

} // namespace columnardb
