export module arch_asm.pit8042;
import gloxor.types;

export namespace gx::pit {
// 100 Hz
constexpr u16 TIMER_FREQ = 11932;
constexpr u64 BASE_FREQ = 1193182;
void set_divisor(u16 divisor);
} // namespace gx::pit
