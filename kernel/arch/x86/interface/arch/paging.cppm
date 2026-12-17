export module arch.paging;
import arch_asm.paging;
import glox;
import arch.addrspace;
import gloxor.types;
import gloxor.memory.pmm;

export namespace arch::vmem {
using paging_t = u64;
using vpage_flags = u64;
constexpr auto vmem_mask(auto a, auto b)
{
    return (u64)a | (u64)b;
}
enum class page_privileges : u64
{
    READ_ONLY = x86::vmem::NOEXEC, // read
    WRITE_ONLY = x86::vmem::NOEXEC | x86::vmem::WRITABLE, // write, on x86
                                                          // implies readable
    EXEC_ONLY = 0, // exec, on x86 exec implies readable
    READ_WRITE = WRITE_ONLY, // read+write
    READ_EXEC = EXEC_ONLY, // read+exec
    ALL = x86::vmem::WRITABLE, // read+write+exec
};
enum class page_caching
{
    WRITE_BACK = 0,
    WRITE_THROUGH = 1,
    CACHE_DISABLE = 2,
    WRITE_COMBINE = 3
};
constexpr u64 PAGE_SIZE = 0x1000;
constexpr vpage_flags DEF_FLAGS = x86::vmem::WRITABLE | x86::vmem::PRESENT;
/**
 * @brief class for managing virtual memory context
 *
 */
using VmemCtxT = u64[512];
void* vmm_early_alloc()
{
    return gx::page_alloc();
}
/**
 * @brief Map virtual address to physical address
 *
 * @param from Virtual address to map from
 * @param to Physical address to map to
 * @return true Success
 * @return false Mapping failed
 */
bool map_huge_page(
    VmemCtxT,
    vaddr from,
    vaddr to,
    vpage_flags flags = arch::vmem::DEF_FLAGS
);
bool map(
    VmemCtxT,
    vaddr from,
    vaddr to,
    vpage_flags flags = arch::vmem::DEF_FLAGS
);
/**
 * @brief Unmap virtual address from current context
 *
 * @param whichVirtual which virtual address to unamp
 * @return true Success
 * @return false Unmapping failed, if even possible
 */
bool unmap(VmemCtxT, vaddr whichVirtual);
/**
 * @brief Translate virtual address to physical address
 *
 * @param from Virtual address to translate
 * @return void* Physical Address from translation
 */
vaddr translate(VmemCtxT, vaddr from);
/**
 * @brief Initialize Virtual memory context
 * @note Possibly allocating, hence we need to return error
 * @note I'd like it to be a constructor, but we dont have exception handling to
 * propagate error
 * @return true Success
 * @return false Allocation failure
 */
inline void set_context(VmemCtxT context)
{
    asm volatile("mov %0, %%cr3" ::"r"(
        mask_entry(get_real_address((u64)context), x86::vmem::WRITE_THROUGH)
    ));
}
void destroy_context(VmemCtxT context);

inline VmemCtxT* get_context()
{
    VmemCtxT* ctx;
    asm volatile("mov %%cr3,%0" : "=r"(ctx));
    return ctx;
}
inline void flush_single(void const* addr)
{
    asm volatile("invlpg (%0)" ::"r"(addr) : "memory");
}
inline void flush_all()
{
    asm volatile("movq %%cr3, %%rax;mov %%rax,%%cr3" ::: "rax", "memory");
}

enum class page_size : usize
{
    SIZE_4K = 0x1000,
    SIZE_2M = 0x200000,
    SIZE_1G = 0x40000000,
};

struct unmap_result
{
    paddr phys;
    usize size;
};

class page_cursor
{
public:
    page_cursor(VmemCtxT ctx, vaddr start, usize len);

    vaddr virt() const
    {
        return cur_;
    }
    usize remaining() const
    {
        return cur_ < end_ ? end_ - cur_ : 0;
    }
    bool done() const
    {
        return cur_ >= end_;
    }

    // Advances to the next mapped leaf entry within [start, end),
    // skipping unmapped holes at the highest possible level
    bool seek_next_mapped();

    // Unmaps the leaf entry at cur_, invalidates TLB, and advances cur_
    unmap_result unmap_current();

    // Unmaps everything in [start, start + len).
    usize unmap_range(
        glox::function_ref<void(vaddr, paddr, usize)> on_unmap = { }
    );

    // Maps a single page of `page_size` (4K, 2M, or 1G) at cur_ -> phys,
    // allocating intermediate tables as needed, and advances cur_
    bool map_current(
        paddr phys,
        vpage_flags flags = DEF_FLAGS,
        page_size page_size = page_size::SIZE_4K
    );

    // Maps a contiguous physical range [phys_start, phys_start + len) to
    // [start, start + len). Automatically promotes to 1GiB / 2MiB huge pages
    // when virtual, physical, and remaining sizes are aligned (unless
    // `allow_huge` is false)
    bool map_range(
        paddr phys_start,
        vpage_flags flags = DEF_FLAGS,
        bool allow_huge = true
    );

private:
    // Walks down from PML4 to `target_lvl` (1 for 4K, 2 for 2M, 3 for 1G),
    // allocating missing intermediate tables. Returns false on OOM or huge-page
    // collision
    bool ensure_path(usize target_lvl, vpage_flags intermediate_flags);

    // Advance `cur_` by `step` and invalidate cached table pointers for any
    // crossed boundaries
    void advance(usize step);

    vaddr cur_;
    vaddr end_;
    usize leaf_lvl_ = 0;

    x86::vmem::page_table<4>* pml4_ = nullptr;
    x86::vmem::page_table<3>* pdpt_ = nullptr;
    x86::vmem::page_table<2>* pd_ = nullptr;
    x86::vmem::page_table<1>* pt_ = nullptr;
};

} // namespace arch::vmem
