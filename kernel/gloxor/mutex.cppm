export module gloxor.mutex;
import glox;
import arch.irq;

export namespace gx {
class IrqDisabler
{
    arch::irqT irqCtx;

public:
    IrqDisabler() = default;
    void lock();
    void unlock();
    IrqDisabler(IrqDisabler const&) = delete;
    IrqDisabler& operator=(IrqDisabler const&) = delete;
};

class IrqScopeLock
{
    gx::IrqDisabler l;
    glox::scoped_lock<IrqDisabler> m { l };
};

class IrqSpinLock
{
    gx::IrqDisabler l;
    glox::spinlock s;

public:
    void lock()
    {
        l.lock();
        s.lock();
    }

    void unlock()
    {
        s.unlock();
        l.unlock();
    }
};

class IrqFairSpinLock
{
    gx::IrqDisabler l;
    glox::fair_spinlock s;

public:
    void lock()
    {
        l.lock();
        s.lock();
    }

    void unlock()
    {
        s.unlock();
        l.unlock();
    }
};
}; // namespace gx
