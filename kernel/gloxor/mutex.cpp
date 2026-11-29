module gloxor.mutex;
import arch.irq;

namespace gx {
void IrqDisabler::lock()
{
    irqCtx = arch::save_irq();
    arch::stop_irq();
}

void IrqDisabler::unlock()
{
    arch::restore_irq(irqCtx);
}
} // namespace gx
