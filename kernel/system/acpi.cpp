import gloxor.memory;
import std;
import glox;
import arch;

#include "uacpi/kernel_api.h"
import gloxor.kinfo;
import gloxor.system.logging;

extern "C"
{
uacpi_status uacpi_kernel_get_rsdp(uacpi_phys_addr* out_rsdp_address)
{
    *out_rsdp_address = arch::to_phys(arch::arch_info.acpi_rsdp);
    return UACPI_STATUS_OK;
}

void uacpi_kernel_log(uacpi_log_level lvl, char const* msg)
{
    gx::log_level klvl = lvl == UACPI_LOG_DEBUG ? gx::log_level::DEBUG
                       : lvl == UACPI_LOG_ERROR ? gx::log_level::FATAL
                       : lvl == UACPI_LOG_INFO  ? gx::log_level::TRACE
                       : lvl == UACPI_LOG_TRACE ? gx::log_level::TRACE
                                                : gx::log_level::TRACE;
    gx::log(klvl, "%", msg);
}

void* uacpi_kernel_map(uacpi_phys_addr phys, [[maybe_unused]] uacpi_size length)
{
    return (void*)arch::to_virt(phys);
}
void uacpi_kernel_unmap(
    [[maybe_unused]] void* phys,
    [[maybe_unused]] uacpi_size length
)
{
    // empty
}
}
