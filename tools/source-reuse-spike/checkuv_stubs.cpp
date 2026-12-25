#include "tier0/platform.h"
#include "tier0/dbg.h"
#include "tier0/memalloc.h"
#include "tier1/utlstring.h"
#include <cstdarg>
#include <cstdio>

// Test-only shims. The inverse-winding smoke does not allocate Source containers.
IMemAlloc* g_pMemAlloc = nullptr;
void CUtlString::Purge() {}

void Msg(tchar const* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stdout, fmt, args);
    va_end(args);
}

void Error(char const* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
}
