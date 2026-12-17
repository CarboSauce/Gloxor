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

bool wake_up(thread* t);

class thread_table
{
    gx::irq_fair_spin_lock lock;
    glox::rb_tree_map<Tid, ThreadPtr> threads;

public:
    void insert(ThreadPtr const& t)
    {
        if (not t)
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

inline thread_table thread_table;

class scheduler
{
    static constexpr u64 TICK_NS = 10'000'000ULL;
    static constexpr u64 MIN_GRANULARITY = 20'000'000ULL;
    static constexpr u64 WAKEUP_CREDIT = 10'000'000ULL;
    static constexpr u32 NICE_0_WEIGHT = 1024;

    struct cfs_compare
    {
        bool operator()(thread const& a, thread const& b) const
        {
            i64 diff = static_cast<i64>(a.vruntime - b.vruntime);
            if (diff != 0)
                return diff < 0;
            return &a < &b;
        }
    };

    using RunQueue = glox::
        ordered_intrusive_rb_tree<thread, &thread::sched_node, cfs_compare>;

    RunQueue ready_queue;
    ThreadPtr current = nullptr;
    ThreadPtr idle_thread = nullptr;
    u64 min_vruntime = 0;

    gx::irq_fair_spin_lock lock;
    std::atomic<u32> preempt_disable_count { 0 };
    std::atomic<bool> need_resched { false };

    void update_min_vruntime()
    {
        u64 v = min_vruntime;

        if (current != nullptr and current != idle_thread
            and current->is_runnable())
            v = current->vruntime;

        if (not ready_queue.empty()) {
            u64 leftmost_v = ready_queue.begin()->vruntime;
            if (current == nullptr or current == idle_thread
                or not current->is_runnable()
                or static_cast<i64>(leftmost_v - v) < 0) {
                v = leftmost_v;
            }
        }

        if (static_cast<i64>(v - min_vruntime) > 0)
            min_vruntime = v;
    }

    void enqueue_thread_locked(ThreadPtr t, bool is_wakeup)
    {
        if (not t or t == idle_thread or t->on_rq)
            return;

        if (is_wakeup) {
            u64 floor = min_vruntime > WAKEUP_CREDIT
                          ? (min_vruntime - WAKEUP_CREDIT)
                          : 0;
            if (static_cast<i64>(t->vruntime - floor) < 0)
                t->vruntime = floor;
        }

        auto [it, inserted] = ready_queue.insert(*t);
        if (inserted) {
            t->on_rq = true;
            [[maybe_unused]] thread* leaked = t.detach();
        }
    }

    ThreadPtr dequeue_thread_locked(thread* t)
    {
        if (t == nullptr or not t->on_rq)
            return nullptr;

        ready_queue.erase(*t);
        t->on_rq = false;
        return ThreadPtr(t, glox::adopt_ref);
    }

    static u64 calc_delta_fair(u64 delta_ns, thread const* t)
    {
        u32 w = t->weight > 0 ? t->weight : NICE_0_WEIGHT;
        if (w == NICE_0_WEIGHT)
            return delta_ns;
        return (delta_ns * NICE_0_WEIGHT) / w;
    }

public:
    void set_current(ThreadPtr t)
    {
        glox::unique_lock guard { lock };
        if (t and t->on_rq) {
            ready_queue.erase(*t);
            t->on_rq = false;
            ThreadPtr drop_rq_ref(t.get_ptr(), glox::adopt_ref);
        }
        if (t) {
            t->set_state(thread_state::RUNNING);
        }
        current = std::move(t);
        update_min_vruntime();
    }

    void set_idle(ThreadPtr t)
    {
        glox::unique_lock guard { lock };
        if (t and t->on_rq) {
            ready_queue.erase(*t);
            t->on_rq = false;
            ThreadPtr drop_rq_ref(t.get_ptr(), glox::adopt_ref);
        }
        if (t) {
            t->set_state(thread_state::RUNNING);
        }
        idle_thread = std::move(t);
    }

    ThreadPtr create_thread(
        glox::string name,
        gx::thread_func work,
        void* arg,
        i32 nice = 0
    )
    {
        auto thread
            = glox::make_intrusive<gx::thread>(std::move(name), work, arg);
        thread->set_nice(nice);
        thread_table.insert(thread);

        {
            glox::unique_lock guard { lock };
            thread->vruntime = min_vruntime;
            enqueue_thread_locked(thread, true);

            if (current == idle_thread
                or (current
                    and static_cast<i64>(current->vruntime - thread->vruntime)
                            >= static_cast<i64>(MIN_GRANULARITY))) {
                need_resched.store(true, std::memory_order_release);
            }
        }

        return thread;
    }

    ThreadPtr create_thread(glox::string name, stack_box box, i32 nice = 0)
    {
        auto thread
            = glox::make_intrusive<gx::thread>(std::move(name), std::move(box));
        thread->set_nice(nice);
        thread_table.insert(thread);

        {
            glox::unique_lock guard { lock };
            thread->vruntime = min_vruntime;
            enqueue_thread_locked(thread, true);

            if (current == idle_thread
                or (current
                    and static_cast<i64>(current->vruntime - thread->vruntime)
                            >= static_cast<i64>(MIN_GRANULARITY))) {
                need_resched.store(true, std::memory_order_release);
            }
        }

        return thread;
    }

    bool wake_up(thread* t)
    {
        if (t == nullptr)
            return false;

        glox::unique_lock guard { lock };

        thread_state st = t->state();
        if (st == thread_state::DEAD)
            return false;

        t->set_state(thread_state::RUNNING);

        if (t == current.get_ptr())
            return true;

        if (not t->on_rq) {
            enqueue_thread_locked(ThreadPtr(t), true);

            if (current == idle_thread
                or (current != nullptr
                    and static_cast<i64>(current->vruntime - t->vruntime)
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

    gx::thread* current_thread()
    {
        return current.get_ptr();
    }

    void preempt_tick()
    {
        glox::unique_lock guard { lock };

        if (current == nullptr or current == idle_thread)
            return;

        current->vruntime += calc_delta_fair(TICK_NS, current.get_ptr());
        update_min_vruntime();

        if (ready_queue.empty())
            return;

        thread& leftmost = *ready_queue.begin();
        i64 delta = static_cast<i64>(current->vruntime - leftmost.vruntime);
        if (delta >= static_cast<i64>(MIN_GRANULARITY)) {
            need_resched.store(true, std::memory_order_release);
        }
    }

    void schedule()
    {
        ThreadPtr prev = nullptr;
        ThreadPtr next = nullptr;

        {
            glox::unique_lock guard { lock };
            need_resched.store(false, std::memory_order_relaxed);

            if (not current) {
                return;
            }

            prev = std::move(current);

            if (prev != idle_thread and prev->is_runnable()) {
                enqueue_thread_locked(prev, false);
            }

            if (not ready_queue.empty()) {
                next = dequeue_thread_locked(&(*ready_queue.begin()));
            } else {
                next = idle_thread ? idle_thread : prev;
            }

            current = next;
            update_min_vruntime();
        }

        if (prev != next) {
            void** prev_sp = &prev->saved_sp();
            void** next_sp = &next->saved_sp();

            prev.reset();
            next.reset();

            arch::stop_irq();
            arch::switch_task(prev_sp, next_sp);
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

DEFINE_PERCPU inline arch::PerCpu<scheduler> local_sched;

extern "C" void gx_sched_irq_exit()
{
    gx::local_sched->irq_exit_resched();
}

thread* current_thread()
{
    return local_sched->current_thread();
}

bool wake_up(thread* t)
{
    return local_sched->wake_up(t);
}

[[noreturn]] void idle_loop(void*)
{
    for (;;) {
        arch::start_irq();
        arch::halt();
    }
}

void init_sched()
{
    auto boot = glox::make_intrusive<thread>(
        "boot",
        stack_box {
            (void*)gx::machine_info.main_stack,
            (void*)gx::machine_info.main_stack,
        }
    );

    auto idle = glox::make_intrusive<thread>("idle", idle_loop, nullptr);

    thread_table.insert(boot);
    thread_table.insert(idle);

    local_sched->set_current(std::move(boot));
    local_sched->set_idle(std::move(idle));
}

} // namespace gx
