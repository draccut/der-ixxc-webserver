#include "../../header/prod/common.h"
#include "../../header/prod/connection.h"
#include "../../header/prod/security.h"
#include "../../header/prod/log.h"
#include "../../header/prod/meme_types_handler.h"
#include "../../header/prod/http_parser.h"

#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>

char   *attr_html_mem[NR_OF_ENDPOINTS];
size_t  attr_html_len[NR_OF_ENDPOINTS];

int init_html_attr(void)
{
    static int initialized = 0;
    if (initialized) {
        return 0;
    }
    if (html_total_bytes == 0) {
        fprintf(stderr, "init_html_attr: html_total_bytes == 0\n");
        return -1;
    }
    size_t sum = 0;
    for (int i = 0; i < NR_OF_ENDPOINTS; ++i) {
        if (html_starts[i] > html_total_bytes || html_lengths[i] > html_total_bytes ||
            html_starts[i] + html_lengths[i] > html_total_bytes) {
            fprintf(stderr, "init_html_attr: bad range at %d\n", i);
        return -1;
            }
            attr_html_mem[i] = (char *)&html_data[html_starts[i]];
            attr_html_len[i] = (size_t)html_lengths[i];
            sum += html_lengths[i];
    }
    if (sum != html_total_bytes) {
        fprintf(stderr, "init_html_attr: sanity check failed\n");
        return -1;
    }
    initialized = 1;
    return 0;
}

static ssize_t full_write_fd(int fd, const void *buf, size_t len)
{
    const unsigned char *p = buf;
    size_t left = len;
    while (left > 0) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        left -= (size_t)w;
        p += w;
    }
    return (ssize_t)len;
}

static ssize_t full_read_fd(int fd, void *buf, size_t size)
{
    ssize_t r;
    do {
        r = read(fd, buf, size);
    } while (r < 0 && errno == EINTR);
    return r;
}

#if USE_SSL

static ssize_t full_write_ssl(SSL *ssl, const void *buf, size_t len)
{
    const unsigned char *p = buf;
    size_t left = len;
    while (left > 0) {
        int w = SSL_write(ssl, p, (int)left);
        if (w <= 0) {
            int err = SSL_get_error(ssl, w);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
                continue;
            }
            return -1;
        }
        left -= (size_t)w;
        p += w;
    }
    return (ssize_t)len;
}

static ssize_t full_read_ssl(SSL *ssl, void *buf, size_t size)
{
    int r = SSL_read(ssl, buf, (int)size);
    if (r <= 0) {
        int err = SSL_get_error(ssl, r);
        if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
            return 0;
        }
        return -1;
    }
    return (ssize_t)r;
}

void send_endpoint_ssl(SSL *ssl, size_t idx)
{
    if (idx > (size_t)NR_OF_ENDPOINTS) {
        return;
    }
    size_t len = 0;
    if (idx < (size_t)NR_OF_ENDPOINTS) {
        len = attr_html_len[idx];
        if (len == 0 || len > MAX_HTML) {
            return;
        }
    }
    char *header = NULL;
    size_t hlen = 0;
    get_header_and_meme(&header, &hlen, idx, len);
    full_write_ssl(ssl, header, hlen);
    if (idx < (size_t)NR_OF_ENDPOINTS) {
        full_write_ssl(ssl, attr_html_mem[idx], len);
    }
}

#else

void send_endpoint_plain(int fd, size_t idx)
{
    if (idx > (size_t)NR_OF_ENDPOINTS) {
        return;
    }
    size_t len = 0;
    if (idx < (size_t)NR_OF_ENDPOINTS) {
        len = attr_html_len[idx];
        if (len == 0 || len > MAX_HTML) {
            return;
        }
    }
    char *header = NULL;
    size_t hlen = 0;
    get_header_and_meme(&header, &hlen, idx, len);
    full_write_fd(fd, header, hlen);
    if (idx < (size_t)NR_OF_ENDPOINTS) {
        full_write_fd(fd, attr_html_mem[idx], len);
    }
}

