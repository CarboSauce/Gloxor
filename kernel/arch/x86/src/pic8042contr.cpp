module arch_asm.pic8042contr;
import gloxor.system;
import arch_asm.asmstubs;
import arch_asm.msr;
import gloxor.initgraph;

using namespace gx;
// everything is masked on startup
static gx::pic_context pic_ctx { 0xFF, 0xFF };

namespace gx::pic {
void send_eoi_slave()
{
    x86::outb(PIC2_COMMAND, PIC_EOI);
}
void send_eoi_master()
{
    x86::outb(PIC1_COMMAND, PIC_EOI);
}

void remap(u8 offset1, u8 offset2)
{
    unsigned char a1, a2;

    a1 = x86::inb(PIC1_DATA); // save masks
    a2 = x86::inb(PIC2_DATA);

    x86::outb(PIC1_COMMAND, ICW1_INIT | ICW1_ICW4); // starts the initialization
                                                    // sequence (in cascade
                                                    // mode)
    x86::io_wait();
    x86::outb(PIC2_COMMAND, ICW1_INIT | ICW1_ICW4);
    x86::io_wait();
    x86::outb(PIC1_DATA, offset1); // ICW2: Master PIC vector offset
    x86::io_wait();
    x86::outb(PIC2_DATA, offset2); // ICW2: Slave PIC vector offset
    x86::io_wait();
    x86::outb(PIC1_DATA, 4); // ICW3: tell Master PIC that there is a slave PIC
                             // at IRQ2 (0000 0100)
    x86::io_wait();
    x86::outb(PIC2_DATA, 2); // ICW3: tell Slave PIC its cascade identity (0000
                             // 0010)
    x86::io_wait();

    x86::outb(PIC1_DATA, ICW4_8086);
    x86::io_wait();
    x86::outb(PIC2_DATA, ICW4_8086);
    x86::io_wait();
    x86::outb(PIC1_DATA, a1); // restore saved masks.
    x86::outb(PIC2_DATA, a2);
}

void unmask_master_irq(u8 irq)
{
    pic_ctx.masterMask &= ~(1u << irq);
    x86::outb(PIC1_DATA, pic_ctx.masterMask);
}

void mask_master_irq(u8 irq)
{
    pic_ctx.masterMask |= (1u << irq);
    x86::outb(PIC1_DATA, pic_ctx.masterMask);
}

void unmask_slave_irq(u8 irq)
{
    pic_ctx.slaveMask &= ~(1u << irq);
    x86::outb(PIC2_DATA, pic_ctx.slaveMask);
}

void mask_slave_irq(u8 irq)
{
    pic_ctx.slaveMask |= (1u << irq);
    x86::outb(PIC2_DATA, pic_ctx.slaveMask);
}
} // namespace gx::pic

static void init_pic()
{
    // In init_pic(), right after remapping and masking the 8259 PIC:
    u64 apic_base = arch::msr::rdmsr(0x1B);
    apic_base &= ~(1ULL << 11); // Clear bit 11 (APIC Global Enable)
    arch::msr::wrmsr(
        0x1B, static_cast<u32>(apic_base), static_cast<u32>(apic_base >> 32)
    );

    gx::pic::remap(0x20, 0x28);
    gx::log_debug("Initializing PIC\r\n");
    // Mask all devices
    x86::outb(PIC1_DATA, 0xFF);
    x86::outb(PIC2_DATA, 0xFF);
}

namespace gx {
glox::initgraph::stage* pic_init_stage()
{
    static glox::initgraph::stage st {
        &gx::pre_sched_init,
        "pic8042_controller.init",
    };

    return &st;
}
} // namespace gx

glox::initgraph::task pic8042_task {
    &gx::pre_sched_init,
    "pic8042_controller",
    glox::initgraph::entail { pic_init_stage() },
    init_pic,
};
