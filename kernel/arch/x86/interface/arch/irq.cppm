export module arch.irq;
import gloxor.types;

export namespace arch {

using irq_t = u64;

inline irq_t save_irq()
{
    irq_t flags;
    asm volatile("pushf;pop %0" : "=rm"(flags) : : "memory");
    return flags;
}

inline void restore_irq(irq_t flags)
{
    asm("push %0;popf" : : "rm"(flags) : "memory", "cc");
}
inline void stop_irq()
{
    asm volatile("cli" ::: "memory");
}

inline void start_irq()
{
    asm volatile("sti" ::: "memory");
}
} // namespace arch
