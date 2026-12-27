#pragma once

// The few system calls the tests need, so one test source builds on macOS, Linux and Windows. Tests only.
#include <cstddef>
#include <cstdlib>

#if defined(_WIN32)
#include <malloc.h>  // _aligned_malloc
#include <process.h> // _getpid
#else
#include <unistd.h>
#endif

// Keeps the names of temporary files and shared segments apart between test runs.
inline int testProcessId() noexcept
{
#if defined(_WIN32)
    return _getpid();
#else
    return static_cast<int> (getpid());
#endif
}

// For the aligned operator new / delete of the allocation guards (the two go together on Windows).
inline void* testAlignedAlloc (std::size_t bytes, std::size_t alignment) noexcept
{
#if defined(_WIN32)
    return _aligned_malloc (bytes, alignment);
#else
    void* p = nullptr;
    return posix_memalign (&p, alignment, bytes) == 0 ? p : nullptr;
#endif
}

inline void testAlignedFree (void* p) noexcept
{
#if defined(_WIN32)
    _aligned_free (p);
#else
    std::free (p);
#endif
}
