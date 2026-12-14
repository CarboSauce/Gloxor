export module arch_asm.paging;
import arch.addrspace;
import gloxor.types;
import std.compat;

// TODO: this namespace name is so bad, change it
export namespace x86::vmem {
enum PagingBits
{
    present = 1,
    writable = 1 << 1,
    user = 1 << 2,
    writeThrough = 1 << 3,
    cacheDisable = 1 << 4,
    accessed = 1 << 5,
    dirty = 1 << 6,
    granul = 1 << 7,
    globalPage = 1 << 8,
    ptePAT = 1 << 7,
    pdePAT = 1 << 12,
    pdptePAT = 1 << 12,
    noexec = size_t(1) << 63
};
enum class PteShift
{
    lvl1 = 12, // 4KB page
    lvl2 = 21, // 2MB page
    lvl3 = 30, // 1GB page
    lvl4 = 39,
    lvl5 = 48
};

constexpr u64 get_physical(u64 entry)
{
    return (entry & 0x000f'ffff'ffff'f000);
}

constexpr u64 mask_entry(u64 physAddr, u64 mask)
{
    return (get_physical(physAddr)) | mask;
}
constexpr size_t pte_index(u64 addr, PteShift shiftval)
{
    return (addr >> static_cast<int>(shiftval)) & 0x1ff;
}

enum PageLevel
{
    lvl1 = 1,
    lvl2,
    lvl3,
    lvl4,
    lvl5
};

template <size_t I>
struct alignas(0x1000) PageTable;

template <size_t I>
struct PageEntry
{
    constexpr static size_t LVL = I;
    u64 entry;
    void set(vaddr addr, PagingBits mask)
    {
        entry = (addr & 0x000ffffffffff000) | mask;
    }
    auto paddr() const
    {
        return entry & 0x000ffffffffff000;
    }
    auto const* vaddr() const
    {
        auto realaddr = paddr();
        if (realaddr < arch::PHYSICAL_MEM_BASE)
            realaddr += arch::PHYSICAL_MEM_BASE;
        return reinterpret_cast<PageTable<PageLevel(LVL - 1)>*>(realaddr);
    }
    auto vaddr()
    {
        auto realaddr = paddr();
        if (realaddr < arch::PHYSICAL_MEM_BASE)
            realaddr += arch::PHYSICAL_MEM_BASE;
        return reinterpret_cast<PageTable<PageLevel(LVL - 1)>*>(realaddr);
    }
    constexpr bool is_present() const
    {
        return (entry & present) != 0;
    }
    constexpr bool is_huge() const
    {
        if constexpr (I == lvl1)
            return false;
        else
            return (entry & granul) != 0;
    }
    void clear()
    {
        entry = 0;
    }
};

/**
 * @brief Type used for managing page tables
 * slowly shift towards using this type for all ptable manipulations
 */
template <size_t I>
struct alignas(0x1000) PageTable
{
    static constexpr size_t LVL = I;
    static_assert(
        LVL > 0 and LVL < 5,
        "Page table level must be between 1 and 4"
    );
    static constexpr size_t SHIFT = LVL * 9 + 3;
    static constexpr size_t PAGE_SIZE = size_t(1) << SHIFT; // 4K, 2M, 1G, 512G
    static constexpr vaddr PAGE_MASK = ~(PAGE_SIZE - 1);

    PageEntry<I> entries[512];

    auto begin()
    {
        return entries;
    }
    auto end()
    {
        return entries + 512;
    }
    auto index(vaddr addr) const
    {
        return (addr >> SHIFT) & 0x1ff;
    }
    PageEntry<I> const& entry(vaddr addr) const
    {
        return entries[index(addr)];
    }
    PageEntry<I>& entry(vaddr addr)
    {
        return const_cast<PageEntry<I>&>(
            static_cast<PageTable<I> const&>(*this).entry(addr)
        );
    }
    /**
     * @brief Obtains lower level table from the provided addr
     * @param addr Address used for retrieving next table
     * @return Next table of lower level
     */
    auto const* next(vaddr addr) const
    {
        static_assert(
            I > PageLevel::lvl1, "Can't get next table from lvl1 page table"
        );
        return entries[index(addr)].vaddr();
    }
    auto next(vaddr addr)
    {
        static_assert(
            I > PageLevel::lvl1, "Can't get next table from lvl1 page table"
        );
        return entries[index(addr)].vaddr();
    }
};

} // namespace x86::vmem
