#pragma once

#include "intrusive.hpp"
#include "intrusive_rb_tree.hpp"

#ifndef USE_MODULES
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <type_traits>
#endif

namespace glox {
GLOX_BEGIN_EXPORT

// Half-open interval [start, end) embedded intrusively in user objects
template <typename Addr = uintptr_t>
struct interval_tree_node
{
    rb_tree_node rb_node { };
    Addr start { };
    Addr end { };
    Addr max_end { };
};

namespace detail {
    template <auto Ptr>
    struct interval_node_traits;

    template <typename T, typename Addr, interval_tree_node<Addr> T::* Ptr>
    struct interval_node_traits<Ptr>
    {
        using object_type = T;
        using addr_type = Addr;
    };
} // namespace detail

// Augmented intrusive red-black interval tree storing half-open [start, end)
// ranges. Duplicate intervals are allowed; elements are ordered by (start, end)
template <
    typename T,
    auto NodePtr,
    typename Addr = typename detail::interval_node_traits<NodePtr>::addr_type
>
class intrusive_interval_tree
{
    using node_type = interval_tree_node<Addr>;
    using tree_type = intrusive_rb_tree<node_type, &node_type::rb_node>;

    static node_type* to_interval(rb_tree_node* n)
    {
        return tree_type::to_object(n);
    }

    static node_type const* to_interval(rb_tree_node const* n)
    {
        return tree_type::to_object(n);
    }

    static T* to_object(node_type* n)
    {
        return container_of(n, NodePtr);
    }

    static T const* to_object(node_type const* n)
    {
        return container_of(n, NodePtr);
    }

    struct interval_augment
    {
        static void compute(node_type* n)
        {
            Addr max = n->end;
            if (n->rb_node.left) {
                Addr lm = to_interval(n->rb_node.left)->max_end;
                if (lm > max) {
                    max = lm;
                }
            }
            if (n->rb_node.right) {
                Addr rm = to_interval(n->rb_node.right)->max_end;
                if (rm > max) {
                    max = rm;
                }
            }
            n->max_end = max;
        }

        static void rotate(rb_tree_node* old_root, rb_tree_node* new_root)
        {
            node_type* x = to_interval(old_root);
            node_type* y = to_interval(new_root);
            y->max_end = x->max_end;
            compute(x);
        }

        static void propagate(rb_tree_node* sentinel, rb_tree_node* n)
        {
            while (n and n != sentinel) {
                compute(to_interval(n));
                n = n->parent;
            }
        }
    };

    tree_type tree;

public:
    using value_type = T;
    using addr_type = Addr;
    using size_type = size_t;

    template <bool IsConst>
    class basic_iterator
    {
        using base_type = std::conditional_t<
            IsConst,
            typename tree_type::const_iterator,
            typename tree_type::iterator
        >;

    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = T;
        using difference_type = ptrdiff_t;
        using pointer = std::conditional_t<IsConst, T const*, T*>;
        using reference = std::conditional_t<IsConst, T const&, T&>;

        basic_iterator() = default;

        explicit basic_iterator(base_type it)
            : inner { it }
        {
        }

        template <
            bool OtherConst,
            typename = std::enable_if_t<IsConst and not OtherConst>
        >
        basic_iterator(basic_iterator<OtherConst> const& other)
            : inner { other.inner }
        {
        }

        reference operator*() const
        {
            return *to_object(&*inner);
        }

        pointer operator->() const
        {
            return to_object(&*inner);
        }

        basic_iterator& operator++()
        {
            ++inner;
            return *this;
        }

        basic_iterator operator++(int)
        {
            basic_iterator copy = *this;
            ++inner;
            return copy;
        }

        basic_iterator& operator--()
        {
            --inner;
            return *this;
        }

        basic_iterator operator--(int)
        {
            basic_iterator copy = *this;
            --inner;
            return copy;
        }

        friend bool operator==(basic_iterator const& a, basic_iterator const& b)
        {
            return a.inner == b.inner;
        }

