#ifndef GBA_UTIL_COMMON_H
#define GBA_UTIL_COMMON_H

/*
 * Shared includes/typedefs/macros used across modules.
 *
 * TEMPLATE ONLY: add fixed-width integer aliases, bit-manipulation helpers,
 * or cross-module constants here as the port progresses, instead of
 * duplicating them in every module.
 */

#include <stdint.h>
#include <stdbool.h>

static uint32_t to_pow2(uint32_t val) {
    val--;

    val |= (val >>  1);
    val |= (val >>  2);
    val |= (val >>  4);
    val |= (val >>  8);
    val |= (val >> 16);

    return val + 1;
}

#endif
