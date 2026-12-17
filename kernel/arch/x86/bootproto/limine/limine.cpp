import arch;
import glox;
import gloxor;
import gloxor.types;
import gloxor.system;
import gloxor.memory;
import std.compat;

#include "limine.h"
#include "glox/assert.hpp"

extern "C" void limine_main();
extern "C" void gloxor_main();

[[gnu::used,
    gnu::section(
        ".limine_requests"
    )]] static uint64_t volatile limine_base_revision[]
    = LIMINE_BASE_REVISION(6);

[[gnu::used,
    gnu::section(
        ".limine_requests_start"
    )]] static std::uint64_t volatile limine_requests_start_marker[]
    = LIMINE_REQUESTS_START_MARKER;

[[gnu::used,
    gnu::section(
        ".limine_requests_end"
    )]] static std::uint64_t volatile limine_requests_end_marker[]
    = LIMINE_REQUESTS_END_MARKER;

[[gnu::used,
    gnu::section(
        ".limine_requests"
    )]] limine_framebuffer_request volatile framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0,
    .response = nullptr,
};

[[gnu::used,
    gnu::section(".limine_requests")]] limine_rsdp_request volatile rsdp_request
    = {
          .id = LIMINE_RSDP_REQUEST_ID,
          .revision = 0,
          .response = nullptr,
      };

[[gnu::used,
    gnu::section(
        ".limine_requests"
    )]] limine_memmap_request volatile memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0,
    .response = nullptr,
};

[[gnu::used,
    gnu::section(
        ".limine_requests"
    )]] limine_executable_address_request volatile exec_address_request = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
    .revision = 0,
    .response = nullptr,
};

[[gnu::used,
    gnu::section(
        ".limine_requests"
    )]] limine_stack_size_request volatile stack_size_request = {
    .id = LIMINE_STACK_SIZE_REQUEST_ID,
    .revision = 0,
    .response = nullptr,
    .stack_size = 8192,
};

[[gnu::used, gnu::section(".limine_requests")]]
limine_mp_request mp_request = {
    .id = LIMINE_MP_REQUEST_ID,
    .revision = 0,
    .response = nullptr,
    .flags = 0,
};

inline void initialize_pmm(limine_memmap_response* m)
{
    auto const* m_map = m->entries;
    auto const entry_count = m->entry_count;
    for (size_t cur_index = 0; cur_index != entry_count; ++cur_index) {
        // for now reclaiming bootloader memory is too big of a risk as it can
        // corrupt page tables once memory manager can handle it, do it
        if (auto m_temp = m_map[cur_index];
            m_temp->type == LIMINE_MEMMAP_USABLE) {
            gx::boot_add_chunk(
                reinterpret_cast<void*>(m_temp->base + arch::PHYSICAL_MEM_BASE),
                m_temp->length
            );
        }
    }
}

inline gx::boot_info::mem_types convert_mem_types(u32 type)
{
    using mtype = gx::boot_info::mem_types;
    switch (type) {
    case LIMINE_MEMMAP_USABLE:
        return mtype::USABLE;
    case LIMINE_MEMMAP_RESERVED:
        return mtype::RESERVED;
    case LIMINE_MEMMAP_ACPI_NVS:
        return mtype::ACPI_NVS;
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
        return mtype::ACPI_RECLAIM;
    case LIMINE_MEMMAP_BAD_MEMORY:
        return mtype::BAD_MEM;
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
        return mtype::RECLAIMABLE;
    case LIMINE_MEMMAP_FRAMEBUFFER:
        return mtype::FRAMEBUFFER;
    case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
        return mtype::KERNEL;
    case LIMINE_MEMMAP_RESERVED_MAPPED:
        return mtype::RESERVED;
    default:
        GLOX_UNREACHABLE();
    }
    GLOX_UNREACHABLE();
}

inline void setup_kernelmemmap(limine_memmap_response* m)
{
    auto const* mmap = m->entries;
    auto const entry_count = m->entry_count;
    auto* memmap = (gx::boot_info::memory_map*)gx::early_pmm_allocator::alloc(
        sizeof(gx::boot_info::memory_map) * entry_count
    );
    glox::uninit_def_construct(memmap, memmap + entry_count);

    for (size_t i = 0; i != entry_count; ++i) {
        auto m_temp = mmap[i];
        memmap[i] = {
            .base = m_temp->base,
            .length = m_temp->length,
            .type = convert_mem_types(m_temp->type),
        };
    }
    gx::machine_info.mmap_entries
        = glox::span<gx::boot_info::memory_map>(memmap, memmap + entry_count);
}

