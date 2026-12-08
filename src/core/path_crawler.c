#include "../../header/prod/path_crawler.h"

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
    #define PATH_DIR_LIST   "../frontends/dir_endpoints.h"
    #define PATH_FILE_LIST  "../frontends/endpoint_list.h"
    #define PATH_PROXY_LIST "../frontends/proxy_endpoint.h"
#endif

#pragma pack(push, 1)
typedef struct {
    char host_path[0xC00];
    char endpoint[0x1000];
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
    int   flag;
} Entry;

typedef struct {
    Entry *data;
    size_t len;
    size_t capacity;
} EntryVec;

static void entry_vec_init(EntryVec *v)
{
    v->data = NULL;
    v->len = 0;
    v->capacity = 0;
}

static int entry_vec_push(EntryVec *v, char *host_path, char *endpoint)
{
    if (v->len >= v->capacity) {
        size_t new_cap = v->capacity ? v->capacity * 2 : 32;
        Entry *tmp = realloc(v->data, new_cap * sizeof(Entry));
        if (!tmp) return -1;
        v->data = tmp;
        v->capacity = new_cap;
    }
    v->data[v->len].host_path = host_path;
    v->data[v->len].endpoint  = endpoint;
    v->data[v->len].flag      = 0;
    v->len++;
    return 0;
}

static void entry_vec_free(EntryVec *v)
{
    for (size_t i = 0; i < v->len; i++) {
        free(v->data[i].host_path);
        free(v->data[i].endpoint);
    }
    free(v->data);
    v->data = NULL;
    v->len = v->capacity = 0;
}

static char *strdup(char *string)
{
    if (string == NULL) {
        return NULL;
    }
    size_t length = strlen(string) + 1;
    char *resstr = malloc(length);
    snprintf(resstr, length, "%s", string);
    return resstr;
}

static int contains_substring(const char *str, const char *sub)
{
    if (!*sub) return 1;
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

static void walk_dir_recursive(const char *dir, const char *base_fs, EntryVec *out)
{
    DIR *d = opendir(dir);
    if (!d) {
        fprintf(stderr, "Cannot read directory '%s': %s\n", dir, strerror(errno));
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 || contains_substring(entry->d_name, ".git") == 1) {
            continue;
        }
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
        struct stat st;
        if (stat(path, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            walk_dir_recursive(path, base_fs, out);
        } else if (S_ISREG(st.st_mode)) {
            char *host_path = strdup(path);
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
            size_t ep_len = strlen(rel) + 1;
            char *endpoint = malloc(ep_len);
            if (!endpoint) {
                free(host_path);
                continue;
            }
            snprintf(endpoint, ep_len, "%s", rel);
            if (entry_vec_push(out, host_path, endpoint) != 0) {
                free(host_path);
                free(endpoint);
            }
        }
    }
    closedir(d);
}

static EntryVec collect_from_dir(const char *fs_path)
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
    walk_dir_recursive(fs_path, fs_path, &entries);
    return entries;
}

static EntryVec *file_raw_entries_to_entryvecs(RawEntry *list, size_t count)
{
    EntryVec *vecs = calloc(count, sizeof(EntryVec));
    if (!vecs) return NULL;
    for (size_t i = 0; i < count; i++) {
        entry_vec_init(&vecs[i]);
        char *host_path = strdup(list[i].host_path);
        char *endpoint  = strdup(list[i].endpoint);
        if (host_path && endpoint) {
            entry_vec_push(&vecs[i], host_path, endpoint);
        } else {
            free(host_path);
            free(endpoint);
        }
    }
    return vecs;
}

static void write_to_output_file(char **strings, size_t count)
{
    const char *output_file = PATH_EXPORT_FILE;
    FILE *fp = fopen(output_file, "w");
    if (!fp) {
        fprintf(stderr, "Cannot open output file '%s': %s\n", output_file, strerror(errno));
        return;
    }
    for (size_t i = 0; i < count; i++) {
        if (strings[i] != NULL) {
            if (fprintf(fp, "%s", strings[i]) < 0) {
                fclose(fp);
            }
        }
    }
    fclose(fp);
}

static void print_entries_formatted(const EntryVec *v, const char *base_url)
{
    char **buf = malloc(sizeof(char *) * v->len);
    for (size_t i = 0; i < v->len; i++) {
        buf[i] = malloc(0x3000);
        if (base_url != NULL) {
            snprintf(buf[i], 0x3000, "{\"%s\", \"%s%s\", \"NOSTRING\", 0, 0, 0},\n",
                     v->data[i].host_path,
                     base_url,
                     v->data[i].endpoint
                    );
        } else {
            snprintf(buf[i], 0x3000, "{\"%s\", \"%s\", \"NOSTRING\", 0, 0, 0},\n",
                     v->data[i].host_path,
                     v->data[i].endpoint
                    );
        }
    }
    write_to_output_file(buf, v->len);
    for (size_t i = 0; i < v->len; i++) {
        free(buf[i]);
    };
    free(buf);
}

/*
 * sum all v->len from multible EntryVec-Pointern
 * to have data in one vector
 */
