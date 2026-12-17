module;
#include "flanterm_backends/fb.h"
module gloxor.system.terminal;
import gloxor.graphics;
import gloxor.types;
import gloxor.memory;
import std.compat;
import glox;

using namespace gx;

namespace gx {
extern "C++" u8 const FONT_BITMAP[];
}

namespace gx::term {
static flanterm_context* flanterm_context = nullptr;
glox::span<u8> get_used_memory_range()
{
    return {
        (u8*)machine_info.fb_info_entry.begin,
        (u8*)machine_info.fb_info_entry.end,
    };
}

void init_term(gx::boot_info::fb_info const& fb)
{
    flanterm_context = flanterm_fb_init(
        NULL, //[](size_t s) { return gx::boot_alloc(s); },
        NULL, //[](void* p, size_t s) { return gx::boot_dealloc(p, s); },
        (uint32_t*)fb.begin,
        fb.width,
        fb.height,
        fb.pitch,
        fb.red_mask_size,
        fb.red_mask_shift,
        fb.green_mask_size,
        fb.green_mask_shift,
        fb.blue_mask_size,
        fb.blue_mask_shift,
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
        NULL,
        (void*)&FONT_BITMAP,
        8,
        16,
        1,
        0,
        0,
        0,
        0
    );
}
void write_str(char const* str, size_t size)
{
    if (flanterm_context != nullptr)
        flanterm_write(flanterm_context, str, size);
}
void write_str(std::string_view str)
{
    if (flanterm_context != nullptr)
        flanterm_write(flanterm_context, str.data(), str.length());
}
void clear_screen(color_t)
{
    if (flanterm_context != nullptr)
        flanterm_write(flanterm_context, "\e[2J", 4);
}
} // namespace gx::term
