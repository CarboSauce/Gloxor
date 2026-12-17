import gloxor.memory;
import std;
import glox;
import arch;

#include "uacpi/kernel_api.h"
import gloxor.kinfo;

extern "C"
{
uacpi_status uacpi_kernel_get_rsdp(uacpi_phys_addr* out_rsdp_address)
{
    *out_rsdp_address = arch::arch_info.acpi_rsdp;
    return UACPI_STATUS_OK;
}
}
