#ifndef USE_MODULES
#include "glox/intrusive_shared_ptr.hpp"
#include "glox/hash_map.hpp"
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>
#else
import std;
import glox;
#endif
#include "doctest.h"
#include "glox/macros.hpp"
#include "utils.hpp"

namespace {

struct tracked_item
{
    glox::ref_node ref_node;
    alloc_tracker tracker;

    explicit tracked_item(int v = 0)
        : tracker(v)
    {
    }

    glox::intrusive_shared_ptr<tracked_item> self() noexcept
    {
        return glox::intrusive_shared_ptr<tracked_item>(this);
    }
};

static_assert(
    sizeof(glox::intrusive_shared_ptr<tracked_item>) == sizeof(void*),
    "intrusive_shared_ptr with default_allocator must be pointer-sized"
);

// Self-referential struct: intrusive_shared_ptr<self_node> instantiated while
// self_node is incomplete.
struct self_node
{
    glox::ref_node ref_node;
    alloc_tracker tracker;
    glox::intrusive_shared_ptr<self_node> next;

    explicit self_node(int v)
        : tracker(v)
    {
    }
};

struct custom_hook_item
{
    alloc_tracker tracker;
    glox::ref_node custom_hook;

    explicit custom_hook_item(int v)
        : tracker(v)
    {
    }
};

struct adl_item
{
    std::atomic<std::size_t> refs { 0 };
    int value = 0;
    bool* destroyed_flag = nullptr;

    adl_item(int v, bool* flag)
        : value(v)
        , destroyed_flag(flag)
    {
    }
};

void intrusive_add_ref(adl_item* p) noexcept
{
    p->refs.fetch_add(1, std::memory_order_relaxed);
}

void intrusive_release(adl_item* p) noexcept
{
    if (p->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        if (p->destroyed_flag != nullptr) {
            *p->destroyed_flag = true;
        }
    }
}

std::size_t intrusive_use_count(adl_item const* p) noexcept
{
    return p->refs.load(std::memory_order_relaxed);
}

struct poly_base
{
    glox::ref_node ref_node;
    int base_val;

    explicit poly_base(int v)
        : base_val(v)
    {
    }
    virtual ~poly_base() = default;

    virtual int compute() const
    {
        return base_val;
    }
};

struct poly_derived : poly_base
{
    alloc_tracker tracker;

    poly_derived(int base_v, int tracked_v)
        : poly_base(base_v)
        , tracker(tracked_v)
    {
    }

    int compute() const override
    {
        return base_val + tracker.value;
    }
};

struct poly_other : poly_base
{
    explicit poly_other(int v)
        : poly_base(v)
    {
    }
};

struct alloc_stats
{
    std::size_t live_allocs = 0;
    std::size_t total_allocs = 0;
    std::size_t total_deallocs = 0;
    std::size_t fail_after = static_cast<std::size_t>(-1);
};

template <typename T>
struct tracking_allocator
{
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;

    template <typename U>
    struct rebind
    {
        using other = tracking_allocator<U>;
    };

    alloc_stats* stats = nullptr;

    constexpr tracking_allocator() noexcept = default;
    explicit constexpr tracking_allocator(alloc_stats* s) noexcept
        : stats(s)
    {
    }

    template <typename U>
    constexpr tracking_allocator(tracking_allocator<U> const& other) noexcept
        : stats(other.stats)
    {
    }

    glox::alloc_handle<T> alloc(
        std::size_t count,
        std::size_t alignment
    ) noexcept
    {
        if (stats != nullptr) {
            if (stats->total_allocs >= stats->fail_after) {
                return { nullptr, 0 };
            }
            stats->total_allocs += 1;
            stats->live_allocs += 1;
        }
        void* p = std::aligned_alloc(alignment, count * sizeof(T));
        if (p == nullptr) {
            if (stats != nullptr) {
                stats->live_allocs -= 1;
            }
            return { nullptr, 0 };
        }
        return { static_cast<T*>(p), count };
    }

    glox::alloc_handle<T> alloc_zeroed(
        std::size_t count,
        std::size_t alignment
    ) noexcept
    {
        auto mem = alloc(count, alignment);
        if (mem.ptr != nullptr) {
            std::memset(mem.ptr, 0, sizeof(T) * count);
        }
        return mem;
    }

    void dealloc(
        T* p,
        [[maybe_unused]] std::size_t count,
        [[maybe_unused]] std::size_t alignment
    ) noexcept
    {
        if (p != nullptr && stats != nullptr) {
            stats->total_deallocs += 1;
            stats->live_allocs -= 1;
        }
        std::free(static_cast<void*>(p));
    }

