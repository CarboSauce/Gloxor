module arch.cpu;
import gloxor.system;
import gloxor.memory;
import arch;
import arch.percpu;
import arch_asm;
import gloxor.types;
import std.compat;
import arch_asm.msr;
import glox;
import gloxor.kinfo;
import gloxor.kinfo;
import gloxor.sched.scheduler;

#include "cpuid.h"
#include "gloxor/test.hpp"

using namespace arch;
using namespace gx;
using namespace arch::vmem;

DEFINE_PERCPU PerCpu<glox::array<gdt, 3>> code_data = {
    .val = { .data {
        { },
        {
            0x0000, // limit
            0x0000, // base
            0x00, // base
            0b10011010, // flags
            0b00100000, // gran
            0x00, // base
        },
        {
            0x0000, // limit
            0x0000, // base
            0x00, // base
            0b10010010, // flags
            0b00000000, // gran
            0x00, // base
        },
    } },
};

glox::array<idt, 256> idt_list { };
DEFINE_PERCPU PerCpu<u64> cpu_features;

extern "C" void int_handle(
    arch::interrupt_regs* regs,
    u64 intNumber,
    u64 errorCode
)
{
    switch (intNumber) {
    case 0: // Divide by zero
        gx::log_fatal("You Fool Divided By Zero!\r\n");
        gx::kernel_panic();
        break;

    case 1: // Debug
        gx::println("Debug handler, RIP: %", (void*)regs->rip);
        break;

    case 2: // NMI
        gx::log_fatal("Non Maskable Interrupt!\r\n");
        gx::kernel_panic();
        break;

    case 6: // Invalid opcode
        gx::log_fatal("Illegal opcode! RIP = %\r\n", (void*)regs->rip);
        arch::halt_forever();
        break;

    case 8: // Double fault
        gx::log_fatal("Double fault!\r\n");
        gx::kernel_panic();
        break;

    case 13: // General protection fault
        gx::log_fatal(
            "General Protection Fault!\r\n"
            "RIP = %\r\n"
            "Error code = %\r\n",
            (void*)regs->rip,
            errorCode
        );
        gx::kernel_panic();
        break;

    case 14: // Page fault
    {
        void* error_address = (void*)x86::read_cr2();

        gx::log_fatal(
            "Page Fault!\r\n"
            "RIP = %\r\n"
            "Address = %\r\n"
            "Error code = %\r\n",
            (void*)regs->rip,
            error_address,
            errorCode
        );

        if ((uintptr_t)error_address < 0x1000) {
            gx::log_fatal("Null pointer access!\r\n");
        }

        gx::kernel_panic();
        break;
    }

    default:
        auto irq = gx::irq::handler_at(intNumber);
        if (irq) {
            irq.val().handler();
        } else {
            gx::log_fatal(
                "Unhandled interrupt % at RIP = %\r\n"
                "Error code = %\r\n",
                intNumber,
                (void*)regs->rip,
                errorCode
            );
            gx::kernel_panic();
        }
        break;
    }
}

inline void init_gdt();
inline void init_idt();
inline void register_idt();
inline void init_cpu_extensions();

namespace arch {

bool is_feature_supported(feature_bit features)
{
    return *cpu_features & static_cast<u64>(features);
}

inline bool setup_pat()
{
    auto info = x86::cpuid(1);
    if (not(info.edx & (1 << 16)))
        return false;
    // WC UC WT WB the CPU default
    gx::log_debug("Current ia32PAT is: %\r\n", (void*)rdmsr(msr::IA32_PAT));
    u32 patlow = 0x01000406;
    // UC UC- WP WC
    u32 pathigh = 0x00070105;
    wrmsr(msr::IA32_PAT, patlow, pathigh);
    return true;
}
void init_cpu_ap(u32 index)
{
    auto s = arch::percpu_area_size();
    auto buf = gx::machine_info.cpu_info.per_cpu_vars[index];
    init_percpu(buf, s);
    init_gdt();
    init_idt();
    init_cpu_extensions();
    setup_pat();
    k_addr_space.make_current();
    gx::init_sched();
}
void init_cpu()
{
    auto s = arch::percpu_area_size();
    auto const core_count = gx::machine_info.cpu_info.count;
    auto const buf = (void**)gx::boot_alloc(sizeof(void*) * core_count);
    gx::machine_info.cpu_info.per_cpu_vars = { buf, core_count };
    for (auto i = 0uz; i != core_count; ++i) {
        gx::machine_info.cpu_info.per_cpu_vars[i] = gx::boot_alloc(s);
    }
    arch::init_percpu(gx::machine_info.cpu_info.per_cpu_vars[0], s);
    init_gdt();
    register_idt();
    init_idt();
    init_cpu_extensions();
    if (setup_pat())
        gx::log_debug("PAT supported on boot cpu\r\n");

    gx::log_debug("Cpu features: %\r\n", (int)*cpu_features);
}

} // namespace arch

