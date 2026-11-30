#include "check.h"

#include <cstring>

int main(int argc, char **argv)
{
    const char *filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    for (const auto &c : check::registry()) {
        if (filter && !std::strstr(c.name, filter)) continue;
        const int before = check::failures();
        c.fn();
        ++run;
        if (check::failures() != before) std::cerr << "  in test " << c.name << "\n";
    }
    std::cerr << run << " tests, " << check::failures() << " failed checks\n";
    return check::failures() == 0 ? 0 : 1;
}
