#include "../../header/prod/path_crawler.h"
#include "../../build/conf/global.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <errno.h>

#define PATH_EXPORT_FILE "build/generated/endpoint_list.h"

#if __has_include("build/example/endpoints.h")
#define PATH_DIR_LIST   "build/example/dir_endpoints.h"
#define PATH_FILE_LIST  "build/example/endpoints.h"
#define PATH_PROXY_LIST "build/example/proxy_endpoint.h"
#else
#define PATH_DIR_LIST   "build/conf/dir_list.h"
#define PATH_FILE_LIST  "build/conf/file_list.h"
#define PATH_PROXY_LIST "build/conf/proxy_list.h"
#endif

#pragma pack(push, 1)
typedef struct {
    char host_path[0xC00];
    char endpoint[0x1000];
    char domain[0x100];
} __attribute__((aligned(0x2000))) RawEntry;
#pragma pack(pop)

static RawEntry dir_rawMappingHeaders[] = {
    #include PATH_DIR_LIST
};

static RawEntry file_rawMappingHeaders[] = {
    #include PATH_FILE_LIST
};

static RawEntry proxy_rawMappingHeader[] = {
    #include PATH_PROXY_LIST
};

typedef struct {
    char *host_path;
    char *endpoint;
    char *domain;
    int   flag;
} Entry;

typedef struct {
    Entry  *data;
    size_t  len;
    size_t  capacity;
} EntryVec;

static void entry_vec_init(EntryVec *v)
{
    v->data     = NULL;
    v->len      = 0;
    v->capacity = 0;
}

/*
 * push a new entry.
 * Takes ownership of the three strings.
 */
static int entry_vec_push(EntryVec *v, char *host_path, char *endpoint, char *domain)
{
    if (v->len >= v->capacity) {
        size_t new_cap = v->capacity ? v->capacity * 2 : 32;
        Entry *tmp = realloc(v->data, new_cap * sizeof(Entry));
        if (!tmp) {
            return -1;
        }
        v->data     = tmp;
        v->capacity = new_cap;
    }
    v->data[v->len].host_path = host_path;
    v->data[v->len].endpoint  = endpoint;
    v->data[v->len].domain    = domain;
    v->data[v->len].flag      = 0;
    v->len++;
    return 0;
}

static void entry_vec_free(EntryVec *v)
{
    for (size_t i = 0; i < v->len; i++) {
        free(v->data[i].host_path);
        free(v->data[i].endpoint);
        free(v->data[i].domain);
    }
    free(v->data);
    v->data     = NULL;
    v->len      = 0;
    v->capacity = 0;
}

static char *my_strdup(const char *string)
{
    if (string == NULL) {
        return NULL;
    }
    size_t length = strlen(string) + 1;
    char *res = malloc(length);
    if (!res) {
        return NULL;
    }
    memcpy(res, string, length);
    return res;
}

static int contains_substring(const char *str, const char *sub)
{
    if (!*sub) {
        return 1;
    }
    for (int i = 0; str[i] != '\0'; i++) {
        int j = 0;
        while (str[i + j] != '\0' && sub[j] != '\0' && str[i + j] == sub[j]) {
            j++;
        }
        if (sub[j] == '\0') {
            return 1;
        }
    }
    return 0;
}

/*
 * recursively walk a directory and collect every regular file
 * host_path  = absolute filesystem path
 * endpoint   = path relative to base_fs
 * domain     = the domain that belongs to this crawl root
 */
static void walk_dir_recursive(const char *dir, const char *base_fs, const char *domain, EntryVec *out)
{
    DIR *d = opendir(dir);
    if (!d) {
        fprintf(stderr, "Cannot read directory '%s': %s\n", dir, strerror(errno));
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 || contains_substring(entry->d_name, ".git")) {
            continue;
        }
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
        struct stat st;
        if (stat(path, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            walk_dir_recursive(path, base_fs, domain, out);
        } else if (S_ISREG(st.st_mode)) {
            char *host_path = my_strdup(path);
            if (!host_path) {
                continue;
            }
            size_t base_len = strlen(base_fs);
            const char *rel = path;
            if (strncmp(path, base_fs, base_len) == 0) {
                rel = path + base_len;
                while (*rel == '/') {
                    rel++;
                }
            }
            char *endpoint = my_strdup(rel);
            char *dom      = my_strdup(domain);
            if (!endpoint || !dom) {
                free(host_path);
                free(endpoint);
                free(dom);
                continue;
            }
            if (entry_vec_push(out, host_path, endpoint, dom) != 0) {
                free(host_path);
                free(endpoint);
                free(dom);
            }
        }
    }
    closedir(d);
}

