/* combined_http_test.c
 * Build:  gcc -O2 -o combined_http_test combined_http_test.c -lcurl
 * Run:    ./combined_http_test
 *
 * Parent: forks 4 child HTTP servers (8110–8113), runs curl checks twice,
 *         then waits for children. Children unlink their argv[0] path after bind
 *         (like the asm demo) and exit on GET /api/<digit...>.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <curl/curl.h>

#define NPORTS       4
#define PAGE_LEN     64
#define BACKLOG      10
#define REQ_BUF      4096
#define CURL_BUF     512
#define SMALLEST     8110

static const int ports[NPORTS] = { 8110, 8111, 8112, 8113 };

static const char *pages[NPORTS] = {
    "Page0 <html>this is the reverse proxy test response</html>       ",
    "Page1 <html>this is the reverse proxy test response</html>       ",
    "Page2 <html>this is the reverse proxy test response</html>       ",
    "Page3 <html>this is the reverse proxy test response</html>       ",
};

static const char http_header[] =
    "HTTP/1.0 200 OK\r\n"
    "Content-Length: 64\r\n"
    "Connection: close\r\n"
    "\r\n";

static const char api_prefix[] = "GET /api/";

static void delay(void)
{
    sleep(5);
}

/* -------------------- child: tiny HTTP server -------------------- */
static void run_server(int index, const char *self_path)
{
    int port = ports[index];
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0)
        _exit(1);

    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0)
        _exit(1);
    if (listen(srv, BACKLOG) < 0)
        _exit(1);

    /* same idea as asm: drop on-disk image after we're mapped/running */
    if (self_path && self_path[0])
        unlink(self_path);

    char req[REQ_BUF];
    for (;;) {
        int cli = accept(srv, NULL, NULL);
        if (cli < 0)
            continue;

        ssize_t n = read(cli, req, sizeof(req) - 1);
        if (n < 0)
            n = 0;
        req[n] = '\0';

        int destroy = 0;
        if (n >= (ssize_t)sizeof(api_prefix) - 1 &&
            strncmp(req, api_prefix, sizeof(api_prefix) - 1) == 0) {
            char c = req[sizeof(api_prefix) - 1];
            if (c >= '0' && c <= '9')
                destroy = 1;
        }

        (void)!write(cli, http_header, sizeof(http_header) - 1);
        (void)!write(cli, pages[index], PAGE_LEN);
        close(cli);

        if (destroy) {
            close(srv);
            _exit(0);
        }
    }
}

/* -------------------- parent: curl checker -------------------- */
struct mem {
    char data[CURL_BUF];
    size_t len;
};

static size_t write_cb(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    struct mem *m = userdata;
    size_t total = size * nmemb;
    size_t space = (CURL_BUF - 1) - m->len;
    if (total > space)
        total = space;
    if (total > 0) {
        memcpy(m->data + m->len, ptr, total);
        m->len += total;
        m->data[m->len] = '\0';
    }
    return size * nmemb;
}

static void check_con(const char *url, const char *needle, int *ires)
{
    struct mem m = { .len = 0 };
    m.data[0] = '\0';

    CURL *curl = curl_easy_init();
    if (!curl) {
        fprintf(stderr, "curl init failed\n");
        return;
    }
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &m);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

    CURLcode res = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        *ires += 1;
        return;
    }
    if (strstr(m.data, needle) != NULL)
        *ires += 1;
}

int main(int argc, char *argv[])
{
    const char *self = (argc > 0) ? argv[0] : "./combined_http_test";
    pid_t kids[NPORTS];

    signal(SIGCHLD, SIG_DFL);

    for (int i = 0; i < NPORTS; i++) {
        pid_t p = fork();
        if (p < 0) {
            perror("fork");
            return 1;
        }
        if (p == 0)
            run_server(i, self);
        kids[i] = p;
    }

    /* brief settle time for bind/listen */
    usleep(200 * 1000);

    delay();

    const char *ned[NPORTS] = { "Page0", "Page1", "Page2", "Page3" };
    char urls[NPORTS][64];
    for (int i = 0; i < NPORTS; i++)
        snprintf(urls[i], sizeof(urls[i]),
                 "http://127.0.0.1:8080/api/%d", ports[i]);

    curl_global_init(CURL_GLOBAL_DEFAULT);

    int res = 0;
    /* first pass: each /api/ hit should match page + kill that child
       second pass: curl fails → still increments (asm test expected sum 8) */
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < NPORTS; i++)
            check_con(urls[i], ned[i], &res);
    }

    curl_global_cleanup();

    printf("res soll 8 sein: %d\n", res);

    for (int i = 0; i < NPORTS; i++) {
        int st;
        waitpid(kids[i], &st, WNOHANG);
    }
    /* any leftover servers (if a check failed early) */
    for (int i = 0; i < NPORTS; i++)
        kill(kids[i], SIGTERM);

    return 0;
}

