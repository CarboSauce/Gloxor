export module gloxor.memory.pfndb;

import glox;
import gloxor.types;
import std;
import std.compat;
import gloxor.memory.virtmem;
import gloxor.memory.pmm;
import arch;
import gloxor.kinfo;
import gloxor.system.logging;

#include <glox/assert.hpp>

export namespace gx {
struct pfn_desc
{
    enum pfn_desc_type
    {
        TAG_BUDDY = 0x00,
        TAG_META = 0x01,
        TAG_SLAB = 0x02,
        TAG_LARGE = 0x03,
        TAG_LARGE_TAIL = 0x04,
        TAG_INVALID = 0x05,
        TAG_MASK = 0x1F
    };
    u64 entry;

    bool is_buddy() const
    {
        return (entry & TAG_MASK) == TAG_BUDDY;
    }
    bool is_meta() const
    {
        return (entry & TAG_MASK) == TAG_META;
    }
    bool is_slab() const
    {
        return (entry & TAG_MASK) == TAG_SLAB;
    }
    bool is_large() const
    {
        return (entry & TAG_MASK) == TAG_LARGE;
    }
    bool is_large_tail() const
    {
        return (entry & TAG_MASK) == TAG_LARGE_TAIL;
    }
    static pfn_desc make_reserved()
    {
        return { 0 };
    }
    static pfn_desc make_buddy_free(std::size_t o) noexcept
    {
        return { (u64(o) << 6) | 32 };
    }
    static pfn_desc make_allocated(std::size_t o) noexcept
    {
        return { u64(o) << 6 };
    }
    bool is_buddy_free() const noexcept
    {
        auto v = entry;
        return (v & 31) == 0 and (v & 32) != 0;
    }
    usize buddy_order() const noexcept
    {
        return entry >> 6;
    }

    static pfn_desc from_raw(std::uint64_t r) noexcept
    {
        return { r };
    }
    std::uint64_t raw() const noexcept
    {
        return entry;
    }
    void set_desc(pfn_desc desc)
    {
        entry = desc.entry;
    }
};

class pfndb_manager
{
    // TODO: should be std::atomic, needs to change api of buddy allocator
    // or maybe should change PfndbEntry to atomic<u64> entry
    std::atomic<pfn_desc>* pfndb_entries;
    usize entry_count;

    static constexpr std::size_t PAGE_SIZE = 4096;
    static constexpr std::size_t PFNS_PER_PAGE = PAGE_SIZE / sizeof(pfn_desc);
    static constexpr std::size_t SEGMENT_SHIFT
        = 12 + std::countr_zero(PFNS_PER_PAGE);

public:
    [[nodiscard]] pfn_desc get_desc(std::uintptr_t pfn) const
    {
        GLOX_ASSERT(pfn < entry_count);

        return reinterpret_cast<std::atomic<pfn_desc> const*>(
            arch::PFN_DB_BASE
        )[pfn]
            .load();
    }
    void set_desc(std::uintptr_t pfn, pfn_desc desc)
    {
        auto* ptr
            = reinterpret_cast<std::atomic<pfn_desc>*>(arch::PFN_DB_BASE) + pfn;
        ptr->store(desc);
    }
    [[nodiscard]] void* pfn_to_virt(std::uintptr_t pfn) const
    {
        return (void*)arch::to_virt(pfn << 12);
    }
    [[nodiscard]] bool is_valid(std::uintptr_t pfn) const
    {
        return pfn < entry_count;
    }

    static constexpr std::uint64_t TAG_BUDDY = pfn_desc::TAG_BUDDY;
    static constexpr std::uint64_t TAG_META = pfn_desc::TAG_META;
    static constexpr std::uint64_t TAG_SLAB = pfn_desc::TAG_SLAB;
    static constexpr std::uint64_t TAG_LARGE = pfn_desc::TAG_LARGE;
    static constexpr std::uint64_t TAG_LARGE_TAIL = pfn_desc::TAG_LARGE_TAIL;
    static constexpr std::uint64_t TAG_INVALID = pfn_desc::TAG_INVALID;

    friend void init_pfndb();
};

constinit inline pfndb_manager pfndb_manager = { };

struct pfndb_accessor
{
    [[nodiscard]] pfn_desc get_desc(std::uintptr_t pfn) const
    {
        return pfndb_manager.get_desc(pfn);
    }
    void set_desc(std::uintptr_t pfn, pfn_desc desc)
    {
        return pfndb_manager.set_desc(pfn, desc);
    }
    [[nodiscard]] void* pfn_to_virt(std::uintptr_t pfn) const
    {
        return pfndb_manager.pfn_to_virt(pfn);
    }
    [[nodiscard]] std::uintptr_t virt_to_pfn(void const* p) const
    {
        return arch::get_real_address((vaddr)p) >> 12;
    }
    [[nodiscard]] bool is_valid(std::uintptr_t pfn) const
    {
        return pfndb_manager.is_valid(pfn);
    }

