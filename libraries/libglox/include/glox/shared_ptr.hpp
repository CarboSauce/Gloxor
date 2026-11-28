#pragma once
#ifndef USE_MODULES
#include "alloc.hpp"
#include "detail/memory.hpp"
#include "detail/moveutils.hpp"
#include "hash.hpp"
#include "metaprog.hpp"
#include "option.hpp"
#include <atomic>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>
#endif

#include "assert.hpp"

namespace glox {
GLOX_BEGIN_EXPORT

namespace detail {

    template <typename T>
    using shared_alloc_elem_t = std::conditional_t<
        std::is_void_v<T>,
        unsigned char,
        std::remove_cv_t<std::remove_extent_t<T>>
    >;

    struct shared_ctrl_base
    {
        enum class ctrl_op : std::uint8_t
        {
            destroy_obj,
            dealloc_ctrl
        };

        using ctrl_op_fn = void (*)(shared_ctrl_base*, ctrl_op) noexcept;

        std::atomic<std::size_t> strong_count { 1 };
        // Starts at 1 to represent the collective strong ownership.
        std::atomic<std::size_t> weak_count { 1 };
        ctrl_op_fn op_fn { nullptr };

        constexpr explicit shared_ctrl_base(ctrl_op_fn fn) noexcept
            : op_fn(fn)
        {
        }

        void add_strong() noexcept
        {
            strong_count.fetch_add(1, std::memory_order_relaxed);
        }

        void add_weak() noexcept
        {
            weak_count.fetch_add(1, std::memory_order_relaxed);
        }

        bool try_add_strong() noexcept
        {
            std::size_t count = strong_count.load(std::memory_order_relaxed);
            while (count != 0) {
                if (strong_count.compare_exchange_weak(
                        count,
                        count + 1,
                        std::memory_order_acquire,
                        std::memory_order_relaxed
                    )) {
                    return true;
                }
            }
            return false;
        }

        void release_weak() noexcept
        {
            if (weak_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                op_fn(this, ctrl_op::dealloc_ctrl);
            }
        }

        void release_strong() noexcept
        {
            if (strong_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                op_fn(this, ctrl_op::destroy_obj);
                release_weak();
            }
        }
    };

    template <typename U, typename Allocator>
    struct inplace_ctrl : shared_ctrl_base
    {
        union
        {
            U value;
        };
        [[no_unique_address]] Allocator alloc;

        explicit inplace_ctrl(Allocator const& a) noexcept
            : shared_ctrl_base(&dispatch)
            , alloc(a)
        {
        }

        ~inplace_ctrl() noexcept { }

        static void dispatch(shared_ctrl_base* base, ctrl_op op) noexcept
        {
            auto* self = static_cast<inplace_ctrl*>(base);
            if (op == ctrl_op::destroy_obj) {
                using RawU = std::remove_cv_t<U>;
                const_cast<RawU*>(std::addressof(self->value))->~RawU();
                return;
            }
            auto ctrl_alloc = rebind_alloc<inplace_ctrl>(self->alloc);
            self->~inplace_ctrl();
            glox::dealloc(ctrl_alloc, self, 1);
        }
    };

} // namespace detail

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator
    = glox::default_allocator<detail::shared_alloc_elem_t<T>>
>
class shared_ptr;

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator
    = glox::default_allocator<detail::shared_alloc_elem_t<T>>
>
class weak_ptr;

namespace detail {

    template <typename T>
    struct is_shared_or_weak_ptr : std::false_type
    { };

    template <typename T, typename Alloc>
    struct is_shared_or_weak_ptr<shared_ptr<T, Alloc>> : std::true_type
    { };

    template <typename T, typename Alloc>
    struct is_shared_or_weak_ptr<weak_ptr<T, Alloc>> : std::true_type
    { };

    template <typename T>
    struct is_in_place_type_tag : std::false_type
    { };

    template <typename T>
    struct is_in_place_type_tag<in_place_type_t<T>> : std::true_type
    { };

