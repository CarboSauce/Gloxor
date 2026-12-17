module gloxor.memory.pmm;
import glox;
import gloxor.memory;
import gloxor.types;
import gloxor.system;
import arch;
import std.compat;
import std;

#include "glox/assert.hpp"
#include "gloxor/test.hpp"

using namespace gx;

struct boot_chunk
{
    glox::list_node list_node { };
    size_t size = 0;

    friend auto operator<=>(boot_chunk const& l, boot_chunk const& r) noexcept
    {
        return &l <=> &r;
    }
};

using bootList = glox::intrusive_list<boot_chunk>;

static bootList boot_ctx;
static u64 memory_size = 0;
constexpr auto SIZE_MAX = std::numeric_limits<std::size_t>::max();
constexpr auto UINTPTR_MAX = std::numeric_limits<std::uintptr_t>::max();
static constexpr bool TRACK_ALLOCATIONS = false;

namespace {

inline uintptr_t chunk_addr(boot_chunk const* chunk) noexcept
{
    return reinterpret_cast<uintptr_t>(chunk);
}

constexpr bool is_power_of_two(usize value) noexcept
{
    return value != 0 and (value & (value - 1)) == 0;
}

constexpr uintptr_t align_up(uintptr_t value, usize alignment) noexcept
{
    return (value + alignment - 1) & ~(alignment - 1);
}

// Coalesce `chunk` with its immediate neighbors if physically adjacent.
void try_coalesce(bootList& list, bootList::iterator it) noexcept
{
    boot_chunk* cur = &(*it);

    // Merge with next chunk.
    auto next_it = it.next();
    if (next_it != list.end()) {
        boot_chunk* nxt = &(*next_it);

        if (chunk_addr(cur) + cur->size == chunk_addr(nxt)) {
            cur->size += nxt->size;
            list.erase(next_it);
        }
    }

    // Merge with previous chunk.
    if (it != list.begin()) {
        auto prev_it = it.prev();
        boot_chunk* prv = &(*prev_it);

        if (chunk_addr(prv) + prv->size == chunk_addr(cur)) {
            prv->size += cur->size;
            list.erase(it);
        }
    }
}

// Insert a free chunk into the sorted list.
void insert_chunk(bootList& list, uintptr_t base, usize size) noexcept
{
    if (size < sizeof(boot_chunk)) {
        return;
    }

    auto* chunk = std::construct_at(reinterpret_cast<boot_chunk*>(base));

    chunk->size = size;

    if (list.is_empty()) {
        list.push_back(chunk);
        return;
    }

    auto it = list.begin();

    while (it != list.end() and chunk_addr(&(*it)) < base) {
        ++it;
    }

    auto inserted = list.insert(it, chunk);
    try_coalesce(list, inserted);
}

// Allocate arbitrary bytes with arbitrary alignment.
void* alloc_from_chunk(bootList& list, usize size, usize alignment) noexcept
{
    if (size == 0) {
        return nullptr;
    }

    GLOX_ASSERT(
        is_power_of_two(alignment),
        "Boot allocation alignment must be a power of two"
    );

    // Ensure the allocation can hold free-list metadata when returned.
    // This is necessary because allocations can later be freed.
    usize const alloc_size = size;

    for (auto it = list.begin(); it != list.end(); ++it) {
        boot_chunk* cur = &(*it);

        uintptr_t const base = chunk_addr(cur);
        uintptr_t const end = base + cur->size;

        if (end < base) {
            continue;
        }

        // Leave enough room for metadata before the allocation
        // if alignment introduces a prefix.
        uintptr_t allocated = align_up(base, alignment);

        if (allocated < base) {
            continue;
        }

        usize prefix = allocated - base;

        // A prefix smaller than BootChunk cannot become a free chunk.
        // Move the allocation forward until the prefix is usable.
        if (prefix != 0 and prefix < sizeof(boot_chunk)) {
            allocated = align_up(base + sizeof(boot_chunk), alignment);

            if (allocated < base) {
                continue;
            }

            prefix = allocated - base;
        }

        if (allocated > end or alloc_size > end - allocated) {
            continue;
        }

        uintptr_t const allocation_end = allocated + alloc_size;
        usize const suffix = end - allocation_end;

        // A suffix must either be large enough to hold metadata,
        // or be absorbed into the allocation.
        usize actual_size = alloc_size;

        if (suffix != 0 and suffix < sizeof(boot_chunk)) {
            actual_size += suffix;
        }

        // Remove the original chunk before rebuilding its free parts.
        list.erase(it);

        // Preserve prefix.
        if (prefix != 0) {
            insert_chunk(list, base, prefix);
        }

        // Preserve suffix.
        if (end > allocation_end and suffix >= sizeof(boot_chunk)) {
            insert_chunk(list, allocation_end, suffix);
        }

        return reinterpret_cast<void*>(
            arch::to_virt(static_cast<vaddr>(allocated))
        );
    }

    return nullptr;
}

} // namespace

