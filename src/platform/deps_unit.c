/* Single translation unit holding the header-only dependency implementations.
 * Memento must be included (and implemented) before suspenders — suspenders
 * allocates everything through it. Exactly one TU in the whole program may
 * define these macros. lagrange is all static-inline and needs no impl TU. */

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#define MEMENTO_IMPLEMENTATION
#include "memento.h"

#define SUSPENDERS_IMPLEMENTATION
#include "suspenders.h"
