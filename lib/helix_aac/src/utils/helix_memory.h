#pragma once

#include <stdlib.h>

#ifndef helix_malloc
#define helix_malloc(sz) malloc(sz)
#endif

#ifndef helix_free
#define helix_free(ptr) free(ptr)
#endif
