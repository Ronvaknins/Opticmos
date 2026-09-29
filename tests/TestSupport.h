#pragma once

#include <cstdio>
#include <string>

namespace test {

inline int& failures() {
    static int n = 0;
    return n;
}

} // namespace test

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++test::failures();                                                        \
        }                                                                              \
    } while (0)

#define CHECK_EQ(a, b)                                                                                   \
    do {                                                                                                 \
        const auto& va_ = (a);                                                                           \
        const auto& vb_ = (b);                                                                           \
        if (!(va_ == vb_)) {                                                                             \
            std::fprintf(stderr, "%s:%d: CHECK_EQ failed: %s == %s\n", __FILE__, __LINE__, #a, #b);      \
            ++test::failures();                                                                          \
        }                                                                                                \
    } while (0)
