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
    static constexpr u64 TICK_NS = 10'000'000ULL;
    static constexpr u64 MIN_GRANULARITY = 20'000'000ULL;
    static constexpr u64 WAKEUP_CREDIT = 10'000'000ULL;
    static constexpr u32 NICE_0_WEIGHT = 1024;

    struct CfsCompare
    {
        bool operator()(Thread const& a, Thread const& b) const
        {
            i64 diff = static_cast<i64>(a.vruntime - b.vruntime);
            if (diff != 0)
                return diff < 0;
            return &a < &b;
        }
    };

    using RunQueue = glox::
        ordered_intrusive_rb_tree<Thread, &Thread::sched_node, CfsCompare>;

    RunQueue ready_queue;
    Thread* current = nullptr;
    Thread* idle_thread = nullptr;
    u64 min_vruntime = 0;

    gx::IrqSpinLock lock;
    std::atomic<u32> preempt_disable_count { 0 };
    std::atomic<bool> need_resched { false };

    void update_min_vruntime()
    {
        u64 v = min_vruntime;

        if (current != nullptr && current != idle_thread
            && current->is_runnable())
            v = current->vruntime;

        if (!ready_queue.empty()) {
            u64 leftmostV = ready_queue.begin()->vruntime;
            if (current == nullptr or current == idle_thread
                or !current->is_runnable()
                or static_cast<i64>(leftmostV - v) < 0) {
                v = leftmostV;
            }
        }

        if (static_cast<i64>(v - min_vruntime) > 0)
            min_vruntime = v;
    }

    void enqueue_thread_locked(Thread* t, bool is_wakeup)
    {
        if (t == nullptr or t == idle_thread or t->on_rq)
            return;

        if (is_wakeup) {
            u64 floor = min_vruntime > WAKEUP_CREDIT
                          ? (min_vruntime - WAKEUP_CREDIT)
                          : 0;
            if (static_cast<i64>(t->vruntime - floor) < 0)
                t->vruntime = floor;
        }

        auto [it, inserted] = ready_queue.insert(*t);
        if (inserted)
            t->on_rq = true;
    }

    void dequeue_thread_locked(Thread* t)
    {
        if (t == nullptr || !t->on_rq)
            return;

        ready_queue.erase(*t);
        t->on_rq = false;
    }

    static u64 calc_delta_fair(u64 delta_ns, Thread const* t)
    {
        u32 w = t->weight > 0 ? t->weight : NICE_0_WEIGHT;
        if (w == NICE_0_WEIGHT)
            return delta_ns;
        return (delta_ns * NICE_0_WEIGHT) / w;
    }

public:
    void set_current(Thread* t)
    {
        current = t;
    }

    void set_idle(Thread* t)
    {
        idle_thread = t;
    }

    void create_thread(glox::string name, gx::thread_func work, void* arg)
    {
        auto thread = new Thread(std::move(name), work, arg);
        glox::unique_lock guard { lock };
        thread->vruntime = min_vruntime;
        enqueue_thread_locked(thread, true);
    }

    void create_thread(glox::string name, StackBox box)
    {
        auto thread = new Thread(std::move(name), std::move(box));
        glox::unique_lock guard { lock };
        thread->vruntime = min_vruntime;
        enqueue_thread_locked(thread, true);
    }

    void add_thread(Thread* thread)
    {
        glox::unique_lock guard { lock };
        enqueue_thread_locked(thread, true);
    }

    // Wakes a sleeping thread safely (can be called from IRQ or thread context)
    bool wake_up(Thread* t)
    {
        if (t == nullptr)
            return false;

        glox::unique_lock guard { lock };

        ThreadState st = t->state();
        if (st == ThreadState::Dead)
            return false;

        // Transition back to Running
        t->set_state(ThreadState::Running);

        // If t is currently executing on this CPU (raced with going to sleep),
        // it is not in ready_queue yet; schedule() will see state == Running
        // and keep it.
        if (t == current)
            return true;

        if (!t->on_rq) {
            enqueue_thread_locked(t, true);

            // Check if woken thread should preempt current
            if (current == idle_thread
                or (current != nullptr
                    && static_cast<i64>(current->vruntime - t->vruntime)
                           >= static_cast<i64>(MIN_GRANULARITY))) {
                need_resched.store(true, std::memory_order_release);
            }
        }
        return true;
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

    void preempt_tick()
    {
        glox::unique_lock guard { lock };

        if (current == nullptr || current == idle_thread)
            return;

        current->vruntime += calc_delta_fair(TICK_NS, current);
        update_min_vruntime();

        if (ready_queue.empty())
            return;

        Thread& leftmost = *ready_queue.begin();
        i64 delta = static_cast<i64>(current->vruntime - leftmost.vruntime);
        if (delta >= static_cast<i64>(MIN_GRANULARITY)) {
            need_resched.store(true, std::memory_order_release);
        }
    }

    void schedule()
    {
        Thread* prev = nullptr;
        Thread* next = nullptr;

        {
            glox::unique_lock guard { lock };
            need_resched.store(false, std::memory_order_relaxed);

            if (current == nullptr)
                return;

            prev = current;

            // Only re-enqueue prev if it is still Running (not sleeping/dead)
            // and not idle
            if (prev != idle_thread && prev->is_runnable()) {
                enqueue_thread_locked(prev, false);
            }

            if (!ready_queue.empty()) {
                next = &(*ready_queue.begin());
                dequeue_thread_locked(next);
            } else {
                // Everyone is sleeping; fall back to idle_thread
                next = idle_thread != nullptr ? idle_thread : prev;
            }

            current = next;
            update_min_vruntime();
        }

        if (prev != next) {
            arch::stop_irq();
            arch::switch_task(&prev->saved_sp(), &next->saved_sp());
        }
    }

    void yield()
    {
        schedule();
    }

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

bool wake_up(Thread* t)
{
    return localSched->wake_up(t);
}

[[noreturn]] void idle_loop(void*)
{
    for (;;) {
        arch::halt();
    }
}

void init_sched()
{
    auto boot = new Thread(
        "boot",
        StackBox {
            (void*)gx::machineInfo.mainStack,
            (void*)gx::machineInfo.mainStack,
        }
    );

    auto idle = new Thread("idle", idle_loop, nullptr);

    localSched->set_current(boot);
    localSched->set_idle(idle);
}

class ThreadTable
{
    gx::IrqSpinLock lock;
    glox::rb_tree_map<Tid, ThreadPtr> threads;

public:
    void insert(ThreadPtr const& t)
    {
        if (!t)
            return;
        glox::unique_lock guard { lock };
        threads.insert_or_assign(t->thread_id(), t);
    }

    void remove(Tid tid)
    {
        glox::unique_lock guard { lock };
        threads.erase(tid);
    }

    ThreadPtr find(Tid tid)
    {
        glox::unique_lock guard { lock };
        if (auto opt = threads.at(tid)) {
            return *opt;
        }
        return nullptr;
    }

    bool wake_up(Tid tid)
    {
        ThreadPtr t = find(tid);
        return t ? gx::wake_up(t.get_ptr()) : false;
    }
};

inline ThreadTable threadTable;
} // namespace gx