        friend bool operator!=(basic_iterator const& a, basic_iterator const& b)
        {
            return a.inner != b.inner;
        }

    private:
        template <bool>
        friend class basic_iterator;
        friend class intrusive_interval_tree;

        base_type inner;
    };

    using iterator = basic_iterator<false>;
    using const_iterator = basic_iterator<true>;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    intrusive_interval_tree() = default;
    intrusive_interval_tree(intrusive_interval_tree const&) = delete;
    intrusive_interval_tree& operator=(intrusive_interval_tree const&) = delete;
    intrusive_interval_tree(intrusive_interval_tree&&) = default;
    intrusive_interval_tree& operator=(intrusive_interval_tree&&) = default;

    // capacity
    bool empty() const
    {
        return tree.empty();
    }

    size_t size() const
    {
        return tree.size();
    }

    // iteration
    iterator begin()
    {
        return iterator { tree.begin() };
    }

    const_iterator begin() const
    {
        return const_iterator { tree.begin() };
    }

    const_iterator cbegin() const
    {
        return begin();
    }

    iterator end()
    {
        return iterator { tree.end() };
    }

    const_iterator end() const
    {
        return const_iterator { tree.end() };
    }

    const_iterator cend() const
    {
        return end();
    }

    reverse_iterator rbegin()
    {
        return reverse_iterator { end() };
    }

    const_reverse_iterator rbegin() const
    {
        return const_reverse_iterator { end() };
    }

    reverse_iterator rend()
    {
        return reverse_iterator { begin() };
    }

    const_reverse_iterator rend() const
    {
        return const_reverse_iterator { begin() };
    }

    // modification
    iterator insert(T& value)
    {
        node_type& n = value.*NodePtr;
        GLOX_ASSERT(n.start <= n.end);
        n.max_end = n.end;

        rb_tree_node* parent = tree.end_node();
        rb_tree_node** link = tree.root_link();
        while (*link) {
            parent = *link;
            node_type const* cur = to_interval(parent);
            bool goes_left = n.start < cur->start
                          or (n.start == cur->start and n.end < cur->end);
            link = goes_left ? &parent->left : &parent->right;
        }
        return iterator {
            tree.insert_at(n, parent, link, interval_augment { })
        };
    }

    void erase(T& value)
    {
        tree.erase(value.*NodePtr, interval_augment { });
    }

    iterator erase(const_iterator pos)
    {
        GLOX_ASSERT(pos != end());
        node_type& n = const_cast<node_type&>(*pos.inner);
        iterator following { typename tree_type::iterator { &n.rb_node } };
        ++following;
        tree.erase(n, interval_augment { });
        return following;
    }

    template <typename Cb>
    void clear(Cb dispose)
    {
        tree.clear([&dispose](node_type* n) { dispose(to_object(n)); });
    }

    void clear()
    {
        tree.clear();
    }

    void swap(intrusive_interval_tree& other)
    {
        tree.swap(other.tree);
    }

    // lookup
    iterator find_at(Addr point)
    {
        return iterator { typename tree_type::iterator {
            find_at_node(point) } };
    }

    const_iterator find_at(Addr point) const
    {
        return const_iterator { typename tree_type::const_iterator {
            find_at_node(point) } };
    }

    iterator find_overlap(Addr start, Addr end)
    {
        return iterator { typename tree_type::iterator {
            find_overlap_node(start, end) } };
    }

    const_iterator find_overlap(Addr start, Addr end) const
    {
        return const_iterator { typename tree_type::const_iterator {
            find_overlap_node(start, end) } };
    }

    bool overlaps(Addr start, Addr end) const
    {
        return find_overlap_node(start, end) != tree.end_node();
    }

    // First interval with interval.start >= start
    iterator lower_bound(Addr start)
    {
        return iterator { typename tree_type::iterator {
            lower_bound_node(start) } };
    }