static EntryVec collect_from_dir(const char *fs_path, const char *domain)
{
    EntryVec entries;
    entry_vec_init(&entries);
    if (!fs_path) {
        fprintf(stderr, "fs_path is NULL\n");
        return entries;
    }
    struct stat st;
    if (stat(fs_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return entries;
    }
    walk_dir_recursive(fs_path, fs_path, domain, &entries);
    return entries;
}

static EntryVec *raw_entries_to_entryvecs(RawEntry *list, size_t count)
{
    EntryVec *vecs = calloc(count, sizeof(EntryVec));
    if (!vecs) {
        return NULL;
    }
    for (size_t i = 0; i < count; i++) {
        entry_vec_init(&vecs[i]);
        char *host_path = my_strdup(list[i].host_path);
        char *endpoint  = my_strdup(list[i].endpoint);
        char *domain    = my_strdup(list[i].domain);
        if (host_path && endpoint && domain) {
            entry_vec_push(&vecs[i], host_path, endpoint, domain);
        } else {
            free(host_path);
            free(endpoint);
            free(domain);
        }
    }
    return vecs;
}

/*
 * Write an array of C strings into the final output header
 */
static void write_to_output_file(char **strings, size_t count)
{
    FILE *fp = fopen(PATH_EXPORT_FILE, "w");
    if (!fp) {
        fprintf(stderr, "Cannot open output file '%s': %s\n", PATH_EXPORT_FILE, strerror(errno));
        return;
    }
    for (size_t i = 0; i < count; i++) {
        if (strings[i]) {
            fputs(strings[i], fp);
        }
    }
    fclose(fp);
}

/*
 * Prepends a base path to the URI of an HTTP request line.
 *
 * Example:
 *   input:  "GET /howto/asm"
 *   base:   "/page"
 *   output: "GET /page/howto/asm"
 *
 * The result is written into out
 * size out_sz
 * Returns:
 * 0 on success
 * -1 on error.
 */
static int prepend_base_path(const char *req_line, const char *base_path, char *out, size_t out_sz)
{
    const char *sp;
    const char *uri;
    const char *rest = "";
    size_t method_len, base_len, uri_len;
    int need_slash;
    if (!req_line || !base_path || !out || out_sz == 0) {
         return -1;
    }
    sp = strchr(req_line, ' ');
    if (!sp || sp == req_line) {
        return -1;
    }
    method_len = (size_t)(sp - req_line);
    uri = sp + 1;
    while (*uri == ' ') {
        uri++;
    }
    if (*uri == '\0') {
        return -1;
    }
    sp = strchr(uri, ' ');
    if (sp) {
        uri_len = (size_t)(sp - uri);
        rest = sp; /* includes leading space */
    } else {
        uri_len = strlen(uri);
    }
    base_len = strlen(base_path);
    while (base_len > 0 && base_path[base_len - 1] == '/') {
        base_len--;
    }
    need_slash = 1;
    if (uri_len > 0 && uri[0] == '/') {
        need_slash = 0;
    }
    if (base_len == 0) {
        need_slash = 0;
    }
    if (method_len + 1 + base_len + (size_t)need_slash + uri_len + strlen(rest) + 1 > out_sz) {
        return -1;
    }
    memcpy(out, req_line, method_len);
    out[method_len] = ' ';
    memcpy(out + method_len + 1, base_path, base_len);
    {
        char *p = out + method_len + 1 + base_len;
        if (need_slash) *p++ = '/';
        memcpy(p, uri, uri_len);
        p += uri_len;
        strcpy(p, rest);
    }
    return 0;
}

static void set_base_url_to_endpoints(EntryVec *v)
{
    const char *base_url = GC_BASE_URL;
    if (base_url[0] != '/') {
        return;
    }
    for (size_t i = 0; i < v->len; i++) {
        char *url = my_strdup(v->data[i].endpoint);
        free(v->data[i].endpoint);
        v->data[i].endpoint = malloc(strlen(base_url) + strlen(url) + 1);
        prepend_base_path(url, base_url, v->data[i].endpoint, strlen(base_url) + strlen(url) + 1);
    }
}

/*
 * Format every entry and write the result to PATH_EXPORT_FILE
 */
static void print_entries_formatted(const EntryVec *v)
{
    if (v->len == 0) {
        return;
    }
    char **buf = malloc(sizeof(char *) * v->len);
    if (!buf) {
        return;
    }
    for (size_t i = 0; i < v->len; i++) {
        buf[i] = malloc(0x3000);
        if (!buf[i]) {
            continue;
        }
        snprintf(buf[i], 0x3000,
                 "{\"%s\", \"%s\", \"%s\", 0, 0, 0, 0},\n",
                 v->data[i].host_path ? v->data[i].host_path : "",
                 v->data[i].endpoint  ? v->data[i].endpoint  : "",
                 v->data[i].domain    ? v->data[i].domain    : "");
    }
    write_to_output_file(buf, v->len);
    for (size_t i = 0; i < v->len; i++) {
        free(buf[i]);
    }
    free(buf);
}

/*
 * Sum the lengths of several EntryVec pointers
 */
static size_t entry_vecs_total_len(EntryVec **vecs, size_t count)
{
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        if (vecs[i]) {
            total += vecs[i]->len;
        }
    }
    return total;
}