inline void init_gdt()
{
    stop_irq();

    gdt_pointer gdt_ptr = { sizeof(code_data) - 1, code_data->data };

    load_gdt(gdt_ptr);
    // Perform long jump after loading gdt to flush instruction cache
    // x86_64 doesnt support immediate long jump, so we have to do "magic"
    // Its really ugly but tldr; it loads long pointer on stack and iretqs
    asm volatile("pushq %%rbp\r\n"
                 "movq %%rsp, %%rbp\r\n"
                 "push %0\r\n"
                 "pushq %%rbp\r\n"
                 "pushfq\r\n"
                 "push %1\r\n"
#if (__PIE__ > 0) || (__PIC__ > 0)
                 "leaq 1f(%%rip), %%rax\r\n" // 0x3 is the size of pushq and
                                             // iretq
                 "pushq %%rax\r\n"
#else
                 "pushq $1f\r\n"
#endif
                 "iretq\r\n"
                 "1:\r\n"
                 "pop %%rbp\r\n"
                 "mov %0,%%ds; mov %0,%%es; mov %0,%%ss;"
        :
        : "r"((uint64_t)(0x10) /* ds */), "r"((uint64_t)0x8 /* cs */)
        : "memory", "%rax");
}

extern "C" u64 int_vector[256];
inline void register_idt()
{
    for (u64 i = 0; i < 256; ++i) {
        idt_list[i].register_handler(int_vector[i], 0x8, 0, IDT_INTERRUPTGATE);
    }
}
inline void init_idt()
{
    idt_pointer idt_ptr = { sizeof(idt_list) - 1, idt_list.data };
    load_idt(idt_ptr);
}

inline void init_cpu_extensions()
{
    u32 eax, ebx, ecx, edx;
    __cpuid(0x1, eax, ebx, ecx, edx);
    bool is_os_xsave_enabled = 0;
    if (edx & (1 << 25)) {
        u64 control;
        control = x86::read_cr0();
        control &= ~(1 << 2);
        control |= 1 << 1;
        x86::write_cr0(control);
        control = x86::read_cr4();
        control |= (1 << 9 | 1 << 10);
        *cpu_features = *cpu_features | 1;
        if (ecx & (1 << 26)) {
            control |= 1 << 18;
            is_os_xsave_enabled = true;
        }
        x86::write_cr4(control);
    }

    if ((ecx & (1 << 28)) and is_os_xsave_enabled) {
        auto reg = x86::xgetbv(0);
        reg.eax |= 7;
        x86::xsetbv(0, reg.edx, reg.eax);
        *cpu_features = *cpu_features | (1 << 1);
    }
}

#ifdef TEST
static bool testing()
{
    u32 eax, ebx, ecx, edx;
    __cpuid(0x1, eax, ebx, ecx, edx);
    gx::log_trace("CPUID ECX = %\r\n", ecx);
    gx::log_trace("Is SSE supported? %\r\n", (edx & (1 << 25)) != 0);
    gx::log_trace("Is XSAVE supported? %\r\n", (ecx & (1 << 26)) != 0);
    gx::log_trace("Is OSXSAVE supported? %\r\n", (ecx & (1 << 27)) != 0);
    gx::log_trace("Is RDRAND supported? %\r\n", ((ecx >> 30) & 1));
    gx::log_trace("Is AVX supported? %\r\n", (ecx & (1 << 28)) != 0);
    return true;
}

REGISTER_TEST("Cpu flags", testing);
#endif
