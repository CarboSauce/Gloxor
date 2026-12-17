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

class wait_queue
{
    gx::irq_spin_lock lock;
    glox::intrusive_list<thread, &thread::wait_node> waiters;

public:
    wait_queue() = default;
    wait_queue(wait_queue const&) = delete;
    wait_queue& operator=(wait_queue const&) = delete;

    bool empty()
    {
        glox::unique_lock guard { lock };
        return waiters.is_empty();
    }

    // Wake the oldest waiter (FIFO)
    bool wake_one()
    {
        thread* target = nullptr;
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
        glox::intrusive_list<thread, &thread::wait_node> to_wake;
        {
            glox::unique_lock guard { lock };
            to_wake = std::move(waiters);
        }

        usize woken = 0;
        while (not to_wake.is_empty()) {
            thread* t = &to_wake.front();
            to_wake.erase(t);
            if (gx::wake_up(t))
                ++woken;
        }
        return woken;
    }

    // Sleeps until pred() returns true, immune to lost wakeups
    template <typename Predicate>
    void wait_until(
        Predicate&& pred,
        thread_state sleep_state = thread_state::UNINTERRUPTIBLE
    )
    {
        thread* self = gx::current_thread();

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

            gx::local_sched->schedule();

            {
                glox::unique_lock guard { lock };
                if (self->wait_node.next != &self->wait_node) {
                    waiters.erase(self);
                }
            }
            self->set_state(thread_state::RUNNING);
        }
    }
};

} // namespace gx