#endif

static int parse_http_proxy_target(const char *url, char *host, size_t host_sz, int *port)
{
    if (!url || strncmp(url, "http://", 7) != 0) {
        return -1;
    }
    const char *p = url + 7;
    const char *colon = strchr(p, ':');
    const char *slash = strchr(p, '/');
    size_t host_len;
    if (colon && (!slash || colon < slash)) {
        host_len = (size_t)(colon - p);
        *port = atoi(colon + 1);
    } else {
        host_len = slash ? (size_t)(slash - p) : strlen(p);
        *port = 80;
    }
    if (host_len == 0 || host_len >= host_sz || *port <= 0 || *port > 65535) {
        return -1;
    }
    memcpy(host, p, host_len);
    host[host_len] = '\0';
    return 0;
}

static int connect_to_backend(const char *host, int port)
{
    char portstr[8];
    snprintf(portstr, sizeof(portstr), "%d", port);
    struct addrinfo hints = {0}, *res = NULL, *rp;
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, portstr, &hints, &res) != 0) {
        return -1;
    }
    int sock = -1;
    for (rp = res; rp; rp = rp->ai_next) {
        sock = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sock < 0) {
            continue;
        }
        int one = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        if (connect(sock, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }
        close(sock);
        sock = -1;
    }
    freeaddrinfo(res);
    return sock;
}

static int build_proxy_target(const char *base, const char *endpoint,
                              const char *req, char *out, size_t out_sz)
{
    const char *ep = strchr(endpoint, ' ');
    if (!ep) {
        return -1;
    }
    ep++;
    const char *rp = strchr(req, ' ');
    if (!rp) {
        return -1;
    }
    rp++;
    while (*ep && *rp && *ep != ' ' && *ep != '\r' && *ep != '\n' &&
        *rp != ' ' && *rp != '\r' && *rp != '\n' && *ep == *rp) {
        ep++;
    rp++;
        }
        const char *remaining = rp;
        size_t rem_len = strcspn(remaining, " \r\n");
        size_t base_len = strlen(base);
        while (base_len > 0 && base[base_len - 1] == '/') {
            base_len--;
        }
        int n = snprintf(out, out_sz, "%.*s%.*s", (int)base_len, base, (int)rem_len, remaining);
        if (n < 0 || (size_t)n >= out_sz) {
            return -1;
        }
        return 0;
}

#if !USE_SSL

static void do_proxy_forward_plain(const char *target_url,
                                   const char *req_buf, size_t req_len,
                                   int client_fd)
{
    char host[0x1000];
    int port = 0;
    if (parse_http_proxy_target(target_url, host, sizeof(host), &port) != 0) {
        full_write_fd(client_fd, "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n", 48);
        return;
    }
    int backend = connect_to_backend(host, port);
    if (backend < 0) {
        full_write_fd(client_fd, "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n", 48);
        return;
    }
    if (full_write_fd(backend, req_buf, req_len) < 0) {
        close(backend);
        return;
    }
    char tmp[0x10 * 0x400];
    for (;;) {
        ssize_t n = full_read_fd(backend, tmp, sizeof(tmp));
        if (n <= 0) {
            break;
        }
        if (full_write_fd(client_fd, tmp, (size_t)n) < 0) {
            break;
        }
    }
    close(backend);
}

#endif

#if USE_SSL

/*
 * TLS proxy forwarder
 */
static void do_proxy_forward_ssl(const char *target_url,
                                 const char *req_buf, size_t req_len,
                                 SSL *client_ssl)
{
    char host[0x1000];
    int port = 0;
    if (parse_http_proxy_target(target_url, host, sizeof(host), &port) != 0) {
        full_write_ssl(client_ssl, "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n", 48);
        return;
    }
    int backend = connect_to_backend(host, port);
    if (backend < 0) {
        full_write_ssl(client_ssl, "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n", 48);
        return;
    }
    if (full_write_fd(backend, req_buf, req_len) < 0) {
        close(backend);
        return;
    }
    char tmp[0x10 * 0x400];
    for (;;) {
        ssize_t n = full_read_fd(backend, tmp, sizeof(tmp));
        if (n <= 0) {
            break;
        }
        if (full_write_ssl(client_ssl, tmp, (size_t)n) < 0) {
            break;
        }
    }
    close(backend);
}

