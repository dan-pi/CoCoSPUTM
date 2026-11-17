/* SPUTM-CoCo: CMOC keeps the C library in cmoc.h */
#ifndef SPUTM_STDLIB_H
#define SPUTM_STDLIB_H
#include <cmoc.h>

/* The engine supplies these in engine_bank.c, not CMOC's C library. */
void *malloc(size_t size);
void free(void *ptr);
#endif

