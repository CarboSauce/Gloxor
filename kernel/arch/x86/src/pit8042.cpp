module arch_asm.pit8042;
import gloxor.system;
import arch_asm.asmstubs;
import arch_asm.idt;
import gloxor.initgraph;
import arch_asm.pic8042contr;
import std.compat;
import gloxor.sched.scheduler;

static u64 volatile tick = 0;
using namespace gx::pit;

namespace gx::pit {
/**
 * @brief Set the divisor of PIT
 * Make sure to stop IRQ
 * @param divisor
 */
void set_divisor(u16 divisor)
{
    x86::outb(0x40, divisor & 0xFF);
    x86::io_wait();
    x86::outb(0x40, divisor >> 8);
}
} // namespace gx::pit

static void timer_handler()
{
    tick += 1;
    gx::pic::send_eoi_master();
    gx::local_sched->preempt_tick();
    gx::local_sched->schedule();
}

static void init_timer()
{
    gx::log_debug("Mapping Timer handler\r\n");
    gx::irq::attach_handler("pit_timer", 0x20, timer_handler);
    // Make sure we get 1ms interrupts
    x86::outb(0x43, 0x36);
    gx::pit::set_divisor(gx::pit::TIMER_FREQ);
    // PIT is on line 0
    gx::pic::unmask_master_irq(0);
}

u64 get_ticks()
{
    return tick;
}

void sleep(u64 curTicks, u64 ms)
{
    while (tick < curTicks + ms * BASE_FREQ / (1000 * TIMER_FREQ))
        asm("hlt");
}

glox::initgraph::task pit_timer_task {
    &gx::pre_sched_init,
    "pit_timer",
    glox::initgraph::require {
        gx::pic_init_stage(),
    },
    init_timer,
};