#endif

void handle_connection_fd(int worker_index, int cfd, struct sockaddr_in *caddr
#if USE_SSL
, SSL_CTX *ctx
#endif
)
{
    char ip[INET_ADDRSTRLEN] = "unknown";
    inet_ntop(AF_INET, &caddr->sin_addr, ip, sizeof(ip));
    #if USE_SSL
    SSL *ssl = SSL_new(ctx);
    if (!ssl) {
        ERR_print_errors_fp(stderr);
        close(cfd);
        return;
    }
    SSL_set_fd(ssl, cfd);
    if (SSL_accept(ssl) <= 0) {
        ERR_print_errors_fp(stderr);
        SSL_free(ssl);
        close(cfd);
        return;
    }
    #endif
    char buf[MAX_READ];
    assembly_zero_buf(buf, sizeof(buf));
    ssize_t r;
    #if USE_SSL
    r = full_read_ssl(ssl, buf, sizeof(buf) - 1);
    #else
    r = full_read_fd(cfd, buf, sizeof(buf) - 1);
    #endif
    if (r <= 0) {
        #if USE_SSL
        SSL_shutdown(ssl);
        SSL_free(ssl);
        #endif
        close(cfd);
        return;
    }
    buf[r] = '\0';
    add_log_buffer_async(worker_index, ip, buf, (int)r);
    int is_http = (strstr(buf, "HTTP/1.1") != NULL || strstr(buf, "HTTP/1.0") != NULL);
    size_t index_endpoint;
    for (index_endpoint = 0; index_endpoint < IXXC_ENDPOINTS_COUNT; ++index_endpoint) {
        size_t end_buf_index = find_endpoint_length(buf);
        if (is_http && constant_time_compare(buf, end_buf_index, IXXC_ENDPOINTS[index_endpoint].endpoint, IXXC_ENDPOINTS[index_endpoint].maskvec) == 0) {
            int is_proxy[4];
            is_proxy[0] = (IXXC_ENDPOINTS[index_endpoint].kind_of_entry == ENDPOINT_TYPE_PROXY);
            is_proxy[1] = (strncmp(IXXC_ENDPOINTS[index_endpoint].source_file_path, "http://",  7) == 0);
            is_proxy[2] = (strncmp(IXXC_ENDPOINTS[index_endpoint].source_file_path, "https://", 8) == 0);
            is_proxy[3] = (is_proxy[0] || is_proxy[1] || is_proxy[2]);
            if (is_proxy[3] && (IS_PROXY_ENABLE == 0)) goto done;
            if (is_proxy[3]) {
                char target[LINUX_STANDARD_PAGE];
                if (build_proxy_target(IXXC_ENDPOINTS[index_endpoint].source_file_path, IXXC_ENDPOINTS[index_endpoint].endpoint, buf, target, sizeof(target)) != 0) {
                    snprintf(target, sizeof(target), "%s", IXXC_ENDPOINTS[index_endpoint].source_file_path);
                    target[sizeof(target) - 1] = '\0';
                }
                #if USE_SSL
                do_proxy_forward_ssl(target, buf, (size_t)r, ssl);
                #else
                do_proxy_forward_plain(target, buf, (size_t)r, cfd);
                #endif
                goto done;
            }
            #if USE_SSL
            send_endpoint_ssl(ssl, index_endpoint);
            #else
            send_endpoint_plain(cfd, index_endpoint);
            #endif
            goto done;
        }
    }
    #if USE_SSL
    send_endpoint_ssl(ssl, index_endpoint);
    #else
    send_endpoint_plain(cfd, index_endpoint);
    #endif
    done:
    #if USE_SSL
    SSL_shutdown(ssl);
    SSL_free(ssl);
    #endif
    close(cfd);
}
