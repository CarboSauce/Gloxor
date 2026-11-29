export module gloxor.sched.scheduler;
import gloxor.sched.thread;
import arch;
import std;
import glox;
import gloxor.mutex;
import gloxor.lib.stack;
import gloxor.kinfo;
import gloxor.types;
import gloxor.system.logging;

export namespace gx {

class Scheduler
{
    glox::deque<Thread*> ready_queue;
    Thread* current = nullptr;

    gx::IrqSpinLock lock;
    u32 quantum_ticks = 5; // Switch every 5 ticks (50ms at 100Hz)
    u32 ticks_remaining = 5;
    std::atomic<u32> preempt_disable_count { 0 };

    void schedule_locked(bool from_preempt)
    {
        if (ready_queue.empty() || current == nullptr)
            return;

        Thread* prev = current;
        ready_queue.push_back(prev);

        Thread* next = ready_queue.front();
        ready_queue.pop_front();

        current = next;
        ticks_remaining = quantum_ticks;

        if (prev != next) {
            // Note: Interrupts are STILL disabled here because `lock` is held!
            // We manually unlock the spinlock data without restoring IF yet,
            // switch stacks, and restore IF afterward.
            lock.unlock();
            arch::switch_task(&prev->saved_sp(), &next->saved_sp());
            lock.lock();
        }
    }

public:
    void set_current(Thread* t)
    {
        current = t;
    }
    void create_thread(glox::string name, gx::thread_func work, void* arg)
    {
        auto thread = new Thread(std::move(name), work, arg);

        glox::unique_lock guard { lock };
        ready_queue.push_back(thread);
    }

    void create_thread(glox::string name, StackBox box)
    {
        auto thread = new Thread(std::move(name), std::move(box));

        glox::unique_lock guard { lock };
        ready_queue.push_back(thread);
    }

    void add_thread(Thread* thread)
    {
        glox::unique_lock guard { lock };
        ready_queue.push_back(thread);
    }

    void preempt_disable()
    {
        preempt_disable_count.fetch_add(1, std::memory_order_acquire);
    }
    void preempt_enable()
    {
        preempt_disable_count.fetch_sub(1, std::memory_order_release);
    }

    Thread* current_thread()
    {
        return current;
    }

    void yield()
    {
        glox::unique_lock guard { lock };
        schedule_locked(false);
    }

    void preempt_tick()
    {
        // 1. Do not preempt if current thread holds a lock / critical section
        if (preempt_disable_count.load(std::memory_order_relaxed) > 0)
            return;

        lock.lock();

        if (current == nullptr || ready_queue.empty()) {
            post_switch_cleanup();
            return;
        }

        // 2. Count down the current thread's time slice
        if (ticks_remaining > 0)
            ticks_remaining--;

        if (ticks_remaining == 0) {
            schedule_locked(true);
        }

        post_switch_cleanup();
    }

    void post_switch_cleanup()
    {
        lock.unlock();
    }
};

DEFINE_PERCPU inline arch::PerCpu<Scheduler> localSched;

// needs to be callable from assembly
extern "C" void gx_sched_post_switch_cleanup()
{
    gx::localSched->post_switch_cleanup();
}

Thread* current_thread()
{
    return localSched->current_thread();
}

void init_sched()
{
    auto t = new Thread(
        "boot",
        StackBox {
            (void*)gx::machineInfo.mainStack,
            (void*)gx::machineInfo.mainStack,
        }
    );

    localSched->set_current(t);
}

} // namespace gx
