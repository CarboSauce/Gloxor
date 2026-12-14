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
glox::pair<PageTable<I - 1> const*, bool> translate_single_entry(
    PageTable<I> const& ctx,
    vaddr from
)
{
    auto entry = ctx.entry(from);
    if (not(entry.entry & present))
        return { nullptr, true };
    else if (entry.entry & granul)
        return { (PageTable<I - 1> const*)entry.paddr(), true };
    return { entry.vaddr(), false };
}

namespace arch::vmem {
inline bool alloc_page_if_needed(u64& entry, u64 mask)
{
    if (entry & present)
        return true;
    auto* page = kPollyPageAlloc.alloc(1);
    if (not page)
        return false;

    glox::memset(page, 0, gx::pmmChunkSize);
    entry = mask_entry(get_real_address(reinterpret_cast<vaddr>(page)), mask);
    return true;
}

bool map_huge_page(VmemCtxT context, vaddr from, vaddr to, u64 mask)
{
    auto* ctx = (PageTable<4>*)context;
    auto& e4 = ctx->entry(from);
    auto res = alloc_page_if_needed(e4.entry, mask);
    GLOX_ASSERT(res);
    auto& e3 = e4.vaddr()->entry(from);
    res = alloc_page_if_needed(e3.entry, mask);
    GLOX_ASSERT(res);
    e3.vaddr()->entry(from).entry = mask_entry(to & ~0x100000, mask | granul);
    return true;
}

bool map(VmemCtxT context, vaddr from, vaddr to, u64 mask)
{
    auto* ctx = (PageTable<4>*)context;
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

bool unmap(VmemCtxT context, void const* whichVirtual)
{
    if (not context)
        return false;

    auto from = reinterpret_cast<vaddr>(whichVirtual);
    auto* ctx = reinterpret_cast<PageTable<4>*>(context);

    auto& e4 = ctx->entry(from);
    if (not(e4.entry & present))
        return false;

    auto& e3 = e4.vaddr()->entry(from);
    if (not(e3.entry & present))
        return false;

    if (e3.entry & granul) {
        e3.entry = 0;
        arch::vmem::flush_single(whichVirtual);
        return true;
    }

    auto& e2 = e3.vaddr()->entry(from);
    if (not(e2.entry & present))
        return false;

    if (e2.entry & granul) {
        e2.entry = 0;
        arch::vmem::flush_single(whichVirtual);
        return true;
    }

    auto& e1 = e2.vaddr()->entry(from);
    if (not(e1.entry & present))
        return false;

    e1.entry = 0;
    arch::vmem::flush_single(whichVirtual);
    return true;
}

vaddr translate(VmemCtxT pt, vaddr from)
{
    auto* ctx = (PageTable<4> const*)pt;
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
    if (not(e1.entry & present))
        return 0;
    return e1.paddr();
}

namespace {
    inline bool alloc_table_if_needed(u64& entry, vpage_flags mask)
    {
        if (entry & present)
            return true;

        auto* page = gx::page_alloc();
        if (!page)
            return false;

        glox::memset(page, 0, gx::pmmChunkSize);
        entry
            = mask_entry(get_real_address(reinterpret_cast<vaddr>(page)), mask);
        return true;
    }

    constexpr bool is_aligned(u64 val, usize align)
    {
        return (val & (align - 1)) == 0;
    }
} // namespace

PageCursor::PageCursor(VmemCtxT ctx, vaddr start, usize len)
    : cur_(start)
    , end_(start + len)
    , pml4_(reinterpret_cast<PageTable<4>*>(ctx))
{
}

void PageCursor::advance(usize step)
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
    if ((prev ^ cur_) >> PageTable<4>::SHIFT) {
        pdpt_ = nullptr;
        pd_ = nullptr;
        pt_ = nullptr;
    } else if ((prev ^ cur_) >> PageTable<3>::SHIFT) {
        pd_ = nullptr;
        pt_ = nullptr;
    } else if ((prev ^ cur_) >> PageTable<2>::SHIFT) {
        pt_ = nullptr;
    }
}

bool PageCursor::ensure_path(usize target_lvl, vpage_flags intermediate_flags)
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
        if ((e3.entry & present) and (e3.entry & granul))
            return false; // Already mapped as a 1GiB huge page
        if (not alloc_table_if_needed(e3.entry, intermediate_flags))
            return false;
        pd_ = e3.vaddr();
    }
    if (target_lvl == 2)
        return true;

    if (not pt_) {
        auto& e2 = pd_->entry(cur_);
        if ((e2.entry & present) and (e2.entry & granul))
            return false; // Already mapped as a 2MiB huge page
        if (not alloc_table_if_needed(e2.entry, intermediate_flags))
            return false;
        pt_ = e2.vaddr();
    }
    return true;
}