    template <typename Arg>
    concept shared_ptr_reserved_arg
        = std::same_as<std::remove_cvref_t<Arg>, std::nullptr_t>
       or std::same_as<std::remove_cvref_t<Arg>, in_place_t>
       or is_in_place_type_tag<std::remove_cvref_t<Arg>>::value
       or is_shared_or_weak_ptr<std::remove_cvref_t<Arg>>::value;

} // namespace detail

template <typename T, glox::allocator<detail::shared_alloc_elem_t<T>> Allocator>
class shared_ptr
{
    static_assert(
        !std::is_array_v<T>,
        "shared_ptr does not support array types T[]"
    );

    T* ptr_ = nullptr;
    detail::shared_ctrl_base* ctrl_ = nullptr;

    template <
        typename U,
        glox::allocator<detail::shared_alloc_elem_t<U>> OtherAlloc
    >
    friend class shared_ptr;

    template <
        typename U,
        glox::allocator<detail::shared_alloc_elem_t<U>> OtherAlloc
    >
    friend class weak_ptr;

    constexpr shared_ptr(T* ptr, detail::shared_ctrl_base* ctrl) noexcept
        : ptr_(ptr)
        , ctrl_(ctrl)
    {
    }

    template <typename U, typename... Args>
    void init_inplace(Allocator const& alloc, Args&&... args)
    {
        using Ctrl = detail::inplace_ctrl<U, Allocator>;
        auto ctrl_alloc = rebind_alloc<Ctrl>(alloc);
        Ctrl* mem = glox::alloc_uninitialized<Ctrl>(ctrl_alloc, 1).ptr;
        if (mem == nullptr) {
            return;
        }
        ::new (static_cast<void*>(mem)) Ctrl(alloc);
        ::new (const_cast<void*>(
            static_cast<void const*>(std::addressof(mem->value))
        )) U(FORWARD(args)...);
        ptr_ = static_cast<T*>(std::addressof(mem->value));
        ctrl_ = mem;
    }

    void release() noexcept
    {
        if (ctrl_ != nullptr) {
            ctrl_->release_strong();
            ptr_ = nullptr;
            ctrl_ = nullptr;
        }
    }

public:
    using allocator = Allocator;
    using allocator_type = Allocator;
    using element_type = T;
    using reference = std::
        conditional_t<std::is_void_v<T>, void, std::add_lvalue_reference_t<T>>;
    using pointer = T*;
    using weak_type = weak_ptr<T, Allocator>;

    constexpr shared_ptr() noexcept = default;

    constexpr shared_ptr(std::nullptr_t) noexcept { }

    template <typename... Args>
        requires(!std::is_void_v<T>) && (!std::is_abstract_v<T>)
             && std::constructible_from<T, Args...>
    explicit shared_ptr(in_place_t, Args&&... args)
    {
        init_inplace<T>(Allocator { }, FORWARD(args)...);
    }

    template <typename... Args>
        requires(!std::is_void_v<T>) && (!std::is_abstract_v<T>)
             && std::constructible_from<T, Args...>
    explicit shared_ptr(Allocator const& alloc, in_place_t, Args&&... args)
    {
        init_inplace<T>(alloc, FORWARD(args)...);
    }

    template <typename U, typename... Args>
        requires std::convertible_to<U*, T*> && (!std::is_void_v<U>)
              && (!std::is_abstract_v<U>) && std::constructible_from<U, Args...>
    explicit shared_ptr(in_place_type_t<U>, Args&&... args)
    {
        init_inplace<U>(Allocator { }, FORWARD(args)...);
    }

    template <typename U, typename... Args>
        requires std::convertible_to<U*, T*> && (!std::is_void_v<U>)
              && (!std::is_abstract_v<U>) && std::constructible_from<U, Args...>
    explicit shared_ptr(
        Allocator const& alloc,
        in_place_type_t<U>,
        Args&&... args
    )
    {
        init_inplace<U>(alloc, FORWARD(args)...);
    }