    glox::alloc_handle<T> grow(
        T*,
        std::size_t,
        std::size_t,
        std::size_t
    ) noexcept
    {
        return { nullptr, 0 };
    }
    glox::alloc_handle<T> grow_inplace(
        T*,
        std::size_t,
        std::size_t,
        std::size_t
    ) noexcept
    {
        return { nullptr, 0 };
    }
    glox::alloc_handle<T> grow_zeroed(
        T*,
        std::size_t,
        std::size_t,
        std::size_t
    ) noexcept
    {
        return { nullptr, 0 };
    }
    glox::alloc_handle<T> shrink(
        T*,
        std::size_t,
        std::size_t,
        std::size_t
    ) noexcept
    {
        return { nullptr, 0 };
    }
    glox::alloc_handle<T> shrink_inplace(
        T*,
        std::size_t,
        std::size_t,
        std::size_t
    ) noexcept
    {
        return { nullptr, 0 };
    }
};

} // namespace

TEST_CASE("intrusive_shared_ptr default and nullptr construction")
{
    glox::intrusive_shared_ptr<tracked_item> a;
    glox::intrusive_shared_ptr<tracked_item> b(nullptr);

    REQUIRE(a.is_null());
    REQUIRE(b.is_null());
    REQUIRE_FALSE(static_cast<bool>(a));
    REQUIRE(a.get_ptr() == nullptr);
    REQUIRE_FALSE(a.get().has_val());
    REQUIRE(a.use_count() == 0);
    REQUIRE_FALSE(a.unique());
    REQUIRE(a == nullptr);
    REQUIRE(a == b);
}

TEST_CASE("intrusive_shared_ptr in-place, create, make_intrusive, and self()")
{
    alloc_tracker::reset_counters();
    {
        glox::intrusive_shared_ptr<tracked_item> a(10);
        REQUIRE_FALSE(a.is_null());
        REQUIRE(a->tracker.value == 10);
        REQUIRE((*a).tracker.value == 10);
        REQUIRE(a.get().has_val());
        REQUIRE(a.get().val().tracker.value == 10);
        REQUIRE(a.use_count() == 1);
        REQUIRE(a.unique());

        // Construct additional intrusive_shared_ptr directly from raw `this`
        auto s = a->self();
        REQUIRE(a.use_count() == 2);
        REQUIRE(s.use_count() == 2);
        REQUIRE(s == a);

        auto opt = glox::intrusive_shared_ptr<tracked_item>::create(20);
        REQUIRE(opt.has_val());
        REQUIRE(opt.val()->tracker.value == 20);
        REQUIRE(opt.val().use_count() == 1);

        auto mi = glox::make_intrusive<tracked_item>(30);
        REQUIRE(mi->tracker.value == 30);

        REQUIRE(alloc_tracker::ctor_counter == 3);
        REQUIRE(alloc_tracker::dtor_counter == 0);
    }
    REQUIRE(alloc_tracker::dtor_counter == 3);
}

TEST_CASE("intrusive_shared_ptr copy, move, reset, detach, adopt_ref, and swap")
{
    alloc_tracker::reset_counters();
    {
        auto a = glox::make_intrusive<tracked_item>(42);
        auto b = a;
        REQUIRE(a.use_count() == 2);

        // Self-assignment keeps refcount intact
        auto& b_ref = b;
        b = b_ref;
        REQUIRE(b.use_count() == 2);

        // detach transfers raw ownership without decrementing refcount
        tracked_item* raw = b.detach();
        REQUIRE(b.is_null());
        REQUIRE(raw != nullptr);
        REQUIRE(a.use_count() == 2);

        // adopt_ref re-acquires ownership without incrementing refcount
        glox::intrusive_shared_ptr<tracked_item> c(raw, glox::adopt_ref);
        REQUIRE(c.use_count() == 2);
        REQUIRE(c->tracker.value == 42);

        auto d = glox::make_intrusive<tracked_item>(99);
        d = RVALUE(c);
        REQUIRE(alloc_tracker::dtor_counter == 1);
        REQUIRE(c.is_null());
        REQUIRE(d.use_count() == 2);

        a.reset();
        REQUIRE(a.is_null());
        REQUIRE(d.unique());

        glox::intrusive_shared_ptr<tracked_item> e;
        using glox::swap;
        swap(d, e);
        REQUIRE(d.is_null());
        REQUIRE(e->tracker.value == 42);

        // Copying a host object keeps its ref_node count at 0
        tracked_item stack_copy(*e);
        REQUIRE(stack_copy.ref_node.count.load() == 0);
    }
    REQUIRE(alloc_tracker::dtor_counter == 3);
}

TEST_CASE("intrusive_shared_ptr self-referential incomplete node")
{
    alloc_tracker::reset_counters();
    {
        auto head = glox::make_intrusive<self_node>(1);
        head->next = glox::make_intrusive<self_node>(2);
        head->next->next = glox::make_intrusive<self_node>(3);

        REQUIRE(head.use_count() == 1);
        REQUIRE(head->next.use_count() == 1);
        REQUIRE(head->next->next->tracker.value == 3);
    }
    REQUIRE(alloc_tracker::dtor_counter == 3);
}

