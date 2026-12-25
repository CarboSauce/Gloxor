#ifndef USE_MODULES
#include "glox/interval_tree.hpp"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <random>
#include <vector>
#else
import std;
import glox;
#endif
#include "doctest.h"

using namespace glox;

namespace {
struct vma
{
    int id;
    interval_tree_node<uint64_t> node;

    vma(int i, uint64_t start, uint64_t end)
        : id { i }
        , node { { }, start, end, 0 }
    {
    }
};

using vma_tree = intrusive_interval_tree<vma, &vma::node>;

bool ranges_overlap(
    uint64_t a_start,
    uint64_t a_end,
    uint64_t b_start,
    uint64_t b_end
)
{
    return a_start < b_end and b_start < a_end;
}

std::vector<int> shuffled_indices(int count, unsigned seed)
{
    std::vector<int> order(count);
    for (int i = 0; i < count; ++i) {
        order[i] = i;
    }
    std::shuffle(order.begin(), order.end(), std::mt19937 { seed });
    return order;
}
} // namespace

TEST_CASE("interval_tree: empty")
{
    vma_tree tree;
    CHECK(tree.empty());
    CHECK_EQ(tree.size(), 0u);
    CHECK(tree.begin() == tree.end());
    CHECK(tree.rbegin() == tree.rend());
    CHECK(tree.find_at(0) == tree.end());
    CHECK(tree.find_overlap(0, 100) == tree.end());
    CHECK_FALSE(tree.overlaps(0, 100));
    CHECK(tree.lower_bound(0) == tree.end());
    int visited = 0;
    tree.for_each_overlap(0, 100, [&](vma&) { ++visited; });
    CHECK_EQ(visited, 0);
    CHECK(tree.verify());
}

TEST_CASE("interval_tree: basic point and overlap queries")
{
    vma a { 1, 0x1000, 0x3000 };
    vma b { 2, 0x3000, 0x5000 }; // adjacent, non-overlapping with a
    vma c { 3, 0x8000, 0xC000 };

    vma_tree tree;
    tree.insert(c);
    tree.insert(a);
    tree.insert(b);
    CHECK_EQ(tree.size(), 3u);
    CHECK(tree.verify());

    // Half-open [start, end) boundaries
    CHECK(tree.find_at(0x0FFF) == tree.end());
    CHECK_EQ(tree.find_at(0x1000)->id, 1);
    CHECK_EQ(tree.find_at(0x2FFF)->id, 1);
    CHECK_EQ(tree.find_at(0x3000)->id, 2);
    CHECK_EQ(tree.find_at(0x4FFF)->id, 2);
    CHECK(tree.find_at(0x5000) == tree.end());
    CHECK_EQ(tree.find_at(0x8000)->id, 3);
    CHECK(tree.find_at(0xC000) == tree.end());

    // Adjacent and empty ranges do not overlap
    CHECK_FALSE(tree.overlaps(0x0000, 0x1000));
    CHECK_FALSE(tree.overlaps(0x5000, 0x8000));
    CHECK_FALSE(tree.overlaps(0x2000, 0x2000));
    CHECK_FALSE(tree.overlaps(0x4000, 0x2000));
    CHECK(tree.overlaps(0x2FFF, 0x3001));
    CHECK_EQ(tree.find_overlap(0x2000, 0x3000)->id, 1);

    // lower_bound
    CHECK_EQ(tree.lower_bound(0x0000)->id, 1);
    CHECK_EQ(tree.lower_bound(0x1000)->id, 1);
    CHECK_EQ(tree.lower_bound(0x1001)->id, 2);
    CHECK_EQ(tree.lower_bound(0x3000)->id, 2);
    CHECK_EQ(tree.lower_bound(0x8001) == tree.end(), true);
}

TEST_CASE("interval_tree: overlapping and duplicate intervals")
{
    vma a { 1, 10, 50 };
    vma b { 2, 10, 20 };
    vma c { 3, 10, 50 }; // duplicate range
    vma d { 4, 15, 30 };
    vma e { 5, 40, 60 };

    vma_tree tree;
    tree.insert(a);
    tree.insert(b);
    tree.insert(c);
    tree.insert(d);
    tree.insert(e);
    CHECK(tree.verify());

    // Ordered by (start, end): b [10,20), a/c [10,50), d [15,30), e [40,60)
    std::vector<uint64_t> starts;
    for (vma const& v : tree) {
        starts.push_back(v.node.start);
    }
    CHECK(std::is_sorted(starts.begin(), starts.end()));
    CHECK_EQ(tree.begin()->id, 2);

    std::vector<int> hits;
    tree.for_each_overlap(25, 45, [&](vma& v) { hits.push_back(v.id); });
    std::sort(hits.begin(), hits.end());
    CHECK_EQ(hits, std::vector<int> { 1, 3, 4, 5 });

    // Erase by iterator returns the following element
    auto it = tree.begin();
    auto next = tree.erase(it);
    CHECK_EQ(next->node.start, 10u);
    CHECK_EQ(next->node.end, 50u);
    CHECK_EQ(tree.size(), 4u);
    CHECK(tree.verify());

    // Const queries
    vma_tree const& ctree = tree;
    CHECK(ctree.find_at(12) != ctree.cend());
    CHECK(ctree.find_overlap(45, 55) != ctree.cend());
    int chits = 0;
    ctree.for_each_overlap(0, 100, [&](vma const&) { ++chits; });
    CHECK_EQ(chits, 4);
}

