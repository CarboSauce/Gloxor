#ifndef USE_MODULES
#include "glox/shared_ptr.hpp"
#include "glox/hash_map.hpp"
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

struct poly_base
{
    // Intentionally non-virtual destructor to verify shared_ptr tracks
    // derived destruction via its control block.
    int base_val;
    explicit poly_base(int v)
        : base_val(v)
    {
    }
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

struct pair_holder
{
    alloc_tracker tracker;
    int member;

    pair_holder(int t, int m)
        : tracker(t)
        , member(m)
    {
    }
};

struct cycle_node
{
    alloc_tracker tracker;
    glox::shared_ptr<cycle_node> next;
    glox::weak_ptr<cycle_node> prev;

    explicit cycle_node(int v)
        : tracker(v)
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

static_assert(
    glox::allocator<tracking_allocator<int>, int>,
    "tracking_allocator must satisfy glox::allocator"
);

} // namespace

TEST_CASE("shared_ptr default and nullptr construction")
{
    glox::shared_ptr<alloc_tracker> a;
    glox::shared_ptr<alloc_tracker> b(nullptr);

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

TEST_CASE("shared_ptr in-place construction, create, and make_shared")
{
    alloc_tracker::reset_counters();
    {
        glox::shared_ptr<alloc_tracker> a(10);
        REQUIRE_FALSE(a.is_null());
        REQUIRE(static_cast<bool>(a));
        REQUIRE(a->value == 10);
        REQUIRE((*a).value == 10);
        REQUIRE(a.get().has_val());
        REQUIRE(a.get().val().value == 10);
        REQUIRE(a.use_count() == 1);
        REQUIRE(a.unique());

        auto opt = glox::shared_ptr<alloc_tracker>::create(20);
        REQUIRE(opt.has_val());
        REQUIRE(opt.val()->value == 20);
        REQUIRE(opt.val().use_count() == 1);

        auto ms = glox::make_shared<alloc_tracker>(30);
        REQUIRE_FALSE(ms.is_null());
        REQUIRE(ms->value == 30);

        REQUIRE(alloc_tracker::ctor_counter == 3);
        REQUIRE(alloc_tracker::copy_ctor_counter == 0);
        REQUIRE(alloc_tracker::move_ctor_counter == 0);
        REQUIRE(alloc_tracker::dtor_counter == 0);
    }
    REQUIRE(alloc_tracker::dtor_counter == 3);
}

TEST_CASE("shared_ptr copy, move, reset, and swap semantics")
{
    alloc_tracker::reset_counters();
    {
        auto a = glox::make_shared<alloc_tracker>(42);
        REQUIRE(a.use_count() == 1);

        glox::shared_ptr<alloc_tracker> b = a;
        REQUIRE(a.use_count() == 2);
        REQUIRE(b.use_count() == 2);
        REQUIRE_FALSE(a.unique());
        REQUIRE(a.get_ptr() == b.get_ptr());
        REQUIRE(a == b);

        // Self-assignment must keep refcount intact
        auto& b_ref = b;
        b = b_ref;
        REQUIRE(b.use_count() == 2);

        glox::shared_ptr<alloc_tracker> c = RVALUE(b);
        REQUIRE(b.is_null());
        REQUIRE(b.use_count() == 0);
        REQUIRE(c.use_count() == 2);
        REQUIRE(c->value == 42);

        auto d = glox::make_shared<alloc_tracker>(99);
        d = RVALUE(c); // releases 99 immediately, takes 42
        REQUIRE(alloc_tracker::dtor_counter == 1);
        REQUIRE(c.is_null());
        REQUIRE(d.use_count() == 2);
        REQUIRE(d->value == 42);

        a.reset();
        REQUIRE(a.is_null());
        REQUIRE(d.use_count() == 1);
        REQUIRE(d.unique());
        REQUIRE(alloc_tracker::dtor_counter == 1);

        glox::shared_ptr<alloc_tracker> e;
        using glox::swap;
        swap(d, e);
        REQUIRE(d.is_null());
        REQUIRE(e->value == 42);
        REQUIRE(e.use_count() == 1);
    }
    REQUIRE(alloc_tracker::dtor_counter == 2);
}

TEST_CASE("weak_ptr lock, try_lock, expired, and control block lifetime")
{
    alloc_tracker::reset_counters();
    alloc_stats stats;
    tracking_allocator<alloc_tracker> alloc(&stats);

    glox::weak_ptr<alloc_tracker, tracking_allocator<alloc_tracker>> wp;
    REQUIRE(wp.is_null());
    REQUIRE(wp.expired());
    REQUIRE(wp.use_count() == 0);
    REQUIRE(wp.lock().is_null());
    REQUIRE_FALSE(wp.try_lock().has_val());

    {
        auto sp = glox::allocate_shared<alloc_tracker>(alloc, 77);
        REQUIRE(stats.live_allocs == 1);

        wp = sp;
        REQUIRE_FALSE(wp.is_null());
        REQUIRE_FALSE(wp.expired());
        REQUIRE(wp.use_count() == 1);

        {
            auto locked = wp.lock();
            REQUIRE_FALSE(locked.is_null());
            REQUIRE(locked->value == 77);
            REQUIRE(sp.use_count() == 2);
            REQUIRE(wp.use_count() == 2);

            auto try_opt = wp.try_lock();
            REQUIRE(try_opt.has_val());
            REQUIRE(try_opt.val().use_count() == 3);
        }

        REQUIRE(sp.use_count() == 1);
        REQUIRE(alloc_tracker::dtor_counter == 0);
    }

    // Object is destroyed when last shared_ptr leaves, but control block lives
    // until last weak_ptr dies.
    REQUIRE(alloc_tracker::dtor_counter == 1);
    REQUIRE(stats.live_allocs == 1);
    REQUIRE(wp.expired());
    REQUIRE(wp.use_count() == 0);
    REQUIRE(wp.lock().is_null());
    REQUIRE_FALSE(wp.try_lock().has_val());

    wp.reset();
    REQUIRE(wp.is_null());
    REQUIRE(stats.live_allocs == 0);
    REQUIRE(stats.total_allocs == 1);
    REQUIRE(stats.total_deallocs == 1);
}

TEST_CASE("weak_ptr breaks reference cycles")
{
    alloc_tracker::reset_counters();
    {
        auto n1 = glox::make_shared<cycle_node>(1);
        auto n2 = glox::make_shared<cycle_node>(2);
        n1->next = n2;
        n2->prev = n1;

        REQUIRE(n1.use_count() == 1);
        REQUIRE(n2.use_count() == 2);
        REQUIRE(n2->prev.lock().get_ptr() == n1.get_ptr());
    }
    REQUIRE(alloc_tracker::dtor_counter == 2);
}

TEST_CASE(
    "shared_ptr and weak_ptr polymorphic conversions without virtual dtor"
)
{
    alloc_tracker::reset_counters();
    {
        auto opt_base = glox::shared_ptr<poly_base>::make<poly_derived>(10, 25);
        REQUIRE(opt_base.has_val());
        auto base_sp = RVALUE(opt_base).val();
        REQUIRE(base_sp->compute() == 35);

        glox::shared_ptr<poly_base> direct_derived = poly_derived { 5, 6 };
        REQUIRE(direct_derived->compute() == 11);

        auto derived_sp = glox::make_shared<poly_derived>(100, 50);
        glox::shared_ptr<poly_base> converted = derived_sp;
        REQUIRE(converted.use_count() == 2);
        REQUIRE(converted->compute() == 150);

        glox::weak_ptr<poly_derived> weak_d = derived_sp;
        glox::weak_ptr<poly_base> weak_b = weak_d;
        REQUIRE_FALSE(weak_b.expired());
        REQUIRE(weak_b.lock()->compute() == 150);

        // Derived handle goes away; poly_base still keeps poly_derived alive.
        derived_sp.reset();
        REQUIRE(converted.use_count() == 1);
        REQUIRE(alloc_tracker::dtor_counter == 1);

        // dynamic_pointer_cast & static_pointer_cast
        auto down_ok = glox::dynamic_pointer_cast<poly_derived>(converted);
        REQUIRE_FALSE(down_ok.is_null());
        REQUIRE(down_ok->tracker.value == 50);

        auto down_fail = glox::dynamic_pointer_cast<poly_other>(converted);
        REQUIRE(down_fail.is_null());

        auto up = glox::static_pointer_cast<poly_base>(down_ok);
        REQUIRE(up == converted);

        // Move conversion from weak_ptr<poly_derived> -> weak_ptr<poly_base>
        glox::weak_ptr<poly_base> moved_weak = RVALUE(weak_d);
        REQUIRE(weak_d.is_null());
        REQUIRE_FALSE(moved_weak.expired());
    }
    REQUIRE(alloc_tracker::dtor_counter == 4);
}

TEST_CASE("shared_ptr const, void, aliasing, and casts")
{
    alloc_tracker::reset_counters();
    {
        auto holder = glox::make_shared<pair_holder>(7, 123);
        glox::shared_ptr<int> alias(holder, &holder->member);
        REQUIRE(alias.use_count() == 2);
        REQUIRE(*alias == 123);

        glox::shared_ptr<int const> const_alias = alias;
        REQUIRE(const_alias.use_count() == 3);
        REQUIRE(*const_alias == 123);

        auto unconst = glox::const_pointer_cast<int>(const_alias);
        *unconst = 456;
        REQUIRE(holder->member == 456);

        glox::shared_ptr<void> erased = holder;
        REQUIRE(erased.use_count() == 5);

        holder.reset();
        alias.reset();
        const_alias.reset();
        unconst.reset();
        REQUIRE(erased.use_count() == 1);
        REQUIRE(alloc_tracker::dtor_counter == 0);
    }
    REQUIRE(alloc_tracker::dtor_counter == 1);
}

TEST_CASE("shared_ptr OOM handling with custom allocator")
{
    alloc_tracker::reset_counters();
    alloc_stats stats;
    stats.fail_after = 0;
    tracking_allocator<alloc_tracker> alloc(&stats);

    auto sp = glox::allocate_shared<alloc_tracker>(alloc, 55);
    REQUIRE(sp.is_null());
    REQUIRE(sp.use_count() == 0);
    REQUIRE(alloc_tracker::ctor_counter == 0);
    REQUIRE(stats.live_allocs == 0);
}

TEST_CASE("shared_ptr ordering, owner_before, and glox::hash_map key")
{
    auto a = glox::make_shared<pair_holder>(1, 10);
    auto b = glox::make_shared<pair_holder>(2, 20);
    glox::shared_ptr<int> a_alias(a, &a->member);

    REQUIRE(a != b);
    REQUIRE(
        static_cast<void const*>(a.get_ptr())
        != static_cast<void const*>(a_alias.get_ptr())
    );
    REQUIRE(glox::shared_ptr<void>(a) != glox::shared_ptr<void>(a_alias));
    // Same control block => neither owner_before the other
    REQUIRE_FALSE(a.owner_before(a_alias));
    REQUIRE_FALSE(a_alias.owner_before(a));

    glox::weak_ptr<pair_holder> wb = b;
    REQUIRE(a.owner_before(wb) != wb.owner_before(a));

    glox::hash_map<glox::shared_ptr<pair_holder>, int> map;
    REQUIRE_FALSE(map.insert(a, 100).has_val());
    REQUIRE_FALSE(map.insert(b, 200).has_val());
    REQUIRE(map.at(a).has_val());
    REQUIRE(map.at(a).val() == 100);
    REQUIRE(map.at(b).val() == 200);
}

TEST_CASE("shared_ptr and weak_ptr concurrent lock and copy stress test")
{
    alloc_tracker::reset_counters();
    alloc_stats stats;
    tracking_allocator<alloc_tracker> alloc(&stats);

    {
        auto root = glox::allocate_shared<alloc_tracker>(alloc, 1234);
        glox::weak_ptr<alloc_tracker, tracking_allocator<alloc_tracker>> wp
            = root;

        constexpr int num_threads = 6;
        constexpr int iters = 2000;
        std::vector<std::thread> threads;
        threads.reserve(num_threads);

        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([&, t]() {
                for (int i = 0; i < iters; ++i) {
                    if (t % 2 == 0) {
                        auto copy = root;
                        REQUIRE(copy->value == 1234);
                    } else {
                        auto locked = wp.lock();
                        if (!locked.is_null()) {
                            REQUIRE(locked->value == 1234);
                        }
                    }
                }
            });
        }

        for (auto& th : threads) {
            th.join();
        }

        REQUIRE(root.use_count() == 1);
        REQUIRE(alloc_tracker::dtor_counter == 0);
    }

    REQUIRE(alloc_tracker::dtor_counter == 1);
    REQUIRE(stats.live_allocs == 0);
    REQUIRE(stats.total_allocs == 1);
    REQUIRE(stats.total_deallocs == 1);
}

TEST_CASE("weak_ptr concurrent lock during last shared_ptr release")
{
    alloc_stats stats;
    tracking_allocator<int> alloc(&stats);

    for (int round = 0; round < 300; ++round) {
        auto sp = glox::allocate_shared<int>(alloc, round);
        glox::weak_ptr<int, tracking_allocator<int>> wp = sp;

        std::thread releaser([&]() { sp.reset(); });
        std::thread locker([&]() {
            for (int i = 0; i < 16; ++i) {
                auto locked = wp.lock();
                if (!locked.is_null()) {
                    REQUIRE(*locked == round);
                }
            }
        });

        releaser.join();
        locker.join();
        REQUIRE(wp.expired());
    }

    REQUIRE(stats.live_allocs == 0);
    REQUIRE(stats.total_allocs == 300);
    REQUIRE(stats.total_deallocs == 300);
}
