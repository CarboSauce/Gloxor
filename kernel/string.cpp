#include <stddef.h>
#include <stdint.h>

extern "C"
{
void* memset(void* dst, int val, size_t size)
{
    auto* mems = (uint8_t*)dst;
    for (size_t i = 0; i < size; ++i) {
        mems[i] = val;
    }
    return dst;
}

void* memcpy(void* __restrict__ dst, void const* __restrict__ src, size_t size)
{
    auto* d = (uint8_t*)dst;
    auto const* s = (uint8_t const*)src;
    for (size_t i = 0; i < size; ++i) {
        d[i] = s[i];
    }
    return d;
}

int memcmp(
    void const* __restrict__ lhs,
    void const* __restrict__ rhs,
    size_t count
)
{
    auto* l = (uint8_t const*)lhs;
    auto const* r = (uint8_t const*)rhs;
    for (size_t i = 0; i < count; ++i) {
        if (l[i] == r[i])
            continue;
        else if (l[i] > r[i])
            return 1;
        else
            return -1;
    }
    return 0;
}

size_t strlen(char const* str)
{
    size_t acm = 0;
    for (; str[acm] != 0; ++acm)
        ;
    return acm;
}

void* memmove(void* dest, void const* src, size_t len)
{
    char* d = (char*)dest;
    char const* s = (char*)src;
    if (d < s)
        while (len--)
            *d++ = *s++;
    else {
        char const* lasts = s + (len - 1);
        char* lastd = d + (len - 1);
        while (len--)
            *lastd-- = *lasts--;
    }
    return dest;
}
}