/*
 * Merge many EntryVec into one destination.
 * Ownership of the strings is transferred to dest.
 * base_urls[i] is prepended to every endpoint of srcs[i] when non-NULL.
 */
static int entry_vec_merge_into(EntryVec *dest, EntryVec **srcs, size_t count, char **base_urls)
{
    size_t total = entry_vecs_total_len(srcs, count);
    entry_vec_init(dest);
    if (total == 0) {
        return 0;
    }
    dest->data = malloc(total * sizeof(Entry));
    if (!dest->data) {
        return -1;
    }
    dest->capacity = total;
    dest->len      = 0;
    for (size_t i = 0; i < count; i++) {
        if (!srcs[i]) {
            continue;
        }
        const char *base = (base_urls && base_urls[i]) ? base_urls[i] : NULL;
        for (size_t j = 0; j < srcs[i]->len; j++) {
            Entry *src = &srcs[i]->data[j];
            char *host_path = src->host_path;
            char *endpoint  = src->endpoint;
            char *domain    = src->domain;
            if (base && base[0] != '\0' && endpoint) {
                size_t need = strlen(base) + strlen(endpoint) + 1;
                char *combined = malloc(need);
                if (combined) {
                    snprintf(combined, need, "%s%s", base, endpoint);
                    free(endpoint);
                    endpoint = combined;
                }
            }
            dest->data[dest->len].host_path = host_path;
            dest->data[dest->len].endpoint  = endpoint;
            dest->data[dest->len].domain    = domain;
            dest->data[dest->len].flag      = 0;
            dest->len++;
            src->host_path = NULL;
            src->endpoint  = NULL;
            src->domain    = NULL;
        }
    }
    return 0;
}

/*
 * Ensure every string inside a RawEntry array is properly null-terminated
 */
static void sanitize_raw_entries(RawEntry *list, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        size_t len;
        len = strlen(list[i].host_path);
        if (len > 0xBFF) len = 0xBFF;
        list[i].host_path[len] = '\0';
        len = strlen(list[i].endpoint);
        if (len > 0xFFF) len = 0xFFF;
        list[i].endpoint[len] = '\0';
        len = strlen(list[i].domain);
        if (len > 0xFF) len = 0xFF;
        list[i].domain[len] = '\0';
    }
}

/*
 * Process all directory routing entries.
 * Crawls the filesystem and stores the resulting EntryVecs + base URLs.
 * Returns the number of successfully created partials.
 */
