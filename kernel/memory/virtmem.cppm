export module gloxor.memory.virtmem;
import arch;
import gloxor.types;
import std.compat;
import arch.paging;

export namespace gx {
class alignas(arch::vmem::PAGE_SIZE) VSpace
{
    // arch defined handle
    arch::vmem::vmemCtxT ptable;

public:
    using CacheMode = arch::vmem::PageCaching;
    using Privileges = arch::vmem::PagePrivileges;
    bool early_map(vaddr from, paddr to, Privileges, CacheMode);
    bool early_map_huge(vaddr from, paddr to, Privileges, CacheMode);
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

extern VSpace kAddrSpace;
[[nodiscard]] void* vmap_iomem(paddr base, size_t len, arch::vmem::PageCaching);
void vunmap_iomem(void* ptr);
} // namespace gx