    static constexpr std::uint64_t TAG_BUDDY = pfn_desc::TAG_BUDDY;
    static constexpr std::uint64_t TAG_META = pfn_desc::TAG_META;
    static constexpr std::uint64_t TAG_SLAB = pfn_desc::TAG_SLAB;
    static constexpr std::uint64_t TAG_LARGE = pfn_desc::TAG_LARGE;
    static constexpr std::uint64_t TAG_LARGE_TAIL = pfn_desc::TAG_LARGE_TAIL;
    static constexpr std::uint64_t TAG_INVALID = pfn_desc::TAG_INVALID;
};
static_assert(glox::pfndb_accessor<pfndb_accessor>);

void init_pfndb()
{
    // this allocation code can be probably reworked
    // instead of using list make a segment array in deque fashion

    struct backing_map_region
    {
        uintptr_t base;
        usize length;
    };

    struct backing_map_region_entry
    {
        backing_map_region region;
        glox::list_node list_node;
    };
    glox::intrusive_list<backing_map_region_entry> backing_map_regions = { };
    constexpr usize page_size = arch::vmem::PAGE_SIZE;
    constexpr usize pfns_per_page = page_size / sizeof(pfn_desc);

    usize const base = arch::PFN_DB_BASE;

    auto is_available = [](auto const& region) {
        return region.type == boot_info::mem_types::USABLE
            or region.type == boot_info::mem_types::RECLAIMABLE;
    };

    // find the highest pfn
    usize max_pfn = 0;

    for (auto const& region : gx::machine_info.mmap_entries) {
        if (not is_available(region))
            continue;

        max_pfn = std::max(
            max_pfn,
            static_cast<usize>(
                (region.base + region.length) / arch::vmem::PAGE_SIZE
            )
        );
    }

    pfndb_manager.entry_count = max_pfn;

    gx::println("[pfndb] % PFNs", max_pfn);

    // build a list of populated pfn db segments
    for (auto const& region : gx::machine_info.mmap_entries) {
        if (not is_available(region) or not region.length)
            continue;

        usize const first
            = (region.base + page_size - 1) / page_size / pfns_per_page;

        usize const last
            = ((region.base + region.length - 1) / page_size) / pfns_per_page;

        for (usize segment = first; segment <= last; ++segment) {
            bool exists = false;

            for (auto const& entry : backing_map_regions) {
                usize const start = (entry.region.base - base) / page_size;

                usize const end = start + entry.region.length / page_size;

                if (segment >= start and segment < end) {
                    exists = true;
                    break;
                }
            }

            if (exists)
                continue;

            auto* entry = static_cast<backing_map_region_entry*>(
                gx::boot_alloc(sizeof(backing_map_region_entry))
            );

            new (entry) backing_map_region_entry {
                .region = {
                    .base = base + segment * page_size,
                    .length = page_size,
                },
                .list_node = {},
            };

            backing_map_regions.push_back(entry);
        }
    }

    // allocate and map backing pages
    usize mapped_segments = 0;

    for (auto const& entry : backing_map_regions) {
        usize const start = (entry.region.base - base) / page_size;

        usize const count = entry.region.length / page_size;

        for (usize i = 0; i < count; ++i) {
            auto* page = static_cast<pfn_desc*>(gx::page_alloc());

            GLOX_ASSERT(page != nullptr);

            k_addr_space.map(
                base + (start + i) * page_size,
                arch::get_real_address(reinterpret_cast<vaddr>(page)),
                arch::vmem::page_privileges::READ_WRITE,
                arch::vmem::page_caching::WRITE_COMBINE
            );

            for (usize j = 0; j < pfns_per_page; ++j) {
                new (&page[j]) pfn_desc {
                    .entry = pfn_desc::TAG_INVALID,
                };
            }

            ++mapped_segments;
        }
    }

    // initialize available physical pages
    pfndb_manager.pfndb_entries
        = reinterpret_cast<std::atomic<pfn_desc>*>(base);

    for (auto const& region : gx::machine_info.mmap_entries) {
        if (not is_available(region))
            continue;

        usize const first = (region.base + page_size - 1) / page_size;

        usize const last = (region.base + region.length) / page_size;

        for (usize pfn = first; pfn < last; ++pfn)
            pfndb_manager.set_desc(pfn, pfn_desc::make_allocated(0));
    }

    backing_map_regions.clear([](auto* ptr) {
        gx::boot_dealloc(ptr, sizeof(*ptr));
    });

    gx::println("[pfndb] initialized, % segments mapped", mapped_segments);
}
} // namespace gx