    const_iterator lower_bound(Addr start) const
    {
        return const_iterator { typename tree_type::const_iterator {
            lower_bound_node(start) } };
    }

    // Calls cb(T&) for every interval overlapping [start, end) in sorted order
    template <typename Cb>
    void for_each_overlap(Addr start, Addr end, Cb&& cb)
    {
        if (start < end) {
            for_each_overlap_node<false>(tree.root_node(), start, end, cb);
        }
    }

    template <typename Cb>
    void for_each_overlap(Addr start, Addr end, Cb&& cb) const
    {
        if (start < end) {
            for_each_overlap_node<true>(tree.root_node(), start, end, cb);
        }
    }

    // Checks RB invariants, (start, end) ordering, and max_end augmentation
    bool verify() const
    {
        if (not tree.verify()) {
            return false;
        }
        node_type const* prev = nullptr;
        for (node_type const& n : tree) {
            if (n.start > n.end) {
                return false;
            }
            if (prev
                and (n.start < prev->start
                    or (n.start == prev->start and n.end < prev->end))) {
                return false;
            }
            prev = &n;
        }
        return verify_max_end(tree.root_node());
    }

private:
    rb_tree_node* find_at_node(Addr point) const
    {
        rb_tree_node* cur = tree.root_node();
        while (cur) {
            node_type const* iv = to_interval(cur);
            if (iv->start <= point and point < iv->end) {
                return cur;
            }
            if (cur->left and to_interval(cur->left)->max_end > point) {
                cur = cur->left;
            } else if (iv->start <= point) {
                cur = cur->right;
            } else {
                return tree.end_node();
            }
        }
        return tree.end_node();
    }

    rb_tree_node* find_overlap_node(Addr start, Addr end) const
    {
        if (start >= end) {
            return tree.end_node();
        }
        rb_tree_node* cur = tree.root_node();
        while (cur) {
            node_type const* iv = to_interval(cur);
            if (iv->start < end and start < iv->end) {
                return cur;
            }
            if (cur->left and to_interval(cur->left)->max_end > start) {
                cur = cur->left;
            } else if (iv->start < end) {
                cur = cur->right;
            } else {
                return tree.end_node();
            }
        }
        return tree.end_node();
    }

    rb_tree_node* lower_bound_node(Addr start) const
    {
        rb_tree_node* cur = tree.root_node();
        rb_tree_node* result = tree.end_node();
        while (cur) {
            if (to_interval(cur)->start >= start) {
                result = cur;
                cur = cur->left;
            } else {
                cur = cur->right;
            }
        }
        return result;
    }

    template <bool IsConst, typename Cb>
    void for_each_overlap_node(
        rb_tree_node* n,
        Addr start,
        Addr end,
        Cb&& cb
    ) const
    {
        if (not n) {
            return;
        }
        node_type* iv = to_interval(n);
        if (n->left and to_interval(n->left)->max_end > start) {
            for_each_overlap_node<IsConst>(n->left, start, end, cb);
        }
        if (iv->start < end and start < iv->end) {
            using ref = std::conditional_t<IsConst, T const&, T&>;
            cb(static_cast<ref>(*to_object(iv)));
        }
        if (n->right and iv->start < end) {
            for_each_overlap_node<IsConst>(n->right, start, end, cb);
        }
    }

    static bool verify_max_end(rb_tree_node const* n)
    {
        if (not n) {
            return true;
        }
        node_type const* iv = to_interval(n);
        Addr expected = iv->end;
        if (n->left) {
            Addr lm = to_interval(n->left)->max_end;
            if (lm > expected) {
                expected = lm;
            }
        }
        if (n->right) {
            Addr rm = to_interval(n->right)->max_end;
            if (rm > expected) {
                expected = rm;
            }
        }
        return iv->max_end == expected and verify_max_end(n->left)
           and verify_max_end(n->right);
    }
};

GLOX_END_EXPORT
} // namespace glox
