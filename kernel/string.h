#pragma once
#include <stddef.h>

constexpr inline size_t strlen(char const* str)
{
    return __builtin_strlen(str);
}

inline void* memcpy(void* dst, void const* src, size_t n)
{
    return __builtin_memcpy(dst, src, n);
}

inline void* memset(void* dst, int c, size_t n)
{
    return __builtin_memset(dst, c, n);
}

inline void* memmove(void* dst, void const* src, size_t n)
{
    return __builtin_memmove(dst, src, n);
}

inline int memcmp(void const* a, void const* b, size_t n)
{
    return __builtin_memcmp(a, b, n);
}

inline void* memchr(void const* ptr, int c, size_t n)
{
    return __builtin_memchr(ptr, c, n);
}

inline char* strcpy(char* dst, char const* src)
{
    return __builtin_strcpy(dst, src);
}

inline char* strncpy(char* dst, char const* src, size_t n)
{
    return __builtin_strncpy(dst, src, n);
}

inline char* strcat(char* dst, char const* src)
{
    return __builtin_strcat(dst, src);
}

inline char* strncat(char* dst, char const* src, size_t n)
{
    return __builtin_strncat(dst, src, n);
}

inline int strcmp(char const* a, char const* b)
{
    return __builtin_strcmp(a, b);
}

inline int strncmp(char const* a, char const* b, size_t n)
{
    return __builtin_strncmp(a, b, n);
}

inline char* strchr(char const* str, int c)
{
    return const_cast<char*>(__builtin_strchr(str, c));
}

inline char* strrchr(char const* str, int c)
{
    return const_cast<char*>(__builtin_strrchr(str, c));
}

inline size_t strspn(char const* str, char const* accept)
{
    return __builtin_strspn(str, accept);
}

inline size_t strcspn(char const* str, char const* reject)
{
    return __builtin_strcspn(str, reject);
}

inline char* strpbrk(char const* str, char const* accept)
{
    return const_cast<char*>(__builtin_strpbrk(str, accept));
}

inline char* strstr(char const* haystack, char const* needle)
{
    return const_cast<char*>(__builtin_strstr(haystack, needle));
}

inline int strcoll(char const* a, char const* b)
{
    return __builtin_strcmp(a, b);
}

size_t strxfrm(char* dst, char const* src, size_t n);

char* strtok(char* str, char const* delimiters);

char* strerror(int);
