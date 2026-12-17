module gloxor.memory.alloc;
import gloxor.memory;
import glox;
import gloxor.system.logging;
import gloxor.mutex;
import gloxor.types;
import gloxor.memory.pmm;
import gloxor.system.danger;
import gloxor.system.percpu;
import arch.percpu;
import arch.paging;
import std;
import std.compat;

#include "glox/assert.hpp"

extern "C++"
{
void* operator new(size_t size)
{
    return gx::memalloc(size);
}

void* operator new[](size_t size)
{
    return gx::memalloc(size);
}

void operator delete(void* p, size_t size)
{
    gx::memdealloc(p, size);
}

void operator delete(void* p)
{
    gx::memdealloc(p);
}

void operator delete[](void* p, size_t size)
{
    gx::memdealloc(p, size);
}

void operator delete[](void* p)
{
    gx::memdealloc(p);
}
namespace glox::custom {

    glox::alloc_handle<void> alloc(
        std::size_t count,
        std::size_t objsize,
        [[maybe_unused]] std::size_t alignment
    )
    {
        return { gx::memalloc(count * objsize), count };
    }
    void dealloc(
        void* p,
        [[maybe_unused]] std::size_t count,
        std::size_t objsize,
        [[maybe_unused]] std::size_t alignment
    )
    {
        return gx::memdealloc(static_cast<void*>(p), objsize * count);
    }
    glox::alloc_handle<void> alloc_zeroed(
        std::size_t count,
        std::size_t objsize,
        [[maybe_unused]] std::size_t alignment
    )
    {
        auto ptr = (void*)gx::memalloc(objsize * count);
        if (ptr == nullptr) {
            return { nullptr, 0 };
        }
        return { glox::memset(ptr, 0, objsize * count), count };
    }

    glox::alloc_handle<void> grow(
        void* old_ptr,
        std::size_t old_count,
        std::size_t new_count,
        std::size_t objsize,
        std::size_t alignment
    )
    {
        GLOX_ASSERT(
            old_count <= new_count,
            "New size must be greater than or equal to old size"
        );

        auto new_ptr = (void*)gx::memalloc(objsize * new_count);
        if (new_ptr == nullptr) {
            return { nullptr, 0 };
        }

        glox::memcpy(new_ptr, old_ptr, objsize * old_count);
        glox::custom::dealloc(old_ptr, old_count, objsize, alignment);

        return { new_ptr, new_count };
    }

    glox::alloc_handle<void> grow_zeroed(
        void* old_ptr,
        std::size_t old_count,
        std::size_t new_count,
        std::size_t objsize,
        std::size_t alignment
    )
    {
        GLOX_ASSERT(
            old_count <= new_count,
            "New size must be greater than or equal to old size"
        );

        auto new_ptr = (void*)gx::memalloc(objsize * new_count);
        if (new_ptr == nullptr) {
            return { nullptr, 0 };
        }

        glox::memcpy(new_ptr, old_ptr, objsize * old_count);
        glox::memset(
            (u8*)new_ptr + objsize * old_count,
            0,
            objsize * (new_count - old_count)
        );
        glox::custom::dealloc(old_ptr, old_count, objsize, alignment);

        return { new_ptr, new_count };
    }

    glox::alloc_handle<void> shrink(
        void* old_ptr,
        std::size_t old_count,
        std::size_t new_count,
        std::size_t objsize,
        std::size_t alignment
    )
    {
        GLOX_ASSERT(
            old_count >= new_count,
            "New size must be smaller than or equal to old size"
        );

        auto new_ptr = gx::memalloc(objsize * new_count);
        if (new_ptr == nullptr) {
            return { nullptr, 0 };
        }

        glox::memcpy(new_ptr, old_ptr, new_count);
        glox::custom::dealloc(old_ptr, old_count, objsize, alignment);

        return { new_ptr, new_count };
    }
    glox::alloc_handle<void> grow_inplace(
        [[maybe_unused]] void* old_ptr,
        [[maybe_unused]] std::size_t old_size,
        [[maybe_unused]] std::size_t new_size,
        [[maybe_unused]] std::size_t objsize,
        [[maybe_unused]] std::size_t alignment
    )
    {
        // in std there isn't really a way to implement this
        return { nullptr, 0 };
    }

    glox::alloc_handle<void> shrink_inplace(
        [[maybe_unused]] void* old_ptr,
        [[maybe_unused]] std::size_t old_count,
        [[maybe_unused]] std::size_t new_count,
        [[maybe_unused]] std::size_t objsize,
        [[maybe_unused]] std::size_t alignment
    )
    {
        // in std there isn't really a way to implement this
        return { nullptr, 0 };
    }
} // namespace glox::custom
}

