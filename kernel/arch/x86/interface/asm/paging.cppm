export module arch_asm.paging;
import arch.addrspace;
import gloxor.types;
import std.compat;

// TODO: this namespace name is so bad, change it
export namespace x86::vmem {
enum paging_bits
{
    PRESENT = 1,
    WRITABLE = 1 << 1,
    USER = 1 << 2,
    WRITE_THROUGH = 1 << 3,
    CACHE_DISABLE = 1 << 4,
    ACCESSED = 1 << 5,
    DIRTY = 1 << 6,
    GRANUL = 1 << 7,
    GLOBAL_PAGE = 1 << 8,
    PTE_PAT = 1 << 7,
    PDE_PAT = 1 << 12,
    PDPTE_PAT = 1 << 12,
    NOEXEC = size_t(1) << 63
};
enum class pte_shift
{
    LVL1 = 12, // 4KB page
    LVL2 = 21, // 2MB page
    LVL3 = 30, // 1GB page
    LVL4 = 39,
    LVL5 = 48
};

constexpr u64 get_physical(u64 entry)
{
    return (entry & 0x000f'ffff'ffff'f000);
}

constexpr u64 mask_entry(u64 physAddr, u64 mask)
{
    return (get_physical(physAddr)) | mask;
}
constexpr size_t pte_index(u64 addr, pte_shift shiftval)
{
    return (addr >> static_cast<int>(shiftval)) & 0x1ff;
}

enum page_level
{
    LVL1 = 1,
    LVL2,
    LVL3,
    LVL4,
    LVL5
};

template <size_t I>
struct alignas(0x1000) page_table;

template <size_t I>
struct page_entry
{
    constexpr static size_t LVL = I;
    u64 entry;
    void set(vaddr addr, paging_bits mask)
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
        return reinterpret_cast<page_table<page_level(LVL - 1)>*>(realaddr);
    }
    auto vaddr()
    {
        auto realaddr = paddr();
        if (realaddr < arch::PHYSICAL_MEM_BASE)
            realaddr += arch::PHYSICAL_MEM_BASE;
        return reinterpret_cast<page_table<page_level(LVL - 1)>*>(realaddr);
    }
    constexpr bool is_present() const
    {
        return (entry & PRESENT) != 0;
    }
    constexpr bool is_huge() const
    {
        if constexpr (I == LVL1)
            return false;
        else
            return (entry & GRANUL) != 0;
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
struct alignas(0x1000) page_table
{
    static constexpr size_t LVL = I;
    static_assert(
        LVL > 0 and LVL < 5,
        "Page table level must be between 1 and 4"
    );
    static constexpr size_t SHIFT = LVL * 9 + 3;
    static constexpr size_t PAGE_SIZE = size_t(1) << SHIFT; // 4K, 2M, 1G, 512G
    static constexpr vaddr PAGE_MASK = ~(PAGE_SIZE - 1);

    page_entry<I> entries[512];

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
    page_entry<I> const& entry(vaddr addr) const
    {
        return entries[index(addr)];
    }
    page_entry<I>& entry(vaddr addr)
    {
        return const_cast<page_entry<I>&>(
            static_cast<page_table<I> const&>(*this).entry(addr)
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
            I > page_level::LVL1, "Can't get next table from lvl1 page table"
        );
        return entries[index(addr)].vaddr();
    }
    auto next(vaddr addr)
    {
        static_assert(
            I > page_level::LVL1, "Can't get next table from lvl1 page table"
        );
        return entries[index(addr)].vaddr();
    }
};

} // namespace x86::vmem
