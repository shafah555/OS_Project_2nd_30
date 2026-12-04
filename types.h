/* types.h - Basic type definitions */
#ifndef TYPES_H
#define TYPES_H

#ifdef HOST_TEST
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#else
typedef unsigned int   uint32_t;
typedef unsigned short uint16_t;
typedef unsigned char  uint8_t;
typedef int            int32_t;
typedef short          int16_t;
typedef char           int8_t;

typedef uint32_t       size_t;
typedef uint32_t       uintptr_t;

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L
typedef uint8_t        bool;
#define true           1
#define false          0
#endif

#define NULL           ((void*)0)
#endif

#endif