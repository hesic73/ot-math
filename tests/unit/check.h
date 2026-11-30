// Minimal self-contained test harness (no external dependency).
#pragma once

#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace check {

struct Case {
    const char *name;
    std::function<void()> fn;
};

inline std::vector<Case> &registry()
{
    static std::vector<Case> r;
    return r;
}

inline int &failures()
{
    static int f = 0;
    return f;
}

struct Register {
    Register(const char *n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};

template <class T> auto show(const T &v)
{
    if constexpr (std::is_same_v<T, char32_t>) return static_cast<unsigned long>(v);
    else return v;
}

template <class A, class B>
void eq(const A &a, const B &b, const char *ea, const char *eb, const char *file, int line)
{
    if (!(a == b)) {
        ++failures();
        std::ostringstream os;
        os << file << ":" << line << ": CHECK_EQ(" << ea << ", " << eb << ")\n    got:      " << show(a)
           << "\n    expected: " << show(b) << "\n";
        std::cerr << os.str();
    }
}

}  // namespace check

#define CHECK_CAT2(a, b) a##b
#define CHECK_CAT(a, b) CHECK_CAT2(a, b)
#define TEST(name)                                                                     \
    static void CHECK_CAT(test_, name)();                                              \
    static check::Register CHECK_CAT(reg_, name)(#name, CHECK_CAT(test_, name));       \
    static void CHECK_CAT(test_, name)()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            ++check::failures();                                                       \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed\n"; \
        }                                                                              \
    } while (0)
#define CHECK_EQ(a, b) check::eq((a), (b), #a, #b, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, tol)                                                                              \
    do {                                                                                                   \
        double va_ = (a), vb_ = (b);                                                                       \
        if (!(va_ - vb_ <= (tol) && vb_ - va_ <= (tol))) {                                                 \
            ++check::failures();                                                                           \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_NEAR(" #a ", " #b ") got " << va_ << " vs " \
                      << vb_ << "\n";                                                                      \
        }                                                                                                  \
    } while (0)
