export module gloxor.kinfo;
import std;
import std.compat;
import glox;
import gloxor.types;
import arch;
#include <glox/assert.hpp>

export namespace gx {
struct boot_info
{
    enum class mem_types
    {
        USABLE,
        RESERVED,
        ACPI_RECLAIM,
        ACPI_NVS,
        BAD_MEM,
        RECLAIMABLE,
        KERNEL,
        FRAMEBUFFER
    };
    struct memory_map
    {
        paddr base;
        usize length;
        mem_types type;
    };
    struct fb_info
    {
        paddr begin;
        paddr end;
        usize pitch;
        usize height;
        usize width;
        u8 red_mask_size;
        u8 red_mask_shift;
        u8 green_mask_size;
        u8 green_mask_shift;
        u8 blue_mask_size;
        u8 blue_mask_shift;
    };

    struct cpu_info
    {
        usize count;
        glox::span<void*> per_cpu_vars;
        arch::cpu_info arch_cpu_info;
        std::atomic<u32> online_cpus;
    };

    ::glox::span<memory_map> mmap_entries;
    fb_info fb_info_entry;
    cpu_info cpu_info;
    uintptr_t main_stack;
    uintptr_t main_stack_size;
    ::glox::span<u8> kernel_code;
};
std::string_view memtype_to_str(boot_info::mem_types memtype)
{
    switch (memtype) {
    case boot_info::mem_types::USABLE:
        return "USABLE";
    case boot_info::mem_types::RESERVED:
        return "RESERVED";
    case boot_info::mem_types::ACPI_RECLAIM:
        return "ACPI RECLAIMABLE";
    case boot_info::mem_types::ACPI_NVS:
        return "ACPI NVS";
    case boot_info::mem_types::BAD_MEM:
        return "BAD MEMORY";
    case boot_info::mem_types::RECLAIMABLE:
        return "RECLAIMABLE";
    case boot_info::mem_types::KERNEL:
        return "KERNEL";
    case boot_info::mem_types::FRAMEBUFFER:
        return "FRAMEBUFFER";
    }
    GLOX_UNREACHABLE();
    return "UNKNOWN";
}
constinit inline gx::boot_info machine_info = { };
} // namespace gx
