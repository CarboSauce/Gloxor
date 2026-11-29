module gloxor.sched.thread;
import std;
import std.compat;
import glox;
import gloxor;
import arch;
import gloxor.memory.pmm;
import gloxor.lib;
import gloxor.sched.scheduler;

namespace gx {
Thread::Thread(glox::string name, thread_func func, void* arg)
    : name_(std::move(name))
    , stack(StackBox::create().val())
{
    stack.set_saved_sp(arch::setup_stack(stack.top(), func, arg));
}
} // namespace gx
