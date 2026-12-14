module gloxor.memory.virtmem;
import arch;
import glox;
import gloxor.memory;
import gloxor.types;
import std.compat;

using namespace arch::vmem;
using namespace gx;
using namespace arch;

namespace gx {
VKSpace kAddrSpace { };
inline auto to_mask(PagePrivileges p, PageCaching c)
{
    return (u64)p | (u64)c;
}
bool gx::VKSpace::map(vaddr from, paddr to, Privileges pv, CacheMode cm)
{
    return arch::vmem::map(kAddrSpace.ptable, from, to, vmem_mask(pv, cm));
}
bool gx::VKSpace::map_huge(vaddr from, paddr to, Privileges pv, CacheMode cm)
{
    return arch::vmem::map_huge_page(
        kAddrSpace.ptable, from, to, vmem_mask(pv, cm)
    );
}
bool gx::VKSpace::unmap(vaddr which)
{
    return arch::vmem::unmap(kAddrSpace.ptable, which);
}
void gx::VKSpace::make_current()
{
    arch::vmem::set_context(ptable);
}
paddr gx::VKSpace::translate(vaddr from)
{
    return arch::vmem::translate(ptable, from);
}
} // namespace gx
