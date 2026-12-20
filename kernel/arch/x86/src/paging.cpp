module arch.paging;
import gloxor.types;
import gloxor.system;
import gloxor.memory;
import arch_asm;
import arch;
import std;
import glox;
import std.compat;

#include "glox/assert.hpp"

/*
    on x86, paging looks like a tree, so we need to traverse the tree of height
   5
*/
using namespace arch::vmem;
using namespace arch;
using namespace x86::vmem;
using namespace gx;

template <size_t I>
glox::pair<page_table<I - 1> const*, bool> translate_single_entry(
    page_table<I> const& ctx,
    vaddr from
)
{
    auto entry = ctx.entry(from);
    if (not(entry.entry & PRESENT))
        return { nullptr, true };
    else if (entry.entry & GRANUL)
        return { (page_table<I - 1> const*)entry.paddr(), true };
    return { entry.vaddr(), false };
}

namespace arch::vmem {
inline bool alloc_page_if_needed(u64& entry, u64 mask)
{
    if (entry & PRESENT)
        return true;
    auto* page = k_polly_page_alloc.alloc(1);
    if (not page)
        return false;

    glox::memset(page, 0, gx::PMM_CHUNK_SIZE);
    entry = mask_entry(get_real_address(reinterpret_cast<vaddr>(page)), mask);
    return true;
}

bool map_huge_page(VmemCtxT context, vaddr from, vaddr to, u64 mask)
{
    auto* ctx = (page_table<4>*)context;
    auto& e4 = ctx->entry(from);
    auto res = alloc_page_if_needed(e4.entry, mask);
    GLOX_ASSERT(res);
    auto& e3 = e4.vaddr()->entry(from);
    res = alloc_page_if_needed(e3.entry, mask);
    GLOX_ASSERT(res);
    e3.vaddr()->entry(from).entry = mask_entry(to & ~0x100000, mask | GRANUL);
    return true;
}

bool map(VmemCtxT context, vaddr from, vaddr to, u64 mask)
{
    auto* ctx = (page_table<4>*)context;
    auto& e4 = ctx->entry(from);
    auto res = alloc_page_if_needed(e4.entry, mask);
    GLOX_ASSERT(res);
    auto& e3 = e4.vaddr()->entry(from);
    res = alloc_page_if_needed(e3.entry, mask);
    GLOX_ASSERT(res);
    auto& e2 = e3.vaddr()->entry(from);
    res = alloc_page_if_needed(e2.entry, mask);
    GLOX_ASSERT(res);
    e2.vaddr()->entry(from).entry = mask_entry(get_physical(to), mask);
    return true;
}

bool unmap(VmemCtxT context, vaddr whichVirtual)
{
    if (not context)
        return false;

    auto from = reinterpret_cast<vaddr>(whichVirtual);
    auto* ctx = reinterpret_cast<page_table<4>*>(context);

    auto& e4 = ctx->entry(from);
    if (not(e4.entry & PRESENT))
        return false;

    auto& e3 = e4.vaddr()->entry(from);
    if (not(e3.entry & PRESENT))
        return false;

    if (e3.entry & GRANUL) {
        e3.entry = 0;
        arch::vmem::flush_single(reinterpret_cast<void*>(whichVirtual));
        return true;
    }

    auto& e2 = e3.vaddr()->entry(from);
    if (not(e2.entry & PRESENT))
        return false;

    if (e2.entry & GRANUL) {
        e2.entry = 0;
        arch::vmem::flush_single(reinterpret_cast<void*>(whichVirtual));
        return true;
    }

    auto& e1 = e2.vaddr()->entry(from);
    if (not(e1.entry & PRESENT))
        return false;

    e1.entry = 0;
    arch::vmem::flush_single(reinterpret_cast<void*>(whichVirtual));
    return true;
}

vaddr translate(VmemCtxT pt, vaddr from)
{
    auto* ctx = (page_table<4> const*)pt;
    auto e4 = translate_single_entry(*ctx, from);
    if (e4.second)
        return (vaddr)e4.first;
    auto e3 = translate_single_entry(*e4.first, from);
    if (e3.second)
        return (vaddr)e3.first;
    auto e2 = translate_single_entry(*e3.first, from);
    if (e2.second)
        return (vaddr)e2.first;
    auto e1 = e2.first->entry(from);
    if (not(e1.entry & PRESENT))
        return 0;
    return e1.paddr();
}

namespace {
    inline bool alloc_table_if_needed(u64& entry, vpage_flags mask)
    {
        if (entry & PRESENT)
            return true;

        auto* page = gx::page_alloc();
        if (not page)
            return false;

        glox::memset(page, 0, gx::PMM_CHUNK_SIZE);
        entry
            = mask_entry(get_real_address(reinterpret_cast<vaddr>(page)), mask);
        return true;
    }