namespace gx {

struct palloc
{
    glox::alloc_handle<void> alloc(size_t s)
    {
        return buddy_allocator::alloc(s);
    }

    void dealloc(void* p, size_t s)
    {
        return buddy_allocator::dealloc(p, s);
    }

    glox::alloc_handle<void> grow(void* p, size_t oldsize, size_t newsize)
    {
        return { nullptr, 0 };
    }
    glox::alloc_handle<void> shrink(void* p, size_t oldsize, size_t newsize)
    {
        return { nullptr, 0 };
    }
};

static constexpr std::size_t MAX_SMALL_SIZE = 2048;
static constexpr std::size_t MAX_MEDIUM_SIZE = 65536;
static constexpr std::size_t GRANULARITY = 8;
static constexpr std::size_t NUM_BUCKETS = glox::heap_detail::
    total_bucket_count<MAX_SMALL_SIZE, GRANULARITY, MAX_MEDIUM_SIZE>();

struct thread_routines
{
    size_t thread_id()
    {
        return 0;
    }

    auto& get_tcache()
    {
        return *tcache.ptr();
    }
    DEFINE_PERCPU constinit static inline arch::PerCpu<
        glox::kthread_cache<NUM_BUCKETS>
    >
        tcache { };
};

struct policy
{
    // NOLINTNEXTLINE
    static constexpr bool enabled = true;
    // NOLINTNEXTLINE
    static constexpr bool deep = false;
    static void fail()
    {
        GLOX_ASSERT("Failure in kheap allocator");
    }
};

using global_heap_alloc = glox::kheap_allocator<
    palloc,
    pfndb_accessor,
    thread_routines,
    glox::spinlock,
    k_buddy_allocator.PAGE_SHIFT,
    MAX_SMALL_SIZE,
    GRANULARITY,
    MAX_MEDIUM_SIZE,
    policy
>;

static global_heap_alloc global_heap;

static constexpr bool TRACK_MEMALLOC = true;

void* memalloc(usize size, usize alignment)
{
    gx::irq_scope_lock _;
    if constexpr (TRACK_MEMALLOC) {
        gx::println(
            "[memalloc] Allocating size % with alignment %", size, alignment
        );
    }
    return global_heap.alloc(size, alignment).ptr;
}

void memdealloc(void* ptr, usize size)
{
    gx::irq_scope_lock _;
    if constexpr (TRACK_MEMALLOC) {
        gx::println("[memalloc] Deallocating %x with size %", ptr, size);
    }
    return global_heap.dealloc(ptr, size);
}

void memdealloc(void* ptr)
{
    gx::irq_scope_lock _;
    if constexpr (TRACK_MEMALLOC) {
        gx::println("Deallocating %x ", ptr);
    }
    return global_heap.dealloc(ptr);
}

glox::initgraph::task init_kheap_alloc {
    &gx::pre_sched_init,
    "boot_alloc.init",
    glox::initgraph::entail { kheap_stage() },
    []() {
        k_polly_alloc.set_alloc(memalloc);
        k_polly_alloc.set_dealloc(+[](void* p, size_t s) { memdealloc(p, s); });
        k_polly_page_alloc.set_alloc(+[](size_t pc) {
            return buddy_alloc(arch::vmem::PAGE_SIZE * pc);
        });
        k_polly_page_alloc.set_dealloc(+[](void* p, size_t pc) {
            buddy_free(p, arch::vmem::PAGE_SIZE * pc);
        });
    },
};
} // namespace gx
