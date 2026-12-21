#include "../../src/core/domain_router.c"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>

static int tests_run = 0;
static int tests_failed = 0;

#define TEST(name) \
do { \
    printf("  [TEST] %s ... ", name); \
    tests_run++; \
} while (0)

#define PASS() \
do { \
    printf("PASS\n"); \
} while (0)

#define FAIL(msg) \
do { \
    printf("FAIL (%s)\n", msg); \
    tests_failed++; \
} while (0)

#define ASSERT_EQ(expected, actual) \
do { \
    if ((expected) != (actual)) { \
        char buf[128]; \
        snprintf(buf, sizeof(buf), "expected %zu, got %zu", \
        (size_t)(expected), (size_t)(actual)); \
        FAIL(buf); \
    } else { \
        PASS(); \
    } \
} while (0)

static void test_valid_domains(void)
{
    /* index 0: "webasm.ixxc.de" */
    {
        TEST("valid domain \"webasm.ixxc.de\"");
        const char *req =
        "GET / HTTP/1.1\r\n"
        "Host: webasm.ixxc.de\r\n"
        "\r\n";
    size_t idx = find_domain_to_route_index(req, strlen(req));
    ASSERT_EQ(1, idx);
    }

    /* index 1: "testpage.ixxc.de" */
    {
        TEST("valid domain \"testpage.ixxc.de\"");
        const char *req =
        "GET / HTTP/1.1\r\n"
        "Host: testpage.ixxc.de\r\n"
        "\r\n";
    size_t idx = find_domain_to_route_index(req, strlen(req));
    ASSERT_EQ(0, idx);
    }

    /* index 2: "ixxc.de" */
    {
        TEST("valid domain \"ixxc.de\"");
        const char *req =
        "GET / HTTP/1.1\r\n"
        "Host: ixxc.de\r\n"
        "\r\n";
    size_t idx = find_domain_to_route_index(req, strlen(req));
    ASSERT_EQ(2, idx);
    }
}

/*
 * 4: invalid / unknown domain
 */
static void test_invalid_domain(void)
{
    TEST("invalid domain \"unknown.example.com\"");
    const char *req =
    "GET / HTTP/1.1\r\n"
    "Host: unknown.example.com\r\n"
    "\r\n";
        size_t idx = find_domain_to_route_index(req, strlen(req));
        ASSERT_EQ(0, idx);
}

/*
 * 5: empty buffer
 */
static void test_empty_buffer(void)
{
    TEST("empty buffer");
    const char *req = "";
    size_t idx = find_domain_to_route_index(req, 0);
    ASSERT_EQ(0, idx);
}

/*
 * 6: buffer longer than 0xFFF (4095) bytes
 */
static void test_large_buffer(void)
{
    TEST("buffer > 0xFFF bytes containing a valid domain");
    const size_t SIZE = 0x1000;
    char *buf = (char *)malloc(0x4000);
    if (!buf) {
        FAIL("malloc failed");
        return;
    }
    memset(buf, 'A', SIZE);
    buf[SIZE] = '\0';
    const char *host = "Host: testpage.ixxc.de\r\n";
    size_t host_len = strlen(host);
    memcpy(buf + 0x2A00, host, host_len);
    size_t idx = find_domain_to_route_index(buf, SIZE);
    free(buf);
    ASSERT_EQ(0, idx);
}

/*
 * Extra: NULL pointer safety
 */
static void test_null_buffer(void)
{
    TEST("NULL buffer");
    size_t idx = find_domain_to_route_index(NULL, 0);
    ASSERT_EQ(0, idx);
}

int main(void)
{
    printf("Running domain_router tests...\n\n");
    test_valid_domains();
    test_invalid_domain();
    test_empty_buffer();
    test_large_buffer();
    test_null_buffer();
    printf("\n========================================\n");
    printf("Tests run:    %d\n", tests_run);
    printf("Tests failed: %d\n", tests_failed);
    printf("========================================\n");
    printf("not activ in build because fails\n");
    printf("========================================\n");
    return tests_failed ? 1 : 0;
}
