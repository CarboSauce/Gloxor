export module gloxor.sched.wait_queue;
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

class WaitQueue
{
    gx::IrqSpinLock lock;
    glox::intrusive_list<Thread, &Thread::wait_node> waiters;

public:
    WaitQueue() = default;
    WaitQueue(WaitQueue const&) = delete;
    WaitQueue& operator=(WaitQueue const&) = delete;

    bool empty()
    {
        glox::unique_lock guard { lock };
        return waiters.is_empty();
    }

    // Wake the oldest waiter (FIFO)
    bool wake_one()
    {
        Thread* target = nullptr;
        {
            glox::unique_lock guard { lock };
            if (waiters.is_empty())
                return false;

            target = &waiters.front();
            waiters.erase(target);
        }

        return gx::wake_up(target);
    }

    // Wake every thread waiting on this queue
    usize wake_all()
    {
        // Splice all waiters out under lock so wake_up() runs outside
        // WaitQueue::lock
        glox::intrusive_list<Thread, &Thread::wait_node> toWake;
        {
            glox::unique_lock guard { lock };
            toWake = std::move(waiters);
        }

        usize woken = 0;
        while (!toWake.is_empty()) {
            Thread* t = &toWake.front();
            toWake.erase(t);
            if (gx::wake_up(t))
                ++woken;
        }
        return woken;
    }

    // Sleeps until pred() returns true, immune to lost wakeups
    template <typename Predicate>
    void wait_until(
        Predicate&& pred,
        ThreadState sleep_state = ThreadState::Uninterruptible
    )
    {
        Thread* self = gx::current_thread();

        for (;;) {
            if (pred())
                return;

            {
                glox::unique_lock guard { lock };
                if (pred())
                    return;

                self->set_state(sleep_state);
                waiters.push_back(self);
            }

            gx::localSched->schedule();

            {
                glox::unique_lock guard { lock };
                if (self->wait_node.next != &self->wait_node) {
                    waiters.erase(self);
                }
            }
            self->set_state(ThreadState::Running);
        }
    }
};

} // namespace gx