bool PageCursor::map_current(paddr phys, vpage_flags flags, PageSize page_size)
{
    if (done() or not pml4_)
        return false;

    vpage_flags interFlags = present | writable | (flags & user);
    vpage_flags leafFlags = flags | present;

    switch (page_size) {
    case PageSize::size1G: {
        if (not ensure_path(3, interFlags))
            return false;
        pdpt_->entry(cur_).entry = mask_entry(phys, leafFlags | granul);
        break;
    }
    case PageSize::size2M: {
        if (not ensure_path(2, interFlags))
            return false;
        pd_->entry(cur_).entry = mask_entry(phys, leafFlags | granul);
        break;
    }
    case PageSize::size4K: {
        if (not ensure_path(1, interFlags))
            return false;
        pt_->entry(cur_).entry = mask_entry(phys, leafFlags);
        break;
    }
    }

    advance(static_cast<usize>(page_size));
    return true;
}

bool PageCursor::map_range(paddr phys_start, vpage_flags flags, bool allow_huge)
{
    paddr phys = phys_start;

    while (not done()) {
        usize rem = remaining();
        PageSize step = PageSize::size4K;

        if (allow_huge) {
            if (rem >= usize(PageSize::size1G)
                and is_aligned(cur_, usize(PageSize::size1G))
                and is_aligned(phys, usize(PageSize::size1G))) {
                step = PageSize::size1G;
            } else if (
                rem >= usize(PageSize::size2M)
                and is_aligned(cur_, usize(PageSize::size2M))
                and is_aligned(phys, usize(PageSize::size2M))
            ) {
                step = PageSize::size2M;
            }
        }

        if (not map_current(phys, flags, step))
            return false;

        phys += static_cast<usize>(step);
    }

    return true;
}

bool PageCursor::seek_next_mapped()
{
    if (not pml4_)
        return false;

    while (cur_ < end_) {
        if (not pdpt_) {
            auto& e4 = pml4_->entry(cur_);
            if (not(e4.entry & present)) {
                constexpr usize step = usize(1) << PageTable<4>::SHIFT;
                advance(step - (cur_ & (step - 1)));
                continue;
            }
            pdpt_ = e4.vaddr();
        }

        if (not pd_) {
            auto& e3 = pdpt_->entry(cur_);
            if (not(e3.entry & present)) {
                constexpr usize step = usize(1) << PageTable<3>::SHIFT;
                advance(step - (cur_ & (step - 1)));
                continue;
            }
            if (e3.entry & granul) {
                leaf_lvl_ = 3;
                return true;
            }
            pd_ = e3.vaddr();
        }

        if (not pt_) {
            auto& e2 = pd_->entry(cur_);
            if (not(e2.entry & present)) {
                constexpr usize step = usize(1) << PageTable<2>::SHIFT;
                advance(step - (cur_ & (step - 1)));
                continue;
            }
            if (e2.entry & granul) {
                leaf_lvl_ = 2;
                return true;
            }
            pt_ = e2.vaddr();
        }

        auto& e1 = pt_->entry(cur_);
        if (not(e1.entry & present)) {
            advance(PAGE_SIZE);
            continue;
        }

        leaf_lvl_ = 1;
        return true;
    }

    return false;
}

UnmapResult PageCursor::unmap_current()
{
    UnmapResult res { 0, 0 };
    vaddr target = cur_;

    switch (leaf_lvl_) {
    case 3: {
        auto& e3 = pdpt_->entry(target);
        res = { e3.paddr(), usize(PageSize::size1G) };
        e3.entry = 0;
        break;
    }
    case 2: {
        auto& e2 = pd_->entry(target);
        res = { e2.paddr(), usize(PageSize::size2M) };
        e2.entry = 0;
        break;
    }
    case 1: {
        auto& e1 = pt_->entry(target);
        res = { e1.paddr(), usize(PageSize::size4K) };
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

usize PageCursor::unmap_range(
    glox::function_ref<void(vaddr, paddr, usize)> on_unmap
)
{
    usize unmappedBytes = 0;

    while (seek_next_mapped()) {
        vaddr va = cur_;
        auto res = unmap_current();
        unmappedBytes += res.size;
        if (on_unmap)
            on_unmap(va, res.phys, res.size);
    }

    return unmappedBytes;
}

} // namespace arch::vmem