TEST_CASE("interval_tree: move, swap, clear and reverse iteration")
{
    std::vector<vma> items;
    items.reserve(20);
    for (int i = 0; i < 20; ++i) {
        items.emplace_back(i, i * 10, i * 10 + 5);
    }

    vma_tree a;
    for (vma& v : items) {
        a.insert(v);
    }
    CHECK(a.verify());

    int expected = 19;
    bool rev_ok = true;
    for (auto it = a.rbegin(); it != a.rend(); ++it) {
        rev_ok &= it->id == expected--;
    }
    CHECK(rev_ok);

    vma_tree b { std::move(a) };
    CHECK(a.empty());
    CHECK(a.verify());
    CHECK_EQ(b.size(), 20u);
    CHECK(b.verify());

    a.swap(b);
    CHECK_EQ(a.size(), 20u);
    CHECK(b.empty());

    std::vector<int> disposed;
    a.clear([&](vma* v) { disposed.push_back(v->id); });
    CHECK(a.empty());
    CHECK(a.verify());
    CHECK_EQ(disposed.size(), 20u);
}

TEST_CASE("interval_tree: different address type")
{
    struct span
    {
        interval_tree_node<int> iv;
    };
    intrusive_interval_tree<span, &span::iv> tree;
    span s1 { { { }, -10, 5, 0 } };
    span s2 { { { }, 0, 10, 0 } };
    tree.insert(s1);
    tree.insert(s2);
    CHECK(tree.verify());
    CHECK(tree.find_at(-10) == tree.begin());
    CHECK(tree.find_at(-11) == tree.end());
    CHECK(tree.overlaps(-1, 1));
    CHECK_FALSE(tree.overlaps(10, 20));
}

TEST_CASE(
    "interval_tree: randomized insert, erase and queries match brute force"
)
{
    constexpr int k_count = 400;
    std::mt19937 rng { 1337 };

    std::vector<vma> pool;
    pool.reserve(k_count);
    for (int i = 0; i < k_count; ++i) {
        uint64_t s = rng() % 500;
        uint64_t len = (rng() % 80) + 1;
        pool.emplace_back(i, s, s + len);
    }

    vma_tree tree;
    std::vector<vma*> active;
    bool always_valid = true;
    bool queries_match = true;

    for (int i : shuffled_indices(k_count, 7)) {
        tree.insert(pool[i]);
        active.push_back(&pool[i]);
        always_valid &= tree.verify();
    }

    for (int q = 0; q < 200; ++q) {
        uint64_t p = rng() % 600;
        bool ref_at = false;
        for (vma* v : active) {
            if (v->node.start <= p and p < v->node.end) {
                ref_at = true;
                break;
            }
        }
        auto it_at = tree.find_at(p);
        queries_match &= (it_at != tree.end()) == ref_at;
        if (it_at != tree.end()) {
            queries_match &= it_at->node.start <= p and p < it_at->node.end;
        }

        uint64_t s = rng() % 600;
        uint64_t e = s + (rng() % 100);
        std::vector<int> ref_ids;
        for (vma* v : active) {
            if (ranges_overlap(v->node.start, v->node.end, s, e)) {
                ref_ids.push_back(v->id);
            }
        }
        std::sort(ref_ids.begin(), ref_ids.end());

        queries_match &= tree.overlaps(s, e) == not ref_ids.empty();

        std::vector<int> tree_ids;
        tree.for_each_overlap(s, e, [&](vma& v) { tree_ids.push_back(v.id); });
        std::sort(tree_ids.begin(), tree_ids.end());
        queries_match &= tree_ids == ref_ids;
    }

    // Erase all in another random order, verifying augmentation every step
    for (int i : shuffled_indices(k_count, 99)) {
        tree.erase(pool[i]);
        always_valid &= tree.verify();
    }

    CHECK(always_valid);
    CHECK(queries_match);
    CHECK(tree.empty());
}
