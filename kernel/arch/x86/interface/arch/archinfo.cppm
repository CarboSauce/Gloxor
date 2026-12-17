export module arch.archinfo;
import gloxor.types;

export namespace arch {
struct kinfo
{
    vaddr acpi_rsdp;
};
inline arch::kinfo arch_info; // meant to be used by arch specific code
} // namespace arch
