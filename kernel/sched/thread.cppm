export module gloxor.sched.thread;
import std;
import std.compat;
import glox;
import gloxor;
import arch;
import gloxor.memory.pmm;
import gloxor.lib;
import gloxor.types;

export namespace gx {

using thread_func = void (*)(void*);

// Standard Linux CFS nice-to-weight table (nice -20 to +19, nice 0 = 1024)
// clang-format off
inline constexpr u32 PRIO_TO_WEIGHT[40] = {
    /* -20 */ 88761, 71755, 56483, 46273, 36291,
    /* -15 */ 29154, 23254, 18705, 14949, 11916,
    /* -10 */  9548,  7620,  6100,  4904,  3906,
    /*  -5 */  3121,  2501,  1991,  1586,  1277,
    /*   0 */  1024,   820,   655,   526,   423,
    /*   5 */   335,   272,   215,   172,   137,
    /*  10 */   110,    87,    70,    56,    45,
    /*  15 */    36,    29,    23,    18,    15,
};
// clang-format on

enum class ThreadState : u8
{
    // Runnable: either currently executing on CPU or inside CFS runqueue
    Running,
    // Sleeping: can be woken by events, timers, or signals
    Interruptible,
    // Sleeping: waiting on a mutex/disk/lock; only woken explicitly
    Uninterruptible,
    // Exited: will never be scheduled again
    Dead,
};

using Tid = u64;
class Thread;
using ThreadPtr = glox::intrusive_shared_ptr<Thread>;

class Thread
{
    glox::string name_;
    StackBox stack;
    Tid tid;
    std::atomic<ThreadState> state_ { ThreadState::Running };

public:
    // Intrusive CFS scheduling fields
    glox::rb_tree_node sched_node { };
    glox::ref_node ref_node { };
    u64 vruntime = 0;
    u32 weight = 1024;
    bool on_rq = false;

    // Optional intrusive link for mutex wait queues / sleep queues
    glox::list_node wait_node { };

    Thread(glox::string name, thread_func func, void* arg);

    Thread(glox::string name, StackBox stack)
        : name_(std::move(name))
        , stack(std::move(stack))
    {
    }

    auto thread_id() const
    {
        return tid;
    }
    // Sequentially consistent state transition (acts as full barrier before
    // condition check)
    void set_state(ThreadState s)
    {
        state_.store(s, std::memory_order_seq_cst);
    }

    ThreadState state() const
    {
        return state_.load(std::memory_order_acquire);
    }

    bool is_runnable() const
    {
        return state() == ThreadState::Running;
    }

    void set_nice(i32 nice)
    {
        nice = std::clamp(nice, -20, 19);
        weight = PRIO_TO_WEIGHT[nice + 20];
    }

    void* const& saved_sp() const
    {
        return stack.saved_sp();
    }
    void*& saved_sp()
    {
        return stack.saved_sp();
    }
    void set_saved_sp(void* sp)
    {
        stack.set_saved_sp(sp);
    }

    glox::string const& name() const
    {
        return name_;
    }
};

} // namespace gx
