#pragma once
#include "detail/movesem.hpp"

#ifndef USE_MODULES
#include <cstddef>
#include <initializer_list>
#include <type_traits>
#endif

namespace glox {
GLOX_BEGIN_EXPORT
template <typename T, T... I>
struct integer_sequence
{
    using value_type = T;
    static constexpr auto size()
    {
        return sizeof...(I);
    }
};
template <std::size_t... I>
using index_sequence = integer_sequence<std::size_t, I...>;

template <std::size_t I>
using make_index_sequence =
#if __has_builtin(__make_integer_seq)
    __make_integer_seq<integer_sequence, std::size_t, I>;
#else
    index_sequence<__integer_pack(I)...>;
#endif
template <class... T>
using index_sequence_for = make_index_sequence<sizeof...(T)>;

template <typename T>
constexpr T* launder(T* p) noexcept
{
    return __builtin_launder(p);
}
template <typename T>
using fast_param_t = std::conditional_t<
    std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(void*) * 2,
    T,
    T&&
>;

template <typename Test, template <typename...> class Templ>
struct is_specialization : std::false_type
{ };

template <template <typename...> class Templ, typename... Args>
struct is_specialization<Templ<Args...>, Templ> : std::true_type
{ };

template <class From, class To>
concept convertible_to = __is_convertible(From, To);

GLOX_END_EXPORT
} // namespace glox
