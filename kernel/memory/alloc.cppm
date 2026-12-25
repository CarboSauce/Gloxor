export module gloxor.memory.alloc;
import gloxor.memory.pmm;
import glox;
import std.compat;
import gloxor.system.logging;
import gloxor.initgraph;

export namespace gx {
struct poly_allocator
{
    constexpr poly_allocator()
        : alloc_()
        , dealloc_()
    {
    }
    // NOLINTNEXTLINE
    glox::function_ref<void*(size_t, size_t)> alloc_;
    // NOLINTNEXTLINE
    glox::function_ref<void(void*, size_t)> dealloc_;

    void* alloc(size_t s, size_t a)
    {
        return alloc_(s, a);
    }
    void dealloc(void* p, size_t s)
    {
        return dealloc_(p, s);
    }

    void set_alloc(glox::function_ref<void*(size_t, size_t)> allocator)
    {
        alloc_ = std::move(allocator);
    }
    void set_dealloc(glox::function_ref<void(void*, size_t)> deallocator)
    {
        dealloc_ = std::move(deallocator);
    }
};

struct poly_page_allocator
{
    constexpr poly_page_allocator()
        : alloc_()
        , dealloc_()
    {
    }
    // NOLINTNEXTLINE
    glox::function_ref<void*(size_t)> alloc_;
    // NOLINTNEXTLINE
    glox::function_ref<void(void*, size_t)> dealloc_;

    void* alloc(size_t s)
    {
        return alloc_(s);
    }
    void dealloc(void* p, size_t s)
    {
        return dealloc_(p, s);
    }

    void set_alloc(glox::function_ref<void*(size_t)> allocator)
    {
        alloc_ = std::move(allocator);
    }
    void set_dealloc(glox::function_ref<void(void*, size_t)> deallocator)
    {
        dealloc_ = std::move(deallocator);
    }
};

constinit poly_allocator k_polly_alloc = { };
constinit poly_page_allocator k_polly_page_alloc = { };

glox::initgraph::stage* kheap_stage()
{
    static glox::initgraph::stage st {
        &gx::pre_sched_init,
        "kheap.init",
    };
    return &st;
}

void* memalloc(size_t size, size_t alignment = alignof(std::max_align_t));
void memdealloc(void* ptr, size_t size);
void memdealloc(void* ptr);

struct early_pmm_allocator
{
    [[nodiscard]] static void* alloc(size_t s)
    {
        if (s == 0) {
            return nullptr;
        }
        return gx::page_alloc(s / PMM_CHUNK_SIZE + 1);
    }
    static void dealloc(void* p, size_t s)
    {
        gx::page_dealloc(p, s / PMM_CHUNK_SIZE + 1);
    }
};

template <typename T>
T* alloc(size_t ele_count = 1)
{
    T* ptr = (T*)(memalloc(sizeof(T) * ele_count));
    if (ptr == nullptr)
        return nullptr;
    for (size_t i = 0; i < ele_count; ++i) {
        ::new (ptr + i) T();
    }
    return ptr;
}
template <typename T>
void dealloc(T* ptr, size_t ele_count)
{
    if (ptr == nullptr)
        return;
    for (size_t i = 0; i < ele_count; ++i) {
        ptr[i].~T();
    }
    memdealloc(ptr, sizeof(T) * ele_count);
}

} // namespace gx
