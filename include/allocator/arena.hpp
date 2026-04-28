#pragma once
/// @file arena.hpp
/// @brief Arena (bump-pointer) allocator for query-scoped scratch memory.
///        Supports O(1) reset — all allocations are freed at once.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace columnardb {

/// @brief Default arena chunk size: 1 MB
constexpr size_t ARENA_CHUNK_SIZE = 1024 * 1024;

/// @brief Bump-pointer arena allocator for query-lifetime scratch memory
///
/// Allocates linearly from pre-allocated chunks. When a chunk is exhausted,
/// a new one is allocated. `reset()` returns the arena to its initial state
/// in O(1) without freeing OS memory, allowing chunk reuse.
class ArenaAllocator {
public:
    /// @brief Construct arena with given chunk size
    explicit ArenaAllocator(size_t chunk_size = ARENA_CHUNK_SIZE);

    ~ArenaAllocator();

    // Non-copyable
    ArenaAllocator(const ArenaAllocator&) = delete;
    ArenaAllocator& operator=(const ArenaAllocator&) = delete;

    // Movable
    ArenaAllocator(ArenaAllocator&& other) noexcept;
    ArenaAllocator& operator=(ArenaAllocator&& other) noexcept;

    /// @brief Allocate `size` bytes with given alignment (default 8)
    void* alloc(size_t size, size_t alignment = 8);

    /// @brief Typed allocation helper
    template<typename T, typename... Args>
    T* alloc_object(Args&&... args) {
        void* mem = alloc(sizeof(T), alignof(T));
        return new (mem) T(std::forward<Args>(args)...);
    }

    /// @brief Reset arena in O(1) — all prior allocations become invalid
    void reset();

    /// @brief Total bytes allocated from OS
    size_t total_allocated() const;

    /// @brief Bytes currently in use (since last reset)
    size_t bytes_used() const;

private:
    struct Chunk {
        uint8_t* data;
        size_t size;
    };

    /// @brief Allocate a new chunk from the OS
    void allocate_chunk(size_t min_size);

    /// @brief Align a pointer up to the given alignment
    static uint8_t* align_up(uint8_t* ptr, size_t alignment);

    std::vector<Chunk> chunks_;
    size_t chunk_size_;
    size_t current_chunk_ = 0;
    uint8_t* cursor_ = nullptr;
    uint8_t* end_ = nullptr;
};

} // namespace columnardb
