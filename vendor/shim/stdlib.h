#ifndef SASY_SHIM_STDLIB_H
#define SASY_SHIM_STDLIB_H
#include <stddef.h>
void *malloc(size_t n);
void free(void *p);
void abort(void);
#endif
