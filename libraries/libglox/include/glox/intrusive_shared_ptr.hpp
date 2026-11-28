#pragma once
#ifndef USE_MODULES
#include "alloc.hpp"
#include "detail/memory.hpp"
#include "detail/moveutils.hpp"
#include "hash.hpp"
#include "metaprog.hpp"
#include "option.hpp"
#include "shared_ptr.hpp"
#include <atomic>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#endif

#include "assert.hpp"

namespace glox {
GLOX_BEGIN_EXPORT

struct ref_node
{
    std::atomic<std::size_t> count { 0 };

    constexpr ref_node() noexcept = default;

    // Copying or moving a host object does not transfer its reference count.
    ref_node(ref_node const&) noexcept { }
    ref_node& operator=(ref_node const&) noexcept
    {
        return *this;
    }
    ref_node(ref_node&&) noexcept { }
    ref_node& operator=(ref_node&&) noexcept
    {
        return *this;
    }
};

struct adopt_ref_t
{
    explicit adopt_ref_t() = default;
};

inline constexpr adopt_ref_t adopt_ref { };

namespace detail {

    struct default_ref_hook_t
    {
        constexpr bool operator==(default_ref_hook_t const&) const = default;
    };

    inline constexpr default_ref_hook_t default_ref_hook { };

    template <typename T>
    concept has_default_ref_node = requires(T* p) {
        { p->ref_node } -> std::convertible_to<ref_node const&>;
    };

    template <typename T>
    concept has_adl_intrusive_ref = requires(T* p) {
        intrusive_add_ref(p);
        intrusive_release(p);
    };

    template <typename T>
    concept has_adl_intrusive_use_count = requires(T const* p) {
        { intrusive_use_count(p) } -> std::convertible_to<std::size_t>;
    };

    template <typename Arg>
    concept intrusive_ptr_reserved_arg
        = std::same_as<std::remove_cvref_t<Arg>, std::nullptr_t>
       || std::same_as<std::remove_cvref_t<Arg>, in_place_t>
       || std::same_as<std::remove_cvref_t<Arg>, adopt_ref_t>;

    template <typename T>
    struct is_intrusive_shared_ptr : std::false_type
    { };

} // namespace detail

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator
    = glox::default_allocator<detail::shared_alloc_elem_t<T>>,
    auto NodePtr = detail::default_ref_hook
>
class intrusive_shared_ptr;

namespace detail {

    template <typename T, typename Alloc, auto NodePtr>
    struct is_intrusive_shared_ptr<intrusive_shared_ptr<T, Alloc, NodePtr>>
        : std::true_type
    { };

} // namespace detail

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator,
    auto NodePtr
>
class intrusive_shared_ptr
{
    static_assert(
        !std::is_array_v<T>,
        "intrusive_shared_ptr does not support array types T[]"
    );

    T* ptr_ = nullptr;
    [[no_unique_address]] Allocator alloc_ { };

    template <
        typename U,
        glox::allocator<detail::shared_alloc_elem_t<U>> OtherAlloc,
        auto OtherNodePtr
    >
    friend class intrusive_shared_ptr;

    static constexpr bool uses_default_hook = std::same_as<
        std::remove_cvref_t<decltype(NodePtr)>,
        detail::default_ref_hook_t
    >;

    static void add_ref(T* p) noexcept
    {
        if (p == nullptr) {
            return;
        }
        if constexpr (!uses_default_hook) {
            (const_cast<std::remove_cv_t<T>*>(p)->*NodePtr)
                .count.fetch_add(1, std::memory_order_relaxed);
        } else if constexpr (detail::has_default_ref_node<T>) {
            const_cast<std::remove_cv_t<T>*>(p)->ref_node.count.fetch_add(
                1, std::memory_order_relaxed
            );
        } else {
            static_assert(
                detail::has_adl_intrusive_ref<T>,
                "T must define a `glox::ref_node ref_node` member, pass a "
                "member pointer, or provide ADL intrusive_add_ref / "
                "intrusive_release"
            );
            intrusive_add_ref(p);
        }
    }

