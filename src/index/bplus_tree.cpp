/// @file bplus_tree.cpp
/// @brief Explicit template instantiations for B+ tree (common key types).

#include "index/bplus_tree.hpp"

namespace columnardb {

// Explicit instantiations for common key types
template class BPlusTree<int32_t, uint64_t>;
template class BPlusTree<int64_t, uint64_t>;
template class BPlusTree<double, uint64_t>;
template class BPlusTree<std::string, uint64_t>;

} // namespace columnardb