namespace gx {
void boot_reclaim(glox::function_ref<void(void*, usize)> cb)
{
    while (not boot_ctx.is_empty()) {
        auto& ctx = boot_ctx.front();
        auto start = &ctx;
        auto size = ctx.size;
        boot_ctx.erase(boot_ctx.begin());
        if constexpr (TRACK_ALLOCATIONS) {
            println("[boot_alloc] Reclaiming (%x,%x)", start, size);
        }
        cb(start, size);
    }
}

// Add a free memory region.
void boot_add_chunk(void* base, size_t length)
{
    if (length == 0) {
        return;
    }

    GLOX_ASSERT(length >= sizeof(boot_chunk), "Boot chunk too small");

    auto const real_base
        = static_cast<uintptr_t>(arch::to_virt(reinterpret_cast<vaddr>(base)));

    GLOX_ASSERT(
        real_base <= std::numeric_limits<uintptr_t>::max() - length,
        "Boot chunk address overflow"
    );

    insert_chunk(boot_ctx, real_base, length);

    memory_size += length;
}

// Allocate arbitrary bytes with specified alignment.
void* boot_alloc(usize size, usize alignment)
{
    if constexpr (TRACK_ALLOCATIONS) {
        gx::println(
            "[boot_alloc] Allocating % with alignment %", size, alignment
        );
    }
    return alloc_from_chunk(boot_ctx, size, alignment);
}

// Allocate and zero arbitrary bytes.
void* boot_alloc_z(usize size, usize alignment)
{
    auto* addr = boot_alloc(size, alignment);

    if (addr != nullptr) {
        glox::memset(addr, 0, size);
    }

    return addr;
}

// Page allocation wrappers.
void* page_alloc(usize pageCount)
{
    if (pageCount == 0 or pageCount > SIZE_MAX / gx::PMM_CHUNK_SIZE) {
        return nullptr;
    }

    return boot_alloc(gx::PMM_CHUNK_SIZE * pageCount, gx::PMM_CHUNK_SIZE);
}

void* page_alloc_z(usize pageCount)
{
    if (pageCount == 0 or pageCount > SIZE_MAX / gx::PMM_CHUNK_SIZE) {
        return nullptr;
    }

    return boot_alloc_z(gx::PMM_CHUNK_SIZE * pageCount, gx::PMM_CHUNK_SIZE);
}

// Return memory to the free list.
void boot_dealloc(void* ptr, usize size)
{
    if (ptr == nullptr or size == 0) {
        return;
    }
    if constexpr (TRACK_ALLOCATIONS) {
        gx::println("[boot_alloc] Deallocating %x with size %", ptr, size);
    }

    uintptr_t const base = reinterpret_cast<uintptr_t>(ptr);

    GLOX_ASSERT(
        size >= sizeof(boot_chunk), "Deallocated chunk too small for metadata"
    );

    GLOX_ASSERT(
        base <= UINTPTR_MAX - size, "Deallocated chunk address overflow"
    );

    insert_chunk(boot_ctx, base, size);
}

// Page deallocation wrapper.
void page_dealloc(void* ptr, usize pageCount)
{
    if (ptr == nullptr or pageCount == 0) {
        return;
    }

    GLOX_ASSERT(
        pageCount <= SIZE_MAX / gx::PMM_CHUNK_SIZE,
        "Page deallocation size overflow"
    );

    boot_dealloc(ptr, gx::PMM_CHUNK_SIZE * pageCount);
}

glox::initgraph::stage* boot_alloc_stage()
{
    static glox::initgraph::stage st {
        &gx::pre_cpu_init,
        "boot_alloc.init",
    };

    return &st;
}
glox::initgraph::task init_boot_alloc {
    &gx::pre_cpu_init,
    "boot_alloc.init",
    glox::initgraph::entail { boot_alloc_stage() },
    []() {
        k_polly_alloc.set_alloc(boot_alloc);
        k_polly_alloc.set_dealloc(boot_dealloc);
        k_polly_page_alloc.set_alloc(page_alloc);
        k_polly_page_alloc.set_dealloc(page_dealloc);
    },
};

} // namespace gx