    constexpr bool is_aligned(u64 val, usize align)
    {
        return (val & (align - 1)) == 0;
    }
} // namespace

page_cursor::page_cursor(VmemCtxT ctx, vaddr start, usize len)
    : cur_(start)
    , end_(start + len)
    , pml4_(reinterpret_cast<page_table<4>*>(ctx))
{
}

void page_cursor::advance(usize step)
{
    vaddr prev = cur_;
    cur_ += step;
    leaf_lvl_ = 0;

    if (cur_ >= end_) {
        pdpt_ = nullptr;
        pd_ = nullptr;
        pt_ = nullptr;
        return;
    }

    // Invalidate cached lower-level tables if we crossed their index boundary
    if ((prev ^ cur_) >> page_table<4>::SHIFT) {
        pdpt_ = nullptr;
        pd_ = nullptr;
        pt_ = nullptr;
    } else if ((prev ^ cur_) >> page_table<3>::SHIFT) {
        pd_ = nullptr;
        pt_ = nullptr;
    } else if ((prev ^ cur_) >> page_table<2>::SHIFT) {
        pt_ = nullptr;
    }
}

bool page_cursor::ensure_path(usize target_lvl, vpage_flags intermediate_flags)
{
    if (not pml4_)
        return false;

    if (not pdpt_) {
        auto& e4 = pml4_->entry(cur_);
        if (not alloc_table_if_needed(e4.entry, intermediate_flags))
            return false;
        pdpt_ = e4.vaddr();
    }
    if (target_lvl == 3)
        return true;

    if (not pd_) {
        auto& e3 = pdpt_->entry(cur_);
        if ((e3.entry & PRESENT) and (e3.entry & GRANUL))
            return false; // Already mapped as a 1GiB huge page
        if (not alloc_table_if_needed(e3.entry, intermediate_flags))
            return false;
        pd_ = e3.vaddr();
    }
    if (target_lvl == 2)
        return true;

    if (not pt_) {
        auto& e2 = pd_->entry(cur_);
        if ((e2.entry & PRESENT) and (e2.entry & GRANUL))
            return false; // Already mapped as a 2MiB huge page
        if (not alloc_table_if_needed(e2.entry, intermediate_flags))
            return false;
        pt_ = e2.vaddr();
    }
    return true;
}

bool page_cursor::map_current(
    paddr phys,
    vpage_flags flags,
    page_size page_size
)
{
    if (done() or not pml4_)
        return false;

    vpage_flags inter_flags = PRESENT | WRITABLE | (flags & USER);
    vpage_flags leaf_flags = flags | PRESENT;

    switch (page_size) {
    case page_size::SIZE_1G: {
        if (not ensure_path(3, inter_flags))
            return false;
        pdpt_->entry(cur_).entry = mask_entry(phys, leaf_flags | GRANUL);
        break;
    }
    case page_size::SIZE_2M: {
        if (not ensure_path(2, inter_flags))
            return false;
        pd_->entry(cur_).entry = mask_entry(phys, leaf_flags | GRANUL);
        break;
    }
    case page_size::SIZE_4K: {
        if (not ensure_path(1, inter_flags))
            return false;
        pt_->entry(cur_).entry = mask_entry(phys, leaf_flags);
        break;
    }
    }

    advance(static_cast<usize>(page_size));
    return true;
}

bool page_cursor::map_range(
    paddr phys_start,
    vpage_flags flags,
    bool allow_huge
)
{
    paddr phys = phys_start;

    while (not done()) {
        usize rem = remaining();
        page_size step = page_size::SIZE_4K;

        if (allow_huge) {
            if (rem >= usize(page_size::SIZE_1G)
                and is_aligned(cur_, usize(page_size::SIZE_1G))
                and is_aligned(phys, usize(page_size::SIZE_1G))) {
                step = page_size::SIZE_1G;
            } else if (
                rem >= usize(page_size::SIZE_2M)
                and is_aligned(cur_, usize(page_size::SIZE_2M))
                and is_aligned(phys, usize(page_size::SIZE_2M))
            ) {
                step = page_size::SIZE_2M;
            }
        }

        if (not map_current(phys, flags, step))
            return false;

        phys += static_cast<usize>(step);
    }

    return true;
}

bool page_cursor::seek_next_mapped()
{
    if (not pml4_)
        return false;

    while (cur_ < end_) {
        if (not pdpt_) {
            auto& e4 = pml4_->entry(cur_);
            if (not(e4.entry & PRESENT)) {
                constexpr usize step = usize(1) << page_table<4>::SHIFT;
                advance(step - (cur_ & (step - 1)));
                continue;
            }
            pdpt_ = e4.vaddr();
        }

        if (not pd_) {
            auto& e3 = pdpt_->entry(cur_);
            if (not(e3.entry & PRESENT)) {
                constexpr usize step = usize(1) << page_table<3>::SHIFT;
                advance(step - (cur_ & (step - 1)));
                continue;
            }
            if (e3.entry & GRANUL) {
                leaf_lvl_ = 3;
                return true;
            }
            pd_ = e3.vaddr();
        }

        if (not pt_) {
            auto& e2 = pd_->entry(cur_);
            if (not(e2.entry & PRESENT)) {
                constexpr usize step = usize(1) << page_table<2>::SHIFT;
                advance(step - (cur_ & (step - 1)));
                continue;
            }
            if (e2.entry & GRANUL) {
                leaf_lvl_ = 2;
                return true;
            }
            pt_ = e2.vaddr();
        }

        auto& e1 = pt_->entry(cur_);
        if (not(e1.entry & PRESENT)) {
            advance(PAGE_SIZE);
            continue;
        }

        leaf_lvl_ = 1;
        return true;
    }

    return false;
}

unmap_result page_cursor::unmap_current()
{
    unmap_result res { 0, 0 };
    vaddr target = cur_;

    switch (leaf_lvl_) {
    case 3: {
        auto& e3 = pdpt_->entry(target);
        res = { e3.paddr(), usize(page_size::SIZE_1G) };
        e3.entry = 0;
        break;
    }
    case 2: {
        auto& e2 = pd_->entry(target);
        res = { e2.paddr(), usize(page_size::SIZE_2M) };
        e2.entry = 0;
        break;
    }
    case 1: {
        auto& e1 = pt_->entry(target);
        res = { e1.paddr(), usize(page_size::SIZE_4K) };
        e1.entry = 0;
        break;
    }
    default:
        return res;
    }

    flush_single(reinterpret_cast<void const*>(target));
    advance(res.size);
    return res;
}

usize page_cursor::unmap_range(
    glox::function_ref<void(vaddr, paddr, usize)> on_unmap
)
{
    usize unmapped_bytes = 0;

    while (seek_next_mapped()) {
        vaddr va = cur_;
        auto res = unmap_current();
        unmapped_bytes += res.size;
        if (on_unmap)
            on_unmap(va, res.phys, res.size);
    }

    return unmapped_bytes;
}

} // namespace arch::vmem
