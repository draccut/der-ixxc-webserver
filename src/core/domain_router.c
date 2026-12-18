#include "../../header/prod/domain_router.h"

#include <stddef.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

// Beispiel-Konstanten, bitte passend zu deinem Code anpassen!
#define MAX_DOMAIN_LEN 256

#define REQUEST_BUF_SIZE 0x1000

/*
 * Case-insensitive check for the five bytes "Host:".
 * Caller must ensure p + 5 <= end.
 */
static int is_host_header(const char *p)
{
    return (p[0] == 'H' || p[0] == 'h') &&
    (p[1] == 'o' || p[1] == 'O') &&
    (p[2] == 's' || p[2] == 'S') &&
    (p[3] == 't' || p[3] == 'T') &&
    (p[4] == ':');
}

static void print_matched_domain_pair(size_t domain_const, const char *buf_domain_start)
{
    printf("Referenzdomain: [%s]\n", IXXC_ROUTET_DOMAINS[domain_const]);
    char buf_domain[MAX_DOMAIN_LEN];
    size_t i = 0;
    while (i < MAX_DOMAIN_LEN - 1 && buf_domain_start[i] != '\0' && buf_domain_start[i] != '\r' &&
        buf_domain_start[i] != '\n' &&
        buf_domain_start[i] != ' ' &&
        buf_domain_start[i] != '\t')
    {
        buf_domain[i] = buf_domain_start[i];
        i++;
    }
    buf_domain[i] = '\0';
    printf("Gefundene Domain im Buffer: [%s]\n", buf_domain);
}

/*
 * Search the request buffer starting at startLen for a Host header
 * that matches one of the known routable domains.
 *
 * After locating "Host:" the colon and any following spaces/tabs are
 * skipped (HTTP whitespace).  Each domain from the list is then compared
 * character-by-character against the buffer until either the domain
 * string reaches its null terminator or the end of the header value is
 * hit.
 *
 * Returns the index into IXXC_ROUTET_DOMAINS on success,
 * or 0 if no match was found.
 * Never reads past buf + REQUEST_BUF_SIZE.
 */
size_t find_domain_to_route_index(const char *buf, const size_t startLen)
{
    if (!buf || startLen >= REQUEST_BUF_SIZE) {
        return 0;
    }
    const char *const end = buf + REQUEST_BUF_SIZE;
    const char *p = buf + startLen;
    const char *host = NULL;
    while (p + 5 <= end) {
        if (is_host_header(p)) {
            host = p + 5;
            break;
        }
        p++;
    }
    if (!host) {
        return 0;
    }
    while (host < end && (*host == ' ' || *host == '\t')) host++;
    if (host >= end) {
        return 0;
    }
    for (size_t i = 0; i < NR_OF_POSSIBLE_ROUTABLE_DOMAINS; i++) {
        const char *dom = IXXC_ROUTET_DOMAINS[i];
        const char *h   = host;
        size_t j = 0;
        while (dom[j] != '\0' && h < end) {
            if (*h == '\r' || *h == '\n' || *h == ' ' || *h == '\t') {
                break;
            }
            if (*h != dom[j]) {
                break;
            }
            h++;
            j++;
        }
        if (dom[j] == '\0') {
            print_matched_domain_pair(i, h);
            return i;
        }
    }
    print_matched_domain_pair(0, host);
    return 0;
}
