export module arch.cpu;
import gloxor.types;

export namespace arch {

inline void spinloop_hint()
{
    asm("pause");
}

inline void halt()
{
    asm("hlt");
}

void init_cpu();
extern "C++" void init_smp();
void init_cpu_ap(u32 index);

struct cpu_info
{
    u64 bspLapic;
    void* payload;
};

[[noreturn]] inline void halt_forever()
{
    while (1) {
        asm("cli;hlt");
    }
}

enum class feature_bit
{
    AVX,
    XSAVE,
};
constexpr feature_bit operator|(feature_bit l, feature_bit r)
{
    return feature_bit(static_cast<u64>(l) | static_cast<u64>(r));
}

bool is_feature_supported(feature_bit);
} // namespace arch