    static void release(T* p, Allocator& alloc) noexcept
    {
        if (p == nullptr) {
            return;
        }
        if constexpr (!uses_default_hook) {
            if ((const_cast<std::remove_cv_t<T>*>(p)->*NodePtr)
                    .count.fetch_sub(1, std::memory_order_acq_rel)
                == 1) {
                destroy_with_alloc(p, alloc);
            }
        } else if constexpr (detail::has_default_ref_node<T>) {
            if (const_cast<std::remove_cv_t<T>*>(p)->ref_node.count.fetch_sub(
                    1, std::memory_order_acq_rel
                )
                == 1) {
                destroy_with_alloc(p, alloc);
            }
        } else {
            static_assert(
                detail::has_adl_intrusive_ref<T>,
                "T must define a `glox::ref_node ref_node` member, pass a "
                "member pointer, or provide ADL intrusive_add_ref / "
                "intrusive_release"
            );
            intrusive_release(p);
        }
    }

    static void destroy_with_alloc(T* p, Allocator& alloc) noexcept
    {
        using RawT = std::remove_cv_t<T>;
        auto* raw = const_cast<RawT*>(p);
        raw->~RawT();
        auto raw_alloc = rebind_alloc<RawT>(alloc);
        glox::dealloc(raw_alloc, raw, 1);
    }

    template <typename... Args>
    void init_inplace(Args&&... args)
    {
        using RawT = std::remove_cv_t<T>;
        auto raw_alloc = rebind_alloc<RawT>(alloc_);
        RawT* mem = glox::alloc_uninitialized<RawT>(raw_alloc, 1).ptr;
        if (mem == nullptr) {
            return;
        }
        ::new (static_cast<void*>(mem)) RawT(FORWARD(args)...);
        ptr_ = mem;
        add_ref(ptr_);
    }

public:
    using allocator = Allocator;
    using allocator_type = Allocator;
    using element_type = T;
    using reference = T&;
    using pointer = T*;

    constexpr intrusive_shared_ptr() noexcept = default;

    constexpr intrusive_shared_ptr(std::nullptr_t) noexcept { }

    explicit intrusive_shared_ptr(T* p) noexcept
        : ptr_(p)
    {
        add_ref(ptr_);
    }

    intrusive_shared_ptr(T* p, adopt_ref_t) noexcept
        : ptr_(p)
    {
    }

    explicit intrusive_shared_ptr(T* p, Allocator const& alloc) noexcept
        : ptr_(p)
        , alloc_(alloc)
    {
        add_ref(ptr_);
    }

    intrusive_shared_ptr(T* p, adopt_ref_t, Allocator const& alloc) noexcept
        : ptr_(p)
        , alloc_(alloc)
    {
    }

    template <typename... Args>
        requires(!std::is_abstract_v<T>) && std::constructible_from<T, Args...>
    explicit intrusive_shared_ptr(in_place_t, Args&&... args)
    {
        init_inplace(FORWARD(args)...);
    }

    template <typename... Args>
        requires(!std::is_abstract_v<T>) && std::constructible_from<T, Args...>
    explicit intrusive_shared_ptr(
        Allocator const& alloc,
        in_place_t,
        Args&&... args
    )
        : alloc_(alloc)
    {
        init_inplace(FORWARD(args)...);
    }

    template <typename... Args>
        requires(!std::is_abstract_v<T>) && (sizeof...(Args) > 0)
             && (sizeof...(Args) != 1
                 || ((!detail::intrusive_ptr_reserved_arg<Args>
                         && !detail::is_intrusive_shared_ptr<
                             std::remove_cvref_t<Args>
                         >::value
                         && !std::convertible_to<Args, T*>)
                     && ...))
             && std::constructible_from<T, Args...>
    intrusive_shared_ptr(Args&&... args)
        : intrusive_shared_ptr(in_place, FORWARD(args)...)
    {
    }

    intrusive_shared_ptr(intrusive_shared_ptr const& other) noexcept
        : ptr_(other.ptr_)
        , alloc_(other.alloc_)
    {
        add_ref(ptr_);
    }

    template <typename U, typename OtherAlloc, auto OtherNodePtr>
        requires std::convertible_to<U*, T*>
    intrusive_shared_ptr(
        intrusive_shared_ptr<U, OtherAlloc, OtherNodePtr> const& other
    ) noexcept
        : ptr_(other.ptr_)
        , alloc_(rebind_alloc<detail::shared_alloc_elem_t<T>>(other.alloc_))
    {
        add_ref(ptr_);
    }

    constexpr intrusive_shared_ptr(intrusive_shared_ptr&& other) noexcept
        : ptr_(glox::exchange(other.ptr_, nullptr))
        , alloc_(RVALUE(other.alloc_))
    {
    }

