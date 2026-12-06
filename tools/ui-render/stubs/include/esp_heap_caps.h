#pragma once
#include <stdlib.h>
#define MALLOC_CAP_DEFAULT 0
#define MALLOC_CAP_8BIT 0
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_INTERNAL 0
static inline void* heap_caps_malloc(size_t n, unsigned caps) { (void)caps; return malloc(n); }
static inline void* heap_caps_calloc(size_t c, size_t n, unsigned caps) { (void)caps; return calloc(c, n); }
static inline void* heap_caps_realloc(void* p, size_t n, unsigned caps) { (void)caps; return realloc(p, n); }
static inline size_t heap_caps_get_free_size(unsigned caps) { (void)caps; return 1 << 20; }
static inline size_t heap_caps_get_largest_free_block(unsigned caps) { (void)caps; return 1 << 20; }
