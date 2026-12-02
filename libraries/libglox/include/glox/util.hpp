#pragma once
#include "assert.hpp"

#ifndef USE_MODULES
#include "detail/moveutils.hpp"
#include "metaprog.hpp"
#include "type_traits"
#include "types.hpp"
#if defined(_LIBCPP_VERSION)
#include <__tuple/tuple_element.h>
#include <__tuple/tuple_size.h>
#else
#include <bits/utility.h>
#endif
#endif

namespace glox {
GLOX_BEGIN_EXPORT
template <typename T, typename U>
struct pair
{
    [[no_unique_address]] T first;
    [[no_unique_address]] U second;
    constexpr friend auto operator<=>(pair const&, pair const&) = default;
};

template <typename T>
struct vec2
{
    T x;
    T y;
    // constexpr friend auto operator<=>(const vec2&,const vec2&) = default;
};

template <typename T>
class span
{
    T* from;
    size_t size_;

public:
    using iterator = T*;
    constexpr span()
        : from(nullptr)
        , size_(0)
    {
    }
    constexpr span(T* from, T* to)
        : from(from)
        , size_(to - from)
    {
    }
    constexpr span(T* from, size_t size)
        : from(from)
        , size_(size)
    {
    }
    [[nodiscard]] constexpr iterator begin() const
    {
        return from;
    }
    [[nodiscard]] constexpr iterator end() const
    {
        return from + size_;
    }
    [[nodiscard]] constexpr size_t size() const
    {
        return size_;
    }
    constexpr T const& operator[](size_t i) const
    {
        GLOX_ASSERT(i < size(), "Span access out of bounds");
        return *(from + i);
    }
    constexpr T& operator[](size_t i)
    {
        return const_cast<T&>(static_cast<span<T> const&>(*this)[i]);
    }

    template <int I>
    friend constexpr auto get(span const& sp)
    {
        if constexpr (I == 0)
            return sp.from;
        if constexpr (I == 1)
            return sp.from + sp.size_;
    }
};
template <typename T>
struct less
{
    constexpr bool operator()(T const& l, T const& r)
    {
        return l < r;
    }
};
template <>
struct less<void>
{
    template <typename T, typename U>
    constexpr decltype(auto) operator()(T&& l, U&& r)
    {
        return FORWARD(l) < FORWARD(r);
    }
};
GLOX_END_EXPORT
} // namespace glox

namespace std {
GLOX_BEGIN_EXPORT

template <typename T>
struct tuple_size<glox::span<T>> : ::std::integral_constant<size_t, 2>
{ };
template <typename T>
struct tuple_element<0, glox::span<T>>
{
    using type = T*;
};
template <typename T>
struct tuple_element<1, glox::span<T>>
{
    using type = T*;
};

GLOX_END_EXPORT
} // namespace std