    // Direct single-derived-value construction without slicing, matching
    // polybox
    template <typename U>
        requires(!std::is_void_v<T>) && (!detail::shared_ptr_reserved_arg<U>)
             && (!std::same_as<std::remove_cvref_t<U>, T>)
             && std::derived_from<std::remove_cvref_t<U>, T>
             && (!std::is_abstract_v<std::remove_cvref_t<U>>)
             && std::constructible_from<std::remove_cvref_t<U>, U>
    shared_ptr(U&& value)
        : shared_ptr(in_place_type<std::remove_cvref_t<U>>, FORWARD(value))
    {
    }

    // Direct in-place construction, matching box
    template <typename... Args>
        requires(!std::is_void_v<T>) && (!std::is_abstract_v<T>)
             && (sizeof...(Args) > 0)
             && (sizeof...(Args) != 1
                 || ((!detail::shared_ptr_reserved_arg<Args>
                         && !std::derived_from<std::remove_cvref_t<Args>, T>)
                     && ...))
             && std::constructible_from<T, Args...>
    shared_ptr(Args&&... args)
        : shared_ptr(in_place, FORWARD(args)...)
    {
    }

    shared_ptr(shared_ptr const& other) noexcept
        : ptr_(other.ptr_)
        , ctrl_(other.ctrl_)
    {
        if (ctrl_ != nullptr) {
            ctrl_->add_strong();
        }
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    shared_ptr(shared_ptr<U, OtherAlloc> const& other) noexcept
        : ptr_(other.ptr_)
        , ctrl_(other.ctrl_)
    {
        if (ctrl_ != nullptr) {
            ctrl_->add_strong();
        }
    }

    constexpr shared_ptr(shared_ptr&& other) noexcept
        : ptr_(glox::exchange(other.ptr_, nullptr))
        , ctrl_(glox::exchange(other.ctrl_, nullptr))
    {
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    constexpr shared_ptr(shared_ptr<U, OtherAlloc>&& other) noexcept
        : ptr_(glox::exchange(other.ptr_, nullptr))
        , ctrl_(glox::exchange(other.ctrl_, nullptr))
    {
    }

    // Aliasing constructors
    template <typename U, typename OtherAlloc>
    shared_ptr(
        shared_ptr<U, OtherAlloc> const& other,
        element_type* alias_ptr
    ) noexcept
        : ptr_(alias_ptr)
        , ctrl_(other.ctrl_)
    {
        if (ctrl_ != nullptr) {
            ctrl_->add_strong();
        }
    }

    template <typename U, typename OtherAlloc>
    constexpr shared_ptr(
        shared_ptr<U, OtherAlloc>&& other,
        element_type* alias_ptr
    ) noexcept
        : ptr_(alias_ptr)
        , ctrl_(glox::exchange(other.ctrl_, nullptr))
    {
        other.ptr_ = nullptr;
    }

    ~shared_ptr() noexcept
    {
        release();
    }

    shared_ptr& operator=(shared_ptr const& other) noexcept
    {
        shared_ptr(other).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    shared_ptr& operator=(shared_ptr<U, OtherAlloc> const& other) noexcept
    {
        shared_ptr(other).swap(*this);
        return *this;
    }

    shared_ptr& operator=(shared_ptr&& other) noexcept
    {
        shared_ptr(RVALUE(other)).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    shared_ptr& operator=(shared_ptr<U, OtherAlloc>&& other) noexcept
    {
        shared_ptr(RVALUE(other)).swap(*this);
        return *this;
    }

    shared_ptr& operator=(std::nullptr_t) noexcept
    {
        reset();
        return *this;
    }

    template <typename... Args>
        requires(!std::is_void_v<T>) && (!std::is_abstract_v<T>)
             && std::constructible_from<T, Args...>
    [[nodiscard]] static glox::option<shared_ptr> create(Args&&... args)
    {
        shared_ptr val(in_place, FORWARD(args)...);
        if (val.is_null()) {
            return { };
        }
        return val;
    }

    template <typename U = T, typename... Args>
        requires std::convertible_to<U*, T*> && (!std::is_void_v<U>)
              && (!std::is_abstract_v<U>) && std::constructible_from<U, Args...>
    [[nodiscard]] static glox::option<shared_ptr> make(Args&&... args)
    {
        shared_ptr val(in_place_type<U>, FORWARD(args)...);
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

    [[nodiscard]] constexpr pointer get_ptr() const noexcept
    {
        return ptr_;
    }

    template <typename U = T>
        requires(!std::is_void_v<U>) && std::same_as<U, T>
    [[nodiscard]] constexpr glox::option<U&> get() const noexcept
    {
        if (ptr_ != nullptr) {
            return *ptr_;
        }
        return { };
    }

    [[nodiscard]] constexpr reference operator*() const noexcept
        requires(!std::is_void_v<element_type>)
    {
        GLOX_ASSERT(ptr_ != nullptr);
        return *ptr_;
    }

    [[nodiscard]] constexpr pointer operator->() const noexcept
        requires(!std::is_void_v<element_type>)
    {
        GLOX_ASSERT(ptr_ != nullptr);
        return ptr_;
    }

    [[nodiscard]] std::size_t use_count() const noexcept
    {
        return ctrl_ != nullptr
                 ? ctrl_->strong_count.load(std::memory_order_relaxed)
                 : 0;
    }

    [[nodiscard]] bool unique() const noexcept
    {
        return use_count() == 1;
    }

    template <typename U, typename OtherAlloc>
    [[nodiscard]] bool owner_before(
        shared_ptr<U, OtherAlloc> const& other
    ) const noexcept
    {
        return ctrl_ < other.ctrl_;
    }

    template <typename U, typename OtherAlloc>
    [[nodiscard]] bool owner_before(
        weak_ptr<U, OtherAlloc> const& other
    ) const noexcept
    {
        return ctrl_ < other.ctrl_;
    }

    void reset() noexcept
    {
        shared_ptr().swap(*this);
    }

    constexpr void swap(shared_ptr& other) noexcept
    {
        using glox::swap;
        swap(ptr_, other.ptr_);
        swap(ctrl_, other.ctrl_);
    }

    friend constexpr void swap(shared_ptr& a, shared_ptr& b) noexcept
    {
        a.swap(b);
    }
};

template <typename T, glox::allocator<detail::shared_alloc_elem_t<T>> Allocator>
class weak_ptr
{
    static_assert(
        !std::is_array_v<T>,
        "weak_ptr does not support array types T[]"
    );

    T* ptr_ = nullptr;
    detail::shared_ctrl_base* ctrl_ = nullptr;

    template <
        typename U,
        glox::allocator<detail::shared_alloc_elem_t<U>> OtherAlloc
    >
    friend class shared_ptr;

    template <
        typename U,
        glox::allocator<detail::shared_alloc_elem_t<U>> OtherAlloc
    >
    friend class weak_ptr;

    void release() noexcept
    {
        if (ctrl_ != nullptr) {
            ctrl_->release_weak();
            ptr_ = nullptr;
            ctrl_ = nullptr;
        }
    }

public:
    using allocator = Allocator;
    using allocator_type = Allocator;
    using element_type = T;

    constexpr weak_ptr() noexcept = default;

    constexpr weak_ptr(std::nullptr_t) noexcept { }

    weak_ptr(weak_ptr const& other) noexcept
        : ptr_(other.ptr_)
        , ctrl_(other.ctrl_)
    {
        if (ctrl_ != nullptr) {
            ctrl_->add_weak();
        }
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    weak_ptr(weak_ptr<U, OtherAlloc> const& other) noexcept
    {
        if constexpr (std::same_as<std::remove_cv_t<U>, std::remove_cv_t<T>>) {
            ptr_ = other.ptr_;
            ctrl_ = other.ctrl_;
            if (ctrl_ != nullptr) {
                ctrl_->add_weak();
            }
        } else {
            // Lock briefly so derived-to-base adjustment is safe even with
            // virtual inheritance or concurrent destruction.
            auto locked = other.lock();
            if (!locked.is_null()) {
                ptr_ = locked.ptr_;
                ctrl_ = locked.ctrl_;
                ctrl_->add_weak();
            }
        }
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    weak_ptr(shared_ptr<U, OtherAlloc> const& other) noexcept
        : ptr_(other.ptr_)
        , ctrl_(other.ctrl_)
    {
        if (ctrl_ != nullptr) {
            ctrl_->add_weak();
        }
    }

    constexpr weak_ptr(weak_ptr&& other) noexcept
        : ptr_(glox::exchange(other.ptr_, nullptr))
        , ctrl_(glox::exchange(other.ctrl_, nullptr))
    {
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    weak_ptr(weak_ptr<U, OtherAlloc>&& other) noexcept
    {
        if constexpr (std::same_as<std::remove_cv_t<U>, std::remove_cv_t<T>>) {
            ptr_ = glox::exchange(other.ptr_, nullptr);
            ctrl_ = glox::exchange(other.ctrl_, nullptr);
        } else {
            auto locked = other.lock();
            if (!locked.is_null()) {
                ptr_ = locked.ptr_;
                ctrl_ = locked.ctrl_;
                ctrl_->add_weak();
            }
            other.reset();
        }
    }

    ~weak_ptr() noexcept
    {
        release();
    }

    weak_ptr& operator=(weak_ptr const& other) noexcept
    {
        weak_ptr(other).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    weak_ptr& operator=(weak_ptr<U, OtherAlloc> const& other) noexcept
    {
        weak_ptr(other).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    weak_ptr& operator=(shared_ptr<U, OtherAlloc> const& other) noexcept
    {
        weak_ptr(other).swap(*this);
        return *this;
    }

    weak_ptr& operator=(weak_ptr&& other) noexcept
    {
        weak_ptr(RVALUE(other)).swap(*this);
        return *this;
    }

    template <typename U, typename OtherAlloc>
        requires std::convertible_to<U*, T*>
    weak_ptr& operator=(weak_ptr<U, OtherAlloc>&& other) noexcept
    {
        weak_ptr(RVALUE(other)).swap(*this);
        return *this;
    }

    weak_ptr& operator=(std::nullptr_t) noexcept
    {
        reset();
        return *this;
    }

    [[nodiscard]] constexpr bool is_null() const noexcept
    {
        return ctrl_ == nullptr;
    }

    [[nodiscard]] std::size_t use_count() const noexcept
    {
        return ctrl_ != nullptr
                 ? ctrl_->strong_count.load(std::memory_order_relaxed)
                 : 0;
    }

    [[nodiscard]] bool expired() const noexcept
    {
        return use_count() == 0;
    }

    [[nodiscard]] shared_ptr<T, Allocator> lock() const noexcept
    {
        if (ctrl_ != nullptr && ctrl_->try_add_strong()) {
            return shared_ptr<T, Allocator>(ptr_, ctrl_);
        }
        return { };
    }

    [[nodiscard]] glox::option<shared_ptr<T, Allocator>>
    try_lock() const noexcept
    {
        auto sp = lock();
        if (sp.is_null()) {
            return { };
        }
        return sp;
    }

    template <typename U, typename OtherAlloc>
    [[nodiscard]] bool owner_before(
        weak_ptr<U, OtherAlloc> const& other
    ) const noexcept
    {
        return ctrl_ < other.ctrl_;
    }

    template <typename U, typename OtherAlloc>
    [[nodiscard]] bool owner_before(
        shared_ptr<U, OtherAlloc> const& other
    ) const noexcept
    {
        return ctrl_ < other.ctrl_;
    }

    void reset() noexcept
    {
        weak_ptr().swap(*this);
    }

    constexpr void swap(weak_ptr& other) noexcept
    {
        using glox::swap;
        swap(ptr_, other.ptr_);
        swap(ctrl_, other.ctrl_);
    }

    friend constexpr void swap(weak_ptr& a, weak_ptr& b) noexcept
    {
        a.swap(b);
    }
};

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator
    = glox::default_allocator<detail::shared_alloc_elem_t<T>>,
    typename... Args
>
    requires(!std::is_array_v<T>) && (!std::is_void_v<T>)
         && (!std::is_abstract_v<T>) && std::constructible_from<T, Args...>
[[nodiscard]] shared_ptr<T, Allocator> make_shared(Args&&... args)
{
    return shared_ptr<T, Allocator>(in_place, FORWARD(args)...);
}

template <
    typename T,
    glox::allocator<detail::shared_alloc_elem_t<T>> Allocator,
    typename... Args
>
    requires(!std::is_array_v<T>) && (!std::is_void_v<T>)
         && (!std::is_abstract_v<T>) && std::constructible_from<T, Args...>
[[nodiscard]] shared_ptr<T, Allocator> allocate_shared(
    Allocator const& alloc,
    Args&&... args
)
{
    return shared_ptr<T, Allocator>(alloc, in_place, FORWARD(args)...);
}

template <typename T, typename U, typename Alloc>
[[nodiscard]] auto static_pointer_cast(shared_ptr<U, Alloc> const& r) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    auto* p = static_cast<T*>(r.get_ptr());
    return shared_ptr<T, TargetAlloc>(r, p);
}

template <typename T, typename U, typename Alloc>
[[nodiscard]] auto const_pointer_cast(shared_ptr<U, Alloc> const& r) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    auto* p = const_cast<T*>(r.get_ptr());
    return shared_ptr<T, TargetAlloc>(r, p);
}

template <typename T, typename U, typename Alloc>
[[nodiscard]] auto dynamic_pointer_cast(shared_ptr<U, Alloc> const& r) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    if (auto* p = dynamic_cast<T*>(r.get_ptr())) {
        return shared_ptr<T, TargetAlloc>(r, p);
    }
    return shared_ptr<T, TargetAlloc> { };
}

template <typename T, typename U, typename Alloc>
[[nodiscard]] auto reinterpret_pointer_cast(
    shared_ptr<U, Alloc> const& r
) noexcept
{
    using TargetAlloc =
        typename Alloc::template rebind<detail::shared_alloc_elem_t<T>>::other;
    auto* p = reinterpret_cast<T*>(r.get_ptr());
    return shared_ptr<T, TargetAlloc>(r, p);
}

template <typename T1, typename A1, typename T2, typename A2>
    requires requires(T1* p1, T2* p2) { p1 == p2; }
[[nodiscard]] constexpr bool operator==(
    shared_ptr<T1, A1> const& a,
    shared_ptr<T2, A2> const& b
) noexcept
{
    return a.get_ptr() == b.get_ptr();
}

template <typename T, typename A>
[[nodiscard]] constexpr bool operator==(
    shared_ptr<T, A> const& a,
    std::nullptr_t
) noexcept
{
    return a.get_ptr() == nullptr;
}

template <typename T1, typename A1, typename T2, typename A2>
    requires std::three_way_comparable_with<T1*, T2*>
[[nodiscard]] constexpr auto operator<=>(
    shared_ptr<T1, A1> const& a,
    shared_ptr<T2, A2> const& b
) noexcept
{
    return a.get_ptr() <=> b.get_ptr();
}

template <typename T, typename A>
[[nodiscard]] constexpr auto operator<=>(
    shared_ptr<T, A> const& a,
    std::nullptr_t
) noexcept
{
    return a.get_ptr() <=> static_cast<T*>(nullptr);
}

template <typename T, typename Allocator>
struct hash<shared_ptr<T, Allocator>>
{
    constexpr auto operator()(shared_ptr<T, Allocator> const& p) const noexcept
    {
        return reinterpret_cast<std::uintptr_t>(p.get_ptr());
    }
};

GLOX_END_EXPORT
} // namespace glox
