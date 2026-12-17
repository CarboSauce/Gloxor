export module gloxor.initgraph;

import gloxor.system.logging;
export import glox;

export namespace gx {
struct default_policy
{
    void on_realize_node(glox::initgraph::node* n)
    {
        if (n->display_name() != nullptr) {
            gx::println("Realizing %", n->display_name());
        }
    }

    void pre_activate(glox::initgraph::node* n)
    {
        if (n->display_name() != nullptr) {
            gx::println("Activated %", n->display_name());
        }
    }

    void report_unreached(glox::initgraph::node* n)
    {
        if (n->display_name() != nullptr) {
            gx::println("Unreached %", n->display_name());
        }
    }

    void on_realize_edge(glox::initgraph::edge*) { }

    void post_activate(glox::initgraph::node*) { }
};

static_assert(glox::initgraph::engine_policy<default_policy>);

constinit inline glox::initgraph::engine<default_policy> post_cpu_init { };
constinit inline glox::initgraph::engine<default_policy> pre_cpu_init { };
constinit inline glox::initgraph::engine<default_policy> pre_sched_init { };
constinit inline glox::initgraph::engine<default_policy> post_sched_init { };
} // namespace gx
