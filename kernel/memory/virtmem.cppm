export module gloxor.memory.virtmem;
import arch;
import gloxor.types;
import std.compat;
import arch.paging;
import glox;

export namespace gx {
class alignas(arch::vmem::PAGE_SIZE) VSpace
{
    // arch defined handle
    arch::vmem::VmemCtxT ptable;

public:
    using CacheMode = arch::vmem::PageCaching;
    using Privileges = arch::vmem::PagePrivileges;
    bool map(vaddr from, paddr to, Privileges, CacheMode);
    bool map_huge(vaddr from, paddr to, Privileges, CacheMode);
    bool unmap(vaddr whichVirtual);
    paddr translate(vaddr from);
    void make_current();
    VSpace() = default;
    static VSpace* create();
    void destroy();
    VSpace(VSpace const&) = delete;
    VSpace& operator=(VSpace const&) = delete;
};

class alignas(arch::vmem::PAGE_SIZE) VKSpace
{
    arch::vmem::VmemCtxT ptable;

public:
    using CacheMode = arch::vmem::PageCaching;
    using Privileges = arch::vmem::PagePrivileges;

    VKSpace() = default;
    static glox::option<VKSpace> create();
    void destroy();
    VKSpace(VSpace const&) = delete;
    VKSpace& operator=(VSpace const&) = delete;

    bool map(vaddr from, paddr to, Privileges, CacheMode);
    bool map_huge(vaddr from, paddr to, Privileges, CacheMode);
    bool unmap(vaddr whichVirtual);
    paddr translate(vaddr from);
    void make_current();
    void* valloc(paddr to, usize size, Privileges priv, CacheMode cache);
    void vdealloc(vaddr from);
    void* alloc(usize size, usize alignment);
    void dealloc(void* ptr, usize size);
};

extern VKSpace kAddrSpace;
} // namespace gx
