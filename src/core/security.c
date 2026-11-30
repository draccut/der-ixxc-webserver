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
int constant_time_compare(const char *input, size_t input_len, const char *compare_to)
{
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
        volatile uint64_t va = a[i];
        volatile uint64_t vb = b[i];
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
 * Reliably zeroes a buffer in a way the compiler cannot optimise away.
 *
 * Mark the pointer as volatile and write every byte individually so the
 * store operations are actually emitted. This is important when the buffer
 * previously held sensitive data (keys, passwords, request paths, etc.).
 *
 * Attributes:
 *   noinline, noclone  – prevent inlining / cloning that could allow the
 *                        optimiser to remove the stores in the caller's context
 *   optimize("O0")     – disable optimisations for this function so the loop
 *                        is not rewritten or eliminated
 *   used               – keep the function even if the compiler thinks it is
 *                        unused
 */
__attribute__((noinline, noclone, optimize("O0"), used))
void assembly_zero_buf(void *buf, size_t len)
{
    volatile char *vol_buf_ptr = (volatile char *)buf;
    for (size_t vol_buf_ptr_index = 0; vol_buf_ptr_index < len; ++vol_buf_ptr_index) {
        vol_buf_ptr[vol_buf_ptr_index] = '\0';
    }
}

/*
 * Reliably zeroes a buffer by writing full 64-bit registers at a time.
 *
 * We cast the buffer to uint64_t* so the CPU can store 8 bytes per
 * iteration instead of one byte. This is intentional type-punning.
 *
 * Because the same memory is accessed through both char* and uint64_t*,
 * this violates the C strict-aliasing rules. The project is therefore
 * compiled with -fno-strict-aliasing to keep the behaviour defined and
 * prevent the optimiser from breaking the zeroing.
 *
 * Remaining bytes (when len is not a multiple of 8) are cleared
 * individually afterwards.
 *
 * Attributes:
 *   noinline, noclone  – prevent inlining/cloning that could allow the
 *                        optimiser to remove the stores
 *   optimize("O0")     – disable optimisations so the stores are not
 *                        rewritten or eliminated
 *   used               – keep the function even if it appears unreferenced
 */
__attribute__((noinline, noclone, optimize("O0"), used))
void assembly_zero_buf(void *buf, size_t len)
{
    volatile uint64_t *p64 = (volatile uint64_t *)buf;
    size_t n64 = len / 8;

    for (size_t i = 0; i < n64; ++i) {
        p64[i] = 0;
    }

    /* Clear any remaining bytes */
    volatile char *p8 = (volatile char *)buf + (n64 * 8);
    for (size_t i = 0; i < (len % 8); ++i) {
        p8[i] = '\0';
    }
}
