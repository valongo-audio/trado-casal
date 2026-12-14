// drummer_audit: the ear-audit tool of the Drummer. See docs/AUDIT.md.
//
//   drummer_audit --out <dir> [--style rock|house|file.json]... [--full] [--fills 0.5] [--bpm 100] [--repeats 2] [--guide kick:"X..x..x.X.x....."]
//
// Not part of the plugin: built only with -DTRADO_BUILD_DRUMMER_AUDIT=ON.

#include "DrummerAudit.h"

#include <iostream>

int main (int argc, char** argv)
{
    std::vector<std::string> args;

    for (int i = 1; i < argc; ++i)
        args.emplace_back (argv[i]);

    return trado::audit::runAuditMain (args, std::cout, std::cerr);
}