    template <typename U, typename OtherAlloc, auto OtherNodePtr>
        requires std::convertible_to<U*, T*>
    constexpr intrusive_shared_ptr(
        intrusive_shared_ptr<U, OtherAlloc, OtherNodePtr>&& other
    ) noexcept
        : ptr_(glox::exchange(other.ptr_, nullptr))
        , alloc_(
              rebind_alloc<detail::shared_alloc_elem_t<T>>(RVALUE(other.alloc_))
          )
    {
    }

    ~intrusive_shared_ptr() noexcept
    {
        release(ptr_, alloc_);
        ptr_ = nullptr;
    }

    intrusive_shared_ptr& operator=(intrusive_shared_ptr const& other) noexcept
    {
        intrusive_shared_ptr(other).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc, auto OtherNodePtr>
        requires std::convertible_to<U*, T*>
    intrusive_shared_ptr& operator=(
        intrusive_shared_ptr<U, OtherAlloc, OtherNodePtr> const& other
    ) noexcept
    {
        intrusive_shared_ptr(other).swap(*this);
        return *this;
    }

    intrusive_shared_ptr& operator=(intrusive_shared_ptr&& other) noexcept
    {
        intrusive_shared_ptr(RVALUE(other)).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc, auto OtherNodePtr>
        requires std::convertible_to<U*, T*>
    intrusive_shared_ptr& operator=(
        intrusive_shared_ptr<U, OtherAlloc, OtherNodePtr>&& other
    ) noexcept
    {
        intrusive_shared_ptr(RVALUE(other)).swap(*this);
        return *this;
    }

    intrusive_shared_ptr& operator=(std::nullptr_t) noexcept
    {
        reset();
        return *this;
    }

    template <typename... Args>
        requires(!std::is_abstract_v<T>) && std::constructible_from<T, Args...>
    [[nodiscard]] static glox::option<intrusive_shared_ptr> create(
        Args&&... args
    )
    {
        intrusive_shared_ptr val(in_place, FORWARD(args)...);
        if (val.is_null()) {
            return { };
        }
        return val;
    }

    [[nodiscard]] constexpr bool is_null() const noexcept
    {
        return ptr_ == nullptr;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept
    {
        return ptr_ != nullptr;
    }

    [[nodiscard]] constexpr auto get_allocator() const noexcept
    {
        return alloc_;
    }

    [[nodiscard]] constexpr pointer get_ptr() const noexcept
    {
        return ptr_;
    }

    [[nodiscard]] constexpr glox::option<T&> get() const noexcept
    {
        if (ptr_ != nullptr) {
            return *ptr_;
        }
        return { };
    }

    [[nodiscard]] constexpr reference operator*() const noexcept
    {
        GLOX_ASSERT(ptr_ != nullptr);
        return *ptr_;
    }

    [[nodiscard]] constexpr pointer operator->() const noexcept
    {
        GLOX_ASSERT(ptr_ != nullptr);
        return ptr_;
    }

    [[nodiscard]] std::size_t use_count() const noexcept
    {
        if (ptr_ == nullptr) {
            return 0;
        }
        if constexpr (!uses_default_hook) {
            return (ptr_->*NodePtr).count.load(std::memory_order_relaxed);
        } else if constexpr (detail::has_default_ref_node<T>) {
            return ptr_->ref_node.count.load(std::memory_order_relaxed);
        } else if constexpr (detail::has_adl_intrusive_use_count<T>) {
            return intrusive_use_count(ptr_);
        } else {
            return 0;
        }
    }

    [[nodiscard]] bool unique() const noexcept
    {
        return use_count() == 1;
    }

    void reset() noexcept
    {
        intrusive_shared_ptr().swap(*this);
    }

    void reset(T* p) noexcept
    {
        intrusive_shared_ptr(p, alloc_).swap(*this);
    }

    void reset(T* p, adopt_ref_t) noexcept
    {
        intrusive_shared_ptr(p, adopt_ref, alloc_).swap(*this);
    }

    [[nodiscard]] constexpr pointer detach() noexcept
    {
        return glox::exchange(ptr_, nullptr);
    }

    constexpr void swap(intrusive_shared_ptr& other) noexcept
    {
        using glox::swap;
        swap(ptr_, other.ptr_);
        swap(alloc_, other.alloc_);
    }

    friend constexpr void swap(
        intrusive_shared_ptr& a,
        intrusive_shared_ptr& b
    ) noexcept
    {
        a.swap(b);
    }
};

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator
    = glox::default_allocator<detail::shared_alloc_elem_t<T>>,
    auto NodePtr = detail::default_ref_hook,
    typename... Args
>
    requires(!std::is_array_v<T>) && (!std::is_abstract_v<T>)
         && std::constructible_from<T, Args...>
[[nodiscard]] intrusive_shared_ptr<T, Allocator, NodePtr> make_intrusive(
    Args&&... args
)
{
    return intrusive_shared_ptr<T, Allocator, NodePtr>(
        in_place, FORWARD(args)...
    );
}

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator,
    auto NodePtr = detail::default_ref_hook,
    typename... Args
>
    requires(!std::is_array_v<T>) && (!std::is_abstract_v<T>)
         && std::constructible_from<T, Args...>
[[nodiscard]] intrusive_shared_ptr<T, Allocator, NodePtr> allocate_intrusive(
    Allocator const& alloc,
    Args&&... args
)
{
    return intrusive_shared_ptr<T, Allocator, NodePtr>(
        alloc, in_place, FORWARD(args)...
    );
}

template <typename T, typename U, typename Alloc, auto NodePtr>
[[nodiscard]] auto static_pointer_cast(
    intrusive_shared_ptr<U, Alloc, NodePtr> const& r
) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    auto target_alloc
        = rebind_alloc<detail::shared_alloc_elem_t<T>>(r.get_allocator());
    return intrusive_shared_ptr<T, TargetAlloc, NodePtr>(
        static_cast<T*>(r.get_ptr()), target_alloc
    );
}

template <typename T, typename U, typename Alloc, auto NodePtr>
[[nodiscard]] auto const_pointer_cast(
    intrusive_shared_ptr<U, Alloc, NodePtr> const& r
) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    auto target_alloc
        = rebind_alloc<detail::shared_alloc_elem_t<T>>(r.get_allocator());
    return intrusive_shared_ptr<T, TargetAlloc, NodePtr>(
        const_cast<T*>(r.get_ptr()), target_alloc
    );
}

template <typename T, typename U, typename Alloc, auto NodePtr>
[[nodiscard]] auto dynamic_pointer_cast(
    intrusive_shared_ptr<U, Alloc, NodePtr> const& r
) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    if (auto* p = dynamic_cast<T*>(r.get_ptr())) {
        auto target_alloc
            = rebind_alloc<detail::shared_alloc_elem_t<T>>(r.get_allocator());
        return intrusive_shared_ptr<T, TargetAlloc, NodePtr>(p, target_alloc);
    }
    return intrusive_shared_ptr<T, TargetAlloc, NodePtr> { };
}

template <typename T1, typename A1, auto N1, typename T2, typename A2, auto N2>
    requires requires(T1* p1, T2* p2) { p1 == p2; }
[[nodiscard]] constexpr bool operator==(
    intrusive_shared_ptr<T1, A1, N1> const& a,
    intrusive_shared_ptr<T2, A2, N2> const& b
) noexcept
{
    return a.get_ptr() == b.get_ptr();
}

template <typename T, typename A, auto N>
[[nodiscard]] constexpr bool operator==(
    intrusive_shared_ptr<T, A, N> const& a,
    std::nullptr_t
) noexcept
{
    return a.get_ptr() == nullptr;
}

template <typename T1, typename A1, auto N1, typename T2, typename A2, auto N2>
    requires std::three_way_comparable_with<T1*, T2*>
[[nodiscard]] constexpr auto operator<=>(
    intrusive_shared_ptr<T1, A1, N1> const& a,
    intrusive_shared_ptr<T2, A2, N2> const& b
) noexcept
{
    return a.get_ptr() <=> b.get_ptr();
}

template <typename T, typename A, auto N>
[[nodiscard]] constexpr auto operator<=>(
    intrusive_shared_ptr<T, A, N> const& a,
    std::nullptr_t
) noexcept
{
    return a.get_ptr() <=> static_cast<T*>(nullptr);
}

template <typename T, typename Allocator, auto NodePtr>
struct hash<intrusive_shared_ptr<T, Allocator, NodePtr>>
{
    constexpr auto operator()(
        intrusive_shared_ptr<T, Allocator, NodePtr> const& p
    ) const noexcept
    {
        return reinterpret_cast<std::uintptr_t>(p.get_ptr());
    }
};

GLOX_END_EXPORT
} // namespace glox