TEST_CASE("intrusive_shared_ptr custom member hook pointer")
{
    alloc_tracker::reset_counters();
    {
        using ptr_t = glox::intrusive_shared_ptr<
            custom_hook_item,
            glox::default_allocator<custom_hook_item>,
            &custom_hook_item::custom_hook
        >;

        auto p1 = ptr_t::create(77);
        REQUIRE(p1.has_val());
        auto p2 = p1.val();
        REQUIRE(p2.use_count() == 2);
        REQUIRE(p2->tracker.value == 77);
    }
    REQUIRE(alloc_tracker::dtor_counter == 1);
}

TEST_CASE("intrusive_shared_ptr ADL intrusive_add_ref / intrusive_release")
{
    bool destroyed = false;
    adl_item obj(55, &destroyed);

    {
        glox::intrusive_shared_ptr<adl_item> p1(&obj);
        REQUIRE(p1.use_count() == 1);
        REQUIRE_FALSE(destroyed);

        auto p2 = p1;
        REQUIRE(p2.use_count() == 2);
        REQUIRE(p2->value == 55);

        p1.reset();
        REQUIRE(p2.use_count() == 1);
        REQUIRE_FALSE(destroyed);
    }
    REQUIRE(destroyed);
    REQUIRE(obj.refs.load() == 0);
}

TEST_CASE("intrusive_shared_ptr polymorphic conversions and casts")
{
    alloc_tracker::reset_counters();
    {
        auto derived = glox::make_intrusive<poly_derived>(10, 25);
        glox::intrusive_shared_ptr<poly_base> base = derived;
        REQUIRE(base.use_count() == 2);
        REQUIRE(base->compute() == 35);

        derived.reset();
        REQUIRE(base.use_count() == 1);
        REQUIRE(alloc_tracker::dtor_counter == 0);

        auto down_ok = glox::dynamic_pointer_cast<poly_derived>(base);
        REQUIRE_FALSE(down_ok.is_null());
        REQUIRE(down_ok->tracker.value == 25);
        REQUIRE(base.use_count() == 2);

        auto down_fail = glox::dynamic_pointer_cast<poly_other>(base);
        REQUIRE(down_fail.is_null());

        auto up = glox::static_pointer_cast<poly_base>(down_ok);
        REQUIRE(up == base);
        REQUIRE(up.use_count() == 3);

        glox::intrusive_shared_ptr<poly_base const> cbase = up;
        auto unconst = glox::const_pointer_cast<poly_base>(cbase);
        REQUIRE(unconst == base);
        REQUIRE(unconst.use_count() == 5);
    }
    REQUIRE(alloc_tracker::dtor_counter == 1);
}

TEST_CASE("intrusive_shared_ptr custom stateful allocator and OOM")
{
    alloc_tracker::reset_counters();
    alloc_stats stats;
    tracking_allocator<tracked_item> alloc(&stats);

    {
        auto sp = glox::allocate_intrusive<tracked_item>(alloc, 88);
        REQUIRE_FALSE(sp.is_null());
        REQUIRE(sp->tracker.value == 88);
        REQUIRE(stats.live_allocs == 1);

        auto copy = sp;
        REQUIRE(copy.use_count() == 2);
    }
    REQUIRE(alloc_tracker::dtor_counter == 1);
    REQUIRE(stats.live_allocs == 0);
    REQUIRE(stats.total_allocs == 1);
    REQUIRE(stats.total_deallocs == 1);

    stats.fail_after = 0;
    auto oom = glox::allocate_intrusive<tracked_item>(alloc, 99);
    REQUIRE(oom.is_null());
    REQUIRE(oom.use_count() == 0);
    REQUIRE(stats.live_allocs == 0);
}

TEST_CASE("intrusive_shared_ptr comparisons and glox::hash_map key")
{
    auto a = glox::make_intrusive<tracked_item>(1);
    auto b = glox::make_intrusive<tracked_item>(2);
    REQUIRE(a != b);

    glox::hash_map<glox::intrusive_shared_ptr<tracked_item>, int> map;
    REQUIRE_FALSE(map.insert(a, 10).has_val());
    REQUIRE_FALSE(map.insert(b, 20).has_val());
    REQUIRE(map.at(a).val() == 10);
    REQUIRE(map.at(b).val() == 20);
}

TEST_CASE("intrusive_shared_ptr concurrent copy and release stress test")
{
    alloc_tracker::reset_counters();
    alloc_stats stats;
    tracking_allocator<tracked_item> alloc(&stats);

    {
        auto root = glox::allocate_intrusive<tracked_item>(alloc, 777);
        constexpr int num_threads = 6;
        constexpr int iters = 3000;
        std::vector<std::thread> threads;
        threads.reserve(num_threads);

        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([&]() {
                for (int i = 0; i < iters; ++i) {
                    auto copy = root;
                    REQUIRE(copy->tracker.value == 777);
                }
            });
        }

        for (auto& th : threads) {
            th.join();
        }

        REQUIRE(root.unique());
        REQUIRE(alloc_tracker::dtor_counter == 0);
    }

    REQUIRE(alloc_tracker::dtor_counter == 1);
    REQUIRE(stats.live_allocs == 0);
    REQUIRE(stats.total_allocs == 1);
    REQUIRE(stats.total_deallocs == 1);
}
