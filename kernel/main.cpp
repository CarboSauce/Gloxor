import std;
import glox;
import gloxor.initgraph;
import gloxor.system;
import gloxor.memory;
import gloxor.types;
import gloxor.kinfo;
import arch;
import arch_asm.msr;
import std.compat;

#include "cpuid.h"
#include "glox/assert.hpp"
#include "gloxor/test.hpp"
import gloxor.sched.scheduler;

using ctor_t = void (*)();
using namespace arch;
using namespace gx;
using namespace arch::vmem;
extern ctor_t _ctorArrayStart[];
extern ctor_t _ctorArrayEnd[];

void call_ctor_pointers(ctor_t* begin, ctor_t* end)
{
    for (auto it = begin; it != end; ++it) {
        (*it)();
    }
}

void call_global_ctors()
{
    gx::logln_debug("Global ctors :");
    call_ctor_pointers(_ctorArrayStart, _ctorArrayEnd);
}

inline void map_region(
    vaddr from,
    vaddr to,
    vaddr start,
    arch::vmem::page_privileges pp,
    arch::vmem::page_caching pc
)
{
    auto isalign = [](auto a, auto b) { return a % b == 0; };

    while (from < to) {
        if (to - from > 0x200'000 and isalign(from, 0x200'000)) {
            k_addr_space.map_huge(from, start, pp, pc);
            from += 0x200'000;
            start += 0x200'000;
        } else {
            k_addr_space.map(from, start, pp, pc);
            from += 0x1000;
            start += 0x1000;
        }
    }
}
inline void map_kernel()
{
    size_t size = (kernelFileEnd - kernelFileBegin);
    gx::logln_debug("kernelPhysOffset: %", kernel_phys_offset);
    for (size_t i = 0; i < size; i += PAGE_SIZE) {
        k_addr_space.map(
            (vaddr)kernelFileBegin + i,
            kernel_phys_offset + i,
            page_privileges::ALL,
            page_caching::WRITE_THROUGH
        );
    }
}
inline void identity_map()
{
    for (auto const& it : gx::machine_info.mmap_entries) {
        if (it.type == boot_info::mem_types::USABLE
            or it.type == boot_info::mem_types::RECLAIMABLE
            or it.type == boot_info::mem_types::KERNEL) {
            auto const from = it.base + PHYSICAL_MEM_BASE;
            auto const to = it.base;
            map_region(
                from,
                from + it.length,
                to,
                page_privileges::ALL,
                page_caching::WRITE_THROUGH
            );
        }
    }
}

void init_addr_space()
{
    gx::logln_debug("Remapping CR3 to %", &k_addr_space);
    identity_map();
    auto [fbeg, fend] = gx::term::get_used_memory_range();
    map_region(
        (vaddr)fbeg,
        (vaddr)fend,
        get_real_data_addr((vaddr)fbeg),
        page_privileges::READ_WRITE,
        page_caching::WRITE_COMBINE
    );
    map_kernel();
}

extern "C" void gloxor_main()
{
    call_global_ctors();
    (void)gx::pre_cpu_init.run();
    arch::init_cpu();
    for (auto const it : gx::machine_info.mmap_entries) {
        gx::println(
            "[mmap entries] (%x - %x) %",
            it.base,
            it.base + it.length,
            gx::memtype_to_str(it.type)
        );
    }
    (void)gx::post_cpu_init.run();
    gx::term::init_term(gx::machine_info.fb_info_entry);
    init_addr_space();
    k_addr_space.make_current();
    init_pfndb();
    gx::init_buddy();
    (void)gx::pre_sched_init.run();
    gx::init_sched();
    gx::println(
        "[cpu] per cpu vars % % %",
        &gx::machine_info,
        gx::machine_info.cpu_info.per_cpu_vars.begin(),
        gx::machine_info.cpu_info.per_cpu_vars.size()
    );
    arch::init_smp();
    (void)gx::post_sched_init.run();

#ifdef GLOXTESTING
    gx::ktest_context.run();
#endif

    gx::print("Initialization Completed.\r\n");
    start_irq();
    for (;;) {
        gx::println("[boot_thread] yield");
    }
}

#ifdef TEST
static bool gogole_test()
{
    u32 brand[12];
    __get_cpuid(0x80000002, brand + 0x0, brand + 0x1, brand + 0x2, brand + 0x3);
    __get_cpuid(0x80000003, brand + 0x4, brand + 0x5, brand + 0x6, brand + 0x7);
    __get_cpuid(0x80000004, brand + 0x8, brand + 0x9, brand + 0xa, brand + 0xb);
    gx::println("%", std::string_view { (char const*)brand, 12 });
    return true;
}

REGISTER_TEST("Stub", gogole_test);
#endif