static size_t process_dir_entries(EntryVec **partials, char **base_urls, size_t offset, size_t n_dirs)
{
    for (size_t i = 0; i < n_dirs; i++) {
        size_t idx = offset + i;
        partials[idx] = malloc(sizeof(EntryVec));
        if (!partials[idx]) {
            continue;
        }
        const char *fs_path = dir_rawMappingHeaders[i].host_path;
        const char *domain  = dir_rawMappingHeaders[i].domain;
        *partials[idx] = collect_from_dir(fs_path, domain);
        base_urls[idx] = dir_rawMappingHeaders[i].endpoint;
    }
    return n_dirs;
}

/*
 * Process all static file routing entries.
 * Converts RawEntry  ->  EntryVec one EntryVec per file
 */
static size_t process_file_entries(EntryVec **partials, char **base_urls, size_t offset, size_t n_files)
{
    EntryVec *file_vecs = raw_entries_to_entryvecs(file_rawMappingHeaders, n_files);
    if (!file_vecs) {
        return 0;
    }
    for (size_t i = 0; i < n_files; i++) {
        size_t idx = offset + i;
        partials[idx] = malloc(sizeof(EntryVec));
        if (!partials[idx]) {
            continue;
        }
        *partials[idx] = file_vecs[i];
        base_urls[idx] = NULL;
    }
    free(file_vecs);
    return n_files;
}

/*
 * Process all proxy routing entries.
 * Converts RawEntry  ->  EntryVec one EntryVec per proxy
 */
static size_t process_proxy_entries(EntryVec **partials, char **base_urls, size_t offset, size_t n_proxy)
{
    EntryVec *proxy_vecs = raw_entries_to_entryvecs(proxy_rawMappingHeader, n_proxy);
    if (!proxy_vecs) {
        return 0;
    }
    for (size_t i = 0; i < n_proxy; i++) {
        size_t idx = offset + i;
        partials[idx] = malloc(sizeof(EntryVec));
        if (!partials[idx]) {
            continue;
        }
        *partials[idx] = proxy_vecs[i];
        base_urls[idx] = NULL;
    }
    free(proxy_vecs);
    return n_proxy;
}

static void build_crawled_paths(size_t n_dirs, size_t n_files, size_t n_proxy)
{
    size_t total = n_dirs + n_files + n_proxy;
    if (total == 0) {
        return;
    }
    EntryVec **partials = calloc(total, sizeof(EntryVec *));
    char    **base_urls = calloc(total, sizeof(char *));
    if (!partials || !base_urls) {
        free(partials);
        free(base_urls);
        fprintf(stderr, "build_crawled_paths: out of memory\n");
        return;
    }
    size_t offset = 0;
    process_dir_entries(partials, base_urls, offset, n_dirs);
    offset += n_dirs;
    process_file_entries(partials, base_urls, offset, n_files);
    offset += n_files;
    process_proxy_entries(partials, base_urls, offset, n_proxy);
    EntryVec merged;
    if (entry_vec_merge_into(&merged, partials, total, base_urls) != 0) {
        fprintf(stderr, "build_crawled_paths: merge failed\n");
    } else {
        set_base_url_to_endpoints(&merged);
        print_entries_formatted(&merged);
    }
    for (size_t i = 0; i < total; i++) {
        if (partials[i]) {
            entry_vec_free(partials[i]);
            free(partials[i]);
        }
    }
    free(partials);
    free(base_urls);
    entry_vec_free(&merged);
}

int main(void)
{
    size_t n_dirs  = sizeof(dir_rawMappingHeaders)  / sizeof(dir_rawMappingHeaders[0]);
    size_t n_files = sizeof(file_rawMappingHeaders) / sizeof(file_rawMappingHeaders[0]);
    size_t n_proxy = sizeof(proxy_rawMappingHeader) / sizeof(proxy_rawMappingHeader[0]);
    sanitize_raw_entries(dir_rawMappingHeaders,  n_dirs);
    sanitize_raw_entries(file_rawMappingHeaders, n_files);
    sanitize_raw_entries(proxy_rawMappingHeader, n_proxy);
    build_crawled_paths(n_dirs, n_files, n_proxy);
    return 0;
}
