export module gloxor.memory.virtmem;
import arch;
import gloxor.types;
import std.compat;
import arch.paging;
import glox;

export namespace gx {
class alignas(arch::vmem::PAGE_SIZE) vspace
{
    // arch defined handle
    arch::vmem::VmemCtxT ptable;

public:
    using cache_mode = arch::vmem::page_caching;
    using privileges = arch::vmem::page_privileges;
    bool map(vaddr from, paddr to, privileges, cache_mode);
    bool map_huge(vaddr from, paddr to, privileges, cache_mode);
    bool unmap(vaddr whichVirtual);
    paddr translate(vaddr from);
    void make_current();
    vspace() = default;
    static vspace* create();
    void destroy();
    vspace(vspace const&) = delete;
    vspace& operator=(vspace const&) = delete;
};

class alignas(arch::vmem::PAGE_SIZE) vkspace
{
    arch::vmem::VmemCtxT ptable;

public:
    using cache_mode = arch::vmem::page_caching;
    using privileges = arch::vmem::page_privileges;

    vkspace() = default;
    static glox::option<vkspace> create();
    void destroy();
    vkspace(vspace const&) = delete;
    vkspace& operator=(vspace const&) = delete;

    bool map(vaddr from, paddr to, privileges, cache_mode);
    bool map_huge(vaddr from, paddr to, privileges, cache_mode);
    bool unmap(vaddr whichVirtual);
    paddr translate(vaddr from);
    void make_current();
    void* valloc(paddr to, usize size, privileges priv, cache_mode cache);
    void vdealloc(vaddr from);
    void* alloc(usize size, usize alignment);
    void dealloc(void* ptr, usize size);
};

extern vkspace k_addr_space;
} // namespace gx
