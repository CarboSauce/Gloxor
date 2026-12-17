export module arch_asm.e9;
import arch_asm.asmstubs;
import gloxor.mutex;
import glox;
import std.compat;

export {
inline void print_e9(char const* str)
{
    gx::irq_scope_lock _;
    while (char c = *str++) {
        x86::outb(0xE9, c);
    }
}

inline void print_e9(char const* str, size_t size)
{
    gx::irq_scope_lock _;
    for (size_t i = 0; i != size; ++i) {
        x86::outb(0xE9, str[i]);
    }
}
}
