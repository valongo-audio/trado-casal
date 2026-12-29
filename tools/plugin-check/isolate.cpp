// Inserted into the checker (DYLD_INSERT_LIBRARIES): the plug-ins under test meet on a Link segment of their own, never on
// the one of the running user session.

#include "Isolation.h"
#include "LinkBus.h"

#include <cstdarg>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

extern "C" __attribute__ ((used, visibility ("default"))) const int pluginCheckIsolation = 1;

namespace
{
int openIsolatedSegment (const char* name, int flags, ...)
{
    int mode = 0;

    if ((flags & O_CREAT) != 0) // only then does the caller pass a mode
    {
        va_list arguments;
        va_start (arguments, flags);
        mode = va_arg (arguments, int);
        va_end (arguments);
    }

    char own[linkbus::kMaxSegmentName + 1];

    if (std::strncmp (name, plugincheck::kLinkNamePrefix, std::strlen (plugincheck::kLinkNamePrefix)) == 0
        && linkbus::segmentName (own, plugincheck::kIsolatedPrefix, static_cast<uint32_t> (getpid())))
        name = own;

    return shm_open (name, flags, mode);
}

// dyld replaces every call to shm_open outside this library with the function above.
__attribute__ ((used, section ("__DATA,__interpose"))) const struct
{
    const void* replacement;
    const void* original;
} interpose[] { { reinterpret_cast<const void*> (&openIsolatedSegment), reinterpret_cast<const void*> (&shm_open) } };
} // namespace
