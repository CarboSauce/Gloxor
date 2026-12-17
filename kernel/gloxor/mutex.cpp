module gloxor.mutex;
import arch.irq;

namespace gx {
void irq_disabler::lock()
{
    irq_ctx = arch::save_irq();
    arch::stop_irq();
}

void irq_disabler::unlock()
{
    arch::restore_irq(irq_ctx);
}
} // namespace gx
