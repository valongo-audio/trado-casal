// pazo-link list|pull|push (E78.2; Casal C136, Trado D144). See pazo_link.h. "make build" installs it in
// ~/Library/Application Support/Valongo Audio/bin/; PAZO_LIVE_DIR overrides the exchange folder, as in Pazo.
#include "pazo_link.h"

#include <charconv>
#include <cstdlib>

int main (int argc, char** argv)
{
    const std::string_view command = argc == 2 ? argv[1] : "";
    if (command == "--version")
    {
        const auto version = pazolink::quoted (PAZO_LINK_VERSION);
        std::printf ("{\"name\":\"pazo-link\",\"contract\":%d,\"version\":%s}\n", pazolink::kContract, version.c_str());
        return pazolink::kExitOk;
    }

    pazolink::Options options;
    if (command == "pull")
    {
        if (const char* timeout = std::getenv ("PAZO_LINK_PULL_TIMEOUT_MS"))
        {
            const std::string_view value (timeout);
            int ms = 0;
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars (value.data(), end, ms);
            if (parsed.ec != std::errc {} || parsed.ptr != end || ms < 1 || ms > 4000)
            {
                const auto error = pazolink::failure (pazolink::kExitError, "error",
                                                      "PAZO_LINK_PULL_TIMEOUT_MS must be an integer from 1 to 4000.");
                std::puts (error.json.c_str());
                return error.exitCode;
            }
            options.pullWaitMs = ms;
        }
    }

    char segment[linkbus::kMaxSegmentName + 1];
    if (linkbus::defaultSegmentName (segment))
        options.segment = segment;

    const char* live = std::getenv ("PAZO_LIVE_DIR");
    const char* home = std::getenv ("HOME");
    if (live != nullptr && live[0] != '\0')
        options.liveDir = live;
    else if (home != nullptr && home[0] != '\0')
        options.liveDir = std::string (home) + "/Library/Application Support/Valongo Audio/live";

    const auto result = pazolink::run (command, options);
    std::puts (result.json.c_str());
    return result.exitCode;
}
