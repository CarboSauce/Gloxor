export module gloxor.mutex;
import glox;
import arch.irq;

export namespace gx {
class irq_disabler
{
    arch::irq_t irq_ctx;

public:
    irq_disabler() = default;
    void lock();
    void unlock();
    irq_disabler(irq_disabler const&) = delete;
    irq_disabler& operator=(irq_disabler const&) = delete;
};

class irq_scope_lock
{
    gx::irq_disabler l;
    glox::scoped_lock<irq_disabler> m { l };
};

class irq_spin_lock
{
    gx::irq_disabler l;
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

class irq_fair_spin_lock
{
    gx::irq_disabler l;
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
