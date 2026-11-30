export module gloxor.sched.scheduler;
import gloxor.sched.thread;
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

class Scheduler
{
    glox::deque<Thread*> ready_queue;
    Thread* current = nullptr;

    gx::IrqSpinLock lock;
    u32 quantum_ticks = 5; // Switch every 5 ticks (50ms at 100Hz)
    u32 ticks_remaining = 5;
    std::atomic<u32> preempt_disable_count { 0 };
    std::atomic<bool> need_resched { false };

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
        // Optional (like Linux): if (preempt_disable_count == 0 &&
        // need_resched) schedule();
    }

    Thread* current_thread()
    {
        return current;
    }

    // 1. Called inside timer_handler: ONLY updates counters and sets flag
    void preempt_tick()
    {
        if (current == nullptr || ready_queue.empty())
            return;

        if (ticks_remaining > 0)
            ticks_remaining--;

        if (ticks_remaining == 0)
            need_resched.store(true, std::memory_order_release);
    }

    // 2. Called at the very end of the IRQ stub (or directly by yield)
    void schedule()
    {
        Thread* prev = nullptr;
        Thread* next = nullptr;

        {
            glox::unique_lock guard { lock };
            need_resched.store(false, std::memory_order_relaxed);

            if (ready_queue.empty() || current == nullptr)
                return;

            prev = current;
            ready_queue.push_back(prev);

            next = ready_queue.front();
            ready_queue.pop_front();

            current = next;
            ticks_remaining = quantum_ticks;
        } // lock is unlocked here before switching stacks

        if (prev != next) {
            arch::stop_irq();
            arch::switch_task(&prev->saved_sp(), &next->saved_sp());
        }
    }

    void yield()
    {
        schedule();
    }

    // Called from common IRQ exit path before `iretq`
    void irq_exit_resched()
    {
        if (preempt_disable_count.load(std::memory_order_acquire) == 0
            and need_resched.load(std::memory_order_acquire)) {
            schedule();
        }
    }
};

DEFINE_PERCPU inline arch::PerCpu<Scheduler> localSched;

extern "C" void gx_sched_irq_exit()
{
    gx::localSched->irq_exit_resched();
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