static size_t entry_vecs_total_len(EntryVec **vecs, size_t count)
{
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        if (vecs[i])
            total += vecs[i]->len;
    }
    return total;
}

static int entry_vec_merge_into(EntryVec *dest, EntryVec **srcs, size_t count, char **base_urls)
{
    size_t total = entry_vecs_total_len(srcs, count);
    entry_vec_init(dest);
    if (total == 0) return 0;
    dest->data = malloc(total * sizeof(Entry));
    if (!dest->data) return -1;
    dest->capacity = total;
    dest->len = 0;
    for (size_t i = 0; i < count; i++) {
        if (!srcs[i]) continue;
        const char *base = (base_urls && base_urls[i]) ? base_urls[i] : NULL;
        for (size_t j = 0; j < srcs[i]->len; j++) {
            Entry *src = &srcs[i]->data[j];
            char *host_path = src->host_path;
            char *endpoint  = src->endpoint;
            if (base && base[0] != '\0' && endpoint) {
                size_t need = strlen(base) + strlen(endpoint) + 1;
                char *combined = malloc(need);
                if (!combined) {
                    continue;
                }
                snprintf(combined, need, "%s%s", base, endpoint);
                free(endpoint);
                endpoint = combined;
            }
            dest->data[dest->len].host_path = host_path;
            dest->data[dest->len].endpoint  = endpoint;
            dest->data[dest->len].flag      = 0;
            dest->len++;
            src->host_path = NULL;
            src->endpoint  = NULL;
        }
    }
    return 0;
}

static void build_crawled_paths(size_t n_dirs, size_t n_files, size_t n_proxy)
{
    size_t total = n_dirs + n_files + n_proxy;
    if (total == 0) return;
    EntryVec **partials = calloc(total, sizeof(EntryVec *));
    char    **base_urls = calloc(total, sizeof(char *));
    if (!partials || !base_urls) {
        free(partials);
        free(base_urls);
        fprintf(stderr, "build_crawled_paths: out of memory\n");
        return;
    }
    for (size_t i = 0; i < n_dirs; i++) {
        partials[i] = malloc(sizeof(EntryVec));
        if (!partials[i]) continue;
        char *to_crawl = dir_rawMappingHeaders[i].host_path;
        *partials[i]   = collect_from_dir(to_crawl);
        base_urls[i]   = dir_rawMappingHeaders[i].endpoint;
    }
    EntryVec *file_vecs = file_raw_entries_to_entryvecs(file_rawMappingHeaders, n_files);
    for (size_t i = 0; i < n_files; i++) {
        partials[n_dirs + i] = malloc(sizeof(EntryVec));
        if (!partials[n_dirs + i]) continue;
        *partials[n_dirs + i] = file_vecs[i];
        base_urls[n_dirs + i] = NULL;
    }
    free(file_vecs);
    EntryVec *proxy_vecs = file_raw_entries_to_entryvecs(proxy_rawMappingHeader, n_proxy);
    for (size_t i = 0; i < n_proxy; i++) {
        size_t idx = n_dirs + n_files + i;
        partials[idx] = malloc(sizeof(EntryVec));
        if (!partials[idx]) continue;
        *partials[idx] = proxy_vecs[i];
        base_urls[idx] = NULL;          // bei Bedarf hier eine Base-URL setzen
    }
    free(proxy_vecs);
    EntryVec merged;
    if (entry_vec_merge_into(&merged, partials, total, base_urls) != 0) {
        fprintf(stderr, "build_crawled_paths: merge failed\n");
    } else {
        print_entries_formatted(&merged, NULL);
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
    for (size_t i = 0; i < n_files; ++i) {
        size_t len = strlen(file_rawMappingHeaders[i].host_path);
        if (len > 0xFFF) len = 0xFFF;
        file_rawMappingHeaders[i].host_path[len] = '\0';
        len = strlen(file_rawMappingHeaders[i].endpoint);
        if (len > 0xFFF) len = 0xFFF;
        file_rawMappingHeaders[i].endpoint[len] = '\0';
    }
    for (size_t i = 0; i < n_dirs; ++i) {
        size_t len = strlen(dir_rawMappingHeaders[i].host_path);
        if (len > 0xFFF) len = 0xFFF;
        dir_rawMappingHeaders[i].host_path[len] = '\0';
        len = strlen(dir_rawMappingHeaders[i].endpoint);
        if (len > 0xFFF) len = 0xFFF;
        dir_rawMappingHeaders[i].endpoint[len] = '\0';
    }
    for (size_t i = 0; i < n_proxy; ++i) {
        size_t len = strlen(proxy_rawMappingHeader[i].host_path);
        if (len > 0xFFF) len = 0xFFF;
        proxy_rawMappingHeader[i].host_path[len] = '\0';
        len = strlen(proxy_rawMappingHeader[i].endpoint);
        if (len > 0xFFF) len = 0xFFF;
        proxy_rawMappingHeader[i].endpoint[len] = '\0';
    }
    build_crawled_paths(n_dirs, n_files, n_proxy);
    return 0;
}
