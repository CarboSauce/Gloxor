export module arch.sched;
import std.compat;

namespace arch {

extern "C" [[gnu::naked]]
void trampoline()
{
    asm volatile( //
        "movq %r13, %rdi\n"
        "iretq\n"
    );
}

export void* setup_stack(void* stack_top, void (*fn)(void*), void* arg)
{
    void* sp = stack_top;
    uint64_t cs, ss;
    asm volatile("mov %%cs, %0; mov %%ss, %1" : "=r"(cs), "=r"(ss));

    asm volatile(
        // Align stack_top down to 16 bytes
        "andq $-16, %[sp]\n"

        // Return address for fn (keeps RSP at 16n + 8 on fn entry and catches
        // return)
        // "movq %[exit],   -8(%[sp])\n"

        // Forged hardware IRETQ frame (40 bytes)
        "movq %[ss],    -16(%[sp])\n" // SS
        "leaq -8(%[sp]), %%rax\n"
        "movq %%rax,    -24(%[sp])\n" // RSP -> points to gx_thread_exit
        "movq $0x202,   -32(%[sp])\n" // RFLAGS (IF = 1, reserved bit 1 = 1)
        "movq %[cs],    -40(%[sp])\n" // CS
        "movq %[fn],    -48(%[sp])\n" // RIP

        // Forged switch_task() frame (56 bytes)
        "movq %[tramp], -56(%[sp])\n" // Return address popped by switch_task's
                                      // `ret`
        "movq $0,       -64(%[sp])\n" // rbp
        "movq $0,       -72(%[sp])\n" // rbx
        "movq $0,       -80(%[sp])\n" // r12
        "movq %[arg],   -88(%[sp])\n" // r13
        "movq $0,       -96(%[sp])\n" // r14
        "movq $0,      -104(%[sp])\n" // r15

        "subq $104, %[sp]\n" // Advance sp to bottom of forged frame
        : [sp] "+&r"(sp)
        : [fn] "r"(fn),
        [arg] "r"(arg),
        [tramp] "r"(trampoline),
        // [exit] "r"(gx_thread_exit),
        [cs] "r"(cs),
        [ss] "r"(ss)
        : "rax", "memory"
    );
    return sp;
}

export [[gnu::naked]]
void switch_task(void** from, void** to)
{
    asm volatile(
        // Save callee-saved registers onto the current stack
        "pushq %%rbp\n"
        "pushq %%rbx\n"
        "pushq %%r12\n"
        "pushq %%r13\n"
        "pushq %%r14\n"
        "pushq %%r15\n"

        "movq %%rsp, (%%rdi)\n"
        "movq (%%rsi), %%rsp\n"

        "popq %%r15\n"
        "popq %%r14\n"
        "popq %%r13\n"
        "popq %%r12\n"
        "popq %%rbx\n"
        "popq %%rbp\n"

        "ret\n" ::
            : "memory"
    );
}

export inline void run_on_stack(uintptr_t stack, void (*fn)(void*), void* arg)
{
    register uintptr_t rg asm("rdi") = (uintptr_t)arg;
    asm volatile(
        //
        "mov %0, %%rsp\n"
        "call *%1\n"
        "ud2"
        :
        : "r"(stack), "r"(fn), "r"(rg)
        : "memory"
    );
}
export inline void run_on_stack(uintptr_t stack, void (*fn)())
{
    asm volatile(
        //
        "mov %0, %%rsp\n"
        "call *%1\n"
        "ud2"
        :
        : "r"(stack), "r"(fn)
        : "memory"
    );
}
} // namespace arch
