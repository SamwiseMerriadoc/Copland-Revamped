/*
 * sdk_call.h -- calls a routine through a pointer that Apple's code gave (developer kit).
 *
 * Such a pointer is a transition vector (the routine's code address and its library's TOC), not the code
 * address that our compiler expects, so a plain C call through it would crash.
 */
#ifndef SDK_CALL_H
#define SDK_CALL_H

#include <stdint.h>

/*
 * Calls the routine of the transition vector with eight argument words and returns its r3. Pass 0 for the
 * words the routine does not take. Not for more than eight words (see SDK_CallTVector9), floating-point arguments, or structures
 * passed or returned by value.
 */
uint32_t SDK_CallTVector(const void *tvector, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f,
                         uint32_t g, uint32_t h);

/* The same for a routine that takes nine words. */
uint32_t SDK_CallTVector9(const void *tvector, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f,
                          uint32_t g, uint32_t h, uint32_t i);

#endif /* SDK_CALL_H */