void ap_entry(limine_mp_info* mp)
{
    auto i = mp->extra_argument;
    arch::init_cpu_ap(i);
    gx::machine_info.cpu_info.online_cpus.fetch_add(
        1, std::memory_order_release
    );

    while (1) {
        gx::println("[ap] yield");
        arch::halt();
    }
}

void init_smp_limine(limine_mp_response* mp)
{
    if (mp == nullptr) {
        gx::println("[limine] mp is null");
        return;
    }

    auto& cpu_info = gx::machine_info.cpu_info;
    gx::machine_info.cpu_info.count = mp->cpu_count;
    gx::machine_info.cpu_info.arch_cpu_info.bspLapic = mp->bsp_lapic_id;
    gx::machine_info.cpu_info.arch_cpu_info.payload = mp;
    gx::println("[limine] % cpus found", cpu_info.count);
}

namespace arch {
extern "C++" void init_smp()
{
    auto cpu_count = gx::machine_info.cpu_info.count;
    auto mp
        = (limine_mp_response*)gx::machine_info.cpu_info.arch_cpu_info.payload;
    auto const bsp_lapic = gx::machine_info.cpu_info.arch_cpu_info.bspLapic;

    u32 slot = 1;
    for (u32 i = 0; i != cpu_count; ++i) {
        auto* cpu = mp->cpus[i];
        if (cpu->lapic_id == bsp_lapic) {
            gx::machine_info.cpu_info.online_cpus.fetch_add(
                1, std::memory_order_release
            );
            continue;
        }

        cpu->extra_argument = slot++;
        __atomic_store_n(&cpu->goto_address, &ap_entry, __ATOMIC_RELEASE);
    }

    while (gx::machine_info.cpu_info.online_cpus.load(std::memory_order_acquire)
           < cpu_count) {
        arch::spinloop_hint();
    }

    gx::println("[limine] % CPUs online", cpu_count);
}
} // namespace arch

void limine_main()
{
    if (auto resp = memmap_request.response; resp != nullptr) {
        initialize_pmm(resp);
        setup_kernelmemmap(resp);
    }

    if (rsdp_request.response != nullptr)
        arch::arch_info.acpi_rsdp = (vaddr)rsdp_request.response->address;

    if (framebuffer_request.response != nullptr) {
        if (framebuffer_request.response->framebuffer_count >= 1) {
            auto fb = framebuffer_request.response->framebuffers[0];
            gx::machine_info.fb_info_entry.begin = (vaddr)fb->address;
            gx::machine_info.fb_info_entry.end
                = (uintptr_t)fb->address + fb->pitch * fb->height;
            gx::machine_info.fb_info_entry.pitch = fb->pitch;
            gx::machine_info.fb_info_entry.height = fb->height;
            gx::machine_info.fb_info_entry.width = fb->width;
            gx::machine_info.fb_info_entry.red_mask_size = fb->red_mask_size;
            gx::machine_info.fb_info_entry.red_mask_shift = fb->red_mask_shift;
            gx::machine_info.fb_info_entry.green_mask_size
                = fb->green_mask_size;
            gx::machine_info.fb_info_entry.green_mask_shift
                = fb->green_mask_shift;
            gx::machine_info.fb_info_entry.blue_mask_size = fb->blue_mask_size;
            gx::machine_info.fb_info_entry.blue_mask_shift
                = fb->blue_mask_shift;
        }
    }

    if (auto resp = exec_address_request.response; resp != nullptr) {
        arch::kernel_phys_offset = resp->physical_base;
        arch::kernel_virt_offset = resp->virtual_base;
        arch::kernel_mapping_offset
            = arch::kernel_phys_offset - arch::kernel_virt_offset;
    }

    init_smp_limine(mp_request.response);

    gx::machine_info.kernel_code = { kernelFileBegin, kernelFileEnd };
    auto stack = (uintptr_t)gx::page_alloc(2);
    gx::machine_info.main_stack_size = 4096 * 2;
    gx::machine_info.main_stack = stack + 4096 * 2;

    arch::run_on_stack(gx::machine_info.main_stack, gloxor_main);
}
