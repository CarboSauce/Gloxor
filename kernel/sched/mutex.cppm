export module gloxor.sched.mutex;
import gloxor.sched.thread;
import gloxor.sched.scheduler;
import arch;
import arch.irq;
import std;
import glox;
import gloxor.mutex;
import gloxor.lib.stack;
import gloxor.kinfo;
import gloxor.types;
import gloxor.system.logging;

export namespace gx {
class Mutex
{
    gx::IrqSpinLock lock_;
    Thread* owner = nullptr;
    glox::intrusive_list<Thread, &Thread::wait_node> waiters;

public:
    void lock()
    {
        Thread* self = gx::current_thread();

        for (;;) {
            {
                glox::unique_lock guard { lock_ };
                if (owner == nullptr) {
                    owner = self;
                    return;
                }

                self->set_state(ThreadState::Uninterruptible);
                waiters.push_back(self);
            }

            gx::localSched->schedule();
        }
    }

    void unlock()
    {
        Thread* nextWaiter = nullptr;
        {
            glox::unique_lock guard { lock_ };
            owner = nullptr;
            if (!waiters.is_empty()) {
                nextWaiter = &waiters.front();
                waiters.erase(nextWaiter);
            }
        }

        if (nextWaiter != nullptr) {
            gx::wake_up(nextWaiter);
        }
    }
};
} // namespace gx
