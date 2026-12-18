#ifndef IXXC_ENDPOINTS_H
#define IXXC_ENDPOINTS_H

#include "build/conf/global.h"

#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <errno.h>

#define LINUX_STANDARD_PAGE 0x1000
#define DOMAIN_MAX_LENGTH 0x100

typedef enum {
    ENDPOINT_TYPE_FILE,
    ENDPOINT_TYPE_PROXY,
    ENDPOINT_TYPE_NULL,
} ConfigEndpointTypes;

/*
 * This is a web server and something like a tar archive in one.
 * When compiled, it runs with the frontend in the .rodata segment on every
 * Linux-x86-64 kernel/CPU architecture.
 *
 * source_file_path:  File that is compiled into the archive
 * endpoint:          The request (e.g. GET /) serves the file
 *                    that was compiled into the binary on this line.
 */
#pragma pack(push, 1)
typedef struct {
    char source_file_path[LINUX_STANDARD_PAGE];
    char endpoint[LINUX_STANDARD_PAGE];
    char domain[DOMAIN_MAX_LENGTH];
    size_t index_domain;
    size_t len_endpoint;
    size_t len_source_file_path;
    int kind_of_entry;
} __attribute__((aligned(LINUX_STANDARD_PAGE * 4))) IXXC_Endpoint;
#pragma pack(pop)

static IXXC_Endpoint IXXC_ENDPOINTS[] = {
    #ifdef USE_TEST_ENDPOINTS
        #include "header/test/test_endpoints.h"
    #else
        #include "build/generated/endpoint_list.h"
    #endif
};

static const int IS_PROXY_ENABLE = 1;
static const size_t IXXC_ENDPOINTS_COUNT = sizeof(IXXC_ENDPOINTS) / sizeof(IXXC_ENDPOINTS[0]);
static const size_t MASKU_64BITXORGATTER = LINUX_STANDARD_PAGE / sizeof(uint64_t);
static const size_t CCC_CMP_MASK_LEN = LINUX_STANDARD_PAGE;
static size_t max_global_path_len = 0;

static inline void print_endpoint_list(void)
{
    printf("%s\n", "==============  = ENDPOINT LIST   ===================");
    for (size_t i = 0; i < IXXC_ENDPOINTS_COUNT; ++i) {
        printf("%zu: %s\n", i, IXXC_ENDPOINTS[i].endpoint);
    }
    printf("%s\n", "=====================================================");
    printf("max_global_path_len: %zu\n", max_global_path_len);
}

/*
 * This ensures that every endpoint has the same buffer size,
 * so that later the dispatcher needs the same number of
 * machine cycles for each endpoint and contents in the archive web server
 * can be hidden from the internet.
 */
static inline void scale_up_endpoint_buffer(void)
{
    for (size_t i = 0; i < IXXC_ENDPOINTS_COUNT; ++i) {
        size_t orig_len = IXXC_ENDPOINTS[i].len_endpoint;
        char *orig_strings = malloc(orig_len + 1);
        if (orig_strings == NULL) {
            perror("malloc orig_strings[i]");
            exit(1);
        }
        memcpy(orig_strings, IXXC_ENDPOINTS[i].endpoint, orig_len);
        orig_strings[orig_len] = '\0';
        char *padded = malloc(LINUX_STANDARD_PAGE);
        if (padded == NULL) {
            perror("malloc padded");
            exit(1);
        }
        volatile char *vp = (volatile char *)padded;
        for (size_t j = 0; j < LINUX_STANDARD_PAGE; ++j) {
            vp[j] = '\0';
        }
        memcpy(padded, orig_strings, orig_len);
        memcpy(IXXC_ENDPOINTS[i].endpoint, padded, LINUX_STANDARD_PAGE);
        free(padded);
        free(orig_strings);
    }
}

static inline ConfigEndpointTypes check_routing_type_conf(const char *path)
{
    if (path == NULL || *path == '\0') {
        return ENDPOINT_TYPE_NULL;
    }
    if (strncmp(path, "http://", 7) == 0 || strncmp(path, "https://", 8) == 0) {
        return ENDPOINT_TYPE_PROXY;
    }
    return ENDPOINT_TYPE_FILE;
}

/*
 * Look up a domain string in IXXC_ROUTET_DOMAINS
 *
 * @param domain  Domain to search for (e.g. "ixxc.de")
 * @return        Index of the domain on success,
 *                0 if not found
 *                in routing, this applies to all domains
 *                as a wildcard
 */
static inline size_t find_domain_index(const char *domain)
{
    if (!domain) {
        return 0;
    }
    for (size_t i = 0; i < NR_OF_POSSIBLE_ROUTABLE_DOMAINS; i++) {
        if (strcmp(domain, IXXC_ROUTET_DOMAINS[i]) == 0) {
            return i;
        }
    }
    return 0;
}

/*
 * MASKU_64BITXORGATTER is the number of uint64_t = 64-bit = 8-byte blocks.
 * CCC_CMP_MASK_LEN     is the value in bytes and not in 64-bit blocks.
 * These values are important for the constant-time dispatcher in the server file.
 */
static inline void ixxc_init_endpoints(void)
{
    for (size_t i = 0; i < IXXC_ENDPOINTS_COUNT; ++i) {
        IXXC_ENDPOINTS[i].len_endpoint = strlen(IXXC_ENDPOINTS[i].endpoint);
        IXXC_ENDPOINTS[i].len_source_file_path = strlen(IXXC_ENDPOINTS[i].source_file_path);
        IXXC_ENDPOINTS[i].index_domain = find_domain_index(IXXC_ENDPOINTS[i].domain);
        ConfigEndpointTypes res_check = check_routing_type_conf(IXXC_ENDPOINTS[i].source_file_path);
        IXXC_ENDPOINTS[i].kind_of_entry = res_check;
        if (IXXC_ENDPOINTS[i].len_source_file_path > max_global_path_len && IXXC_ENDPOINTS[i].len_source_file_path < LINUX_STANDARD_PAGE) {
            max_global_path_len = IXXC_ENDPOINTS[i].len_source_file_path;
        }
        if (max_global_path_len > 0xFFF) {
            perror("ERROR: endpoint too long");
            exit(1);
        }
    }
    print_endpoint_list();
    scale_up_endpoint_buffer();
}

#endif
