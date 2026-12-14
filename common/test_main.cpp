#include "check.h"
#include <string_view>

int main (int argc, char** argv)
{
    std::size_t count = 0;
    for (const auto& c : tt::cases())
    {
        if (argc > 1 && std::string_view (argv[1]) != c.name)
            continue;

        ++count;
        const int before = tt::failures();
        std::printf ("[ RUN  ] %s\n", c.name);
        c.fn();
        std::printf ("[ %s ] %s\n", tt::failures() == before ? " OK " : "FAIL", c.name);
    }

    std::printf ("\n%zu tests, %d failed checks\n", count, tt::failures());
    return count > 0 && tt::failures() == 0 ? 0 : 1;
}
