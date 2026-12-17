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
vkspace k_addr_space { };
inline auto to_mask(page_privileges p, page_caching c)
{
    return (u64)p | (u64)c;
}
bool gx::vkspace::map(vaddr from, paddr to, privileges pv, cache_mode cm)
{
    return arch::vmem::map(k_addr_space.ptable, from, to, vmem_mask(pv, cm));
}
bool gx::vkspace::map_huge(vaddr from, paddr to, privileges pv, cache_mode cm)
{
    return arch::vmem::map_huge_page(
        k_addr_space.ptable, from, to, vmem_mask(pv, cm)
    );
}
bool gx::vkspace::unmap(vaddr which)
{
    return arch::vmem::unmap(k_addr_space.ptable, which);
}
void gx::vkspace::make_current()
{
    arch::vmem::set_context(ptable);
}
paddr gx::vkspace::translate(vaddr from)
{
    return arch::vmem::translate(ptable, from);
}
} // namespace gx
