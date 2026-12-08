#include "../../header/prod/common.h"
#include "../../header/prod/security.h"

#ifndef MASKU_64BITXORGATTER
#define MASKU_64BITXORGATTER (0x1000 / sizeof(uint64_t))
#endif

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__)
#define IS_BIG_ENDIAN (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#elif defined(__BIG_ENDIAN__) || defined(_BIG_ENDIAN)
#define IS_BIG_ENDIAN 1
#else
#define IS_BIG_ENDIAN 0
#endif

// #define PREFIX_ROUTING

/*
 * Constant-time comparison of two buffers.
 *
 * Cast the input buffers to uint64_t* so the CPU can XOR 8 bytes
 * at a time instead of byte-by-byte. This is intentional type-punning.
 *
 * Because we access the same memory through both char* and uint64_t*,
 * this violates the C strict-aliasing rules. The project is therefore
 * compiled with -fno-strict-aliasing to make this defined behaviour
 * and prevent the optimizer from breaking the comparison.
 *
 * The loop always runs the full number of iterations a complete page
 * and accumulates differences with |= so the execution time does not
 * depend on the data.
 */
__attribute__((noinline, optimize("O0")))
int constant_time_compare(const char *input, size_t input_len, const char *compare_to, const char *andgattervec)
{
    #ifdef PREFIX_ROUTING
    const uint64_t *mask = (const uint64_t *)andgattervec;
    #else
    (void)andgattervec;
    #endif
    if (!input || input_len > 0xFFF) {
        input_len = 0;
    }
    char input_page[0x1000];
    assembly_zero_buf(input_page, sizeof(input_page));
    if (input_len > 0) {
        memcpy(input_page, input, input_len);
    }
    volatile uint64_t diff = 0;
    const uint64_t *a = (const uint64_t *)input_page;
    const uint64_t *b = (const uint64_t *)compare_to;
    for (size_t i = 0; i < MASKU_64BITXORGATTER; ++i) {
        #ifdef PREFIX_ROUTING
        volatile uint64_t va = a[i] & mask[i];
        volatile uint64_t vb = b[i] & mask[i];
        #else
        volatile uint64_t va = a[i];
        volatile uint64_t vb = b[i];
        #endif
        #if !IS_BIG_ENDIAN
        va = __builtin_bswap64(va);
        vb = __builtin_bswap64(vb);
        #endif
        diff |= (va ^ vb);
    }
    __asm__ __volatile__("" : : "r"(diff) : "memory");
    return (diff != 0);
}

/*
 * Reliably zeroes a buffer by writing full 64-bit registers at a time.
 * Precondition: len must be a multiple of 8 guaranteed by the caller.
 * Requires -fno-strict-aliasing (or equivalent) so the uint64_t aliasing is safe.
 */
__attribute__((noinline, noclone, optimize("O0"), used))
void assembly_zero_buf(void *buf, size_t len)
{
    volatile uint64_t *p = (volatile uint64_t *)buf;
    volatile uint64_t *const end = p + (len / 8);
    while (p < end) {
        *p++ = 0ULL;
    }
}
