#define _GNU_SOURCE

#include "../../header/prod/global_conf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#include <inttypes.h>

#define BLOCK_SIZE          0x3000ULL
#define ENTRY_MAX           0xFFF
#define DOMAIN_MATRIX_SLOTS 64
#define DOMAIN_NAME_MAX     256
#define PATH_MAX_LEN        512
#define LIST_ACCUM_MAX      (BLOCK_SIZE)

#define A_RESET   "\033[0m"
#define A_BOLD    "\033[1m"
#define A_CYAN    "\033[36m"
#define A_GREEN   "\033[32m"
#define A_YELLOW  "\033[33m"
#define A_MAGENTA "\033[35m"
#define A_RED     "\033[31m"
#define A_BLUE    "\033[34m"
#define A_WHITE   "\033[37m"
#define A_DIM     "\033[2m"

#define ENDPOINT_HEADER_DIR "build/conf"

typedef struct {
    const char *config_file;
    const char *header_def;
    const char *datatype_def;
} GC_ConfigMapperStruct;

#define X(config_file, header_def, datatype_def) { config_file, header_def, datatype_def },
static GC_ConfigMapperStruct gc_config_mapper[] = {
    GLOBAL_IXXC_CONFIG_LIST
};
#undef X

enum {
    GLOBAL_KEY_COUNT = sizeof(gc_config_mapper) / sizeof(gc_config_mapper[0])
};

static const char *g_keys[GLOBAL_KEY_COUNT];
static const char *g_keys_header[GLOBAL_KEY_COUNT];
static const char *g_datatype_def[GLOBAL_KEY_COUNT];
static uintptr_t g_vals[GLOBAL_KEY_COUNT];
static uintptr_t domain_matrix[DOMAIN_MATRIX_SLOTS * 2];
static size_t    domain_count = 0;
static size_t    domain_used[DOMAIN_MATRIX_SLOTS * 3];
static uintptr_t file_snake_head  = 0;
static uintptr_t dir_snake_head   = 0;
static uintptr_t proxy_snake_head = 0;

static void init_g_keys()
{
    for (size_t i = 0; i < GLOBAL_KEY_COUNT; ++i) {
        g_keys[i] = gc_config_mapper[i].config_file;
        g_keys_header[i] = gc_config_mapper[i].header_def;
        g_datatype_def[i] = gc_config_mapper[i].datatype_def;
    }
}

static void die(const char *msg)
{
    fprintf(stderr, A_RED "error: %s" A_RESET "\n", msg);
    exit(1);
}

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static char *skip_ws(char *p)
{
    while (*p && is_space(*p)) p++;
    return p;
}

static int streq(const char *a, const char *b)
{
    while (*a && *b && *a == *b) { a++; b++; }
    return *a == 0 && *b == 0;
}

static int starts_with(const char *s, const char *pfx)
{
    while (*pfx) {
        if (*s++ != *pfx++) return 0;
    }
    return 1;
}

static char *get_memmory_address(int nr, uintptr_t adr)
{
    char *buf = malloc(0x200);
    snprintf(buf, 0x200, "  %-2d " A_WHITE "0x%016" PRIxPTR A_RESET "  ", nr, adr);
    return buf;
}

static void print_matrix_view(void)
{
    size_t d;
    printf(A_BOLD A_YELLOW "\n=== DOMAIN MATRIX MAP ===\n" A_RESET);
    printf(A_DIM " index   domain-name          blocks-base      file_list       dir_list        proxy_list\n" A_RESET);
    for (d = 0; d < domain_count; d++) {
        uintptr_t base = domain_matrix[d * 2 + 1];
        printf("  " A_GREEN "%-6zu" A_RESET " %-20s  "
        A_CYAN "0x%016" PRIxPTR A_RESET "   "
        A_WHITE "0x%016" PRIxPTR A_RESET "  "
        A_WHITE "0x%016" PRIxPTR A_RESET "  "
        A_WHITE "0x%016" PRIxPTR A_RESET "\n",
        d,
        (char*)domain_matrix[d*2],
               base,
               base+0x0000, base+0x3000, base+0x6000
        );
    }
    printf("\n");
}

/* find domain index by name, or (size_t)-1 */
static size_t find_domain(const char *name)
{
    size_t i;
    for (i = 0; i < domain_count; i++) {
        char *dn = (char *)domain_matrix[i * 2];
        if (dn && streq(dn, name)) return i;
    }
    return (size_t)-1;
}

/* allocate a fresh domain slot; returns index */
static size_t alloc_domain(const char *name)
{
    size_t idx;
    char  *copy;
    uintptr_t blocks;

    if (domain_count >= DOMAIN_MATRIX_SLOTS)
        die("too many domains");

    idx = domain_count++;
    copy = malloc(DOMAIN_NAME_MAX);
    if (!copy) die("oom domain name");
    strncpy(copy, name, DOMAIN_NAME_MAX - 1);
    copy[DOMAIN_NAME_MAX - 1] = 0;

    blocks = (uintptr_t)calloc(3, BLOCK_SIZE);
    if (!blocks) die("oom domain blocks");

    domain_matrix[idx * 2 + 0] = (uintptr_t)copy;
    domain_matrix[idx * 2 + 1] = blocks;
    domain_used[idx * 3 + 0] = 0;
    domain_used[idx * 3 + 1] = 0;
    domain_used[idx * 3 + 2] = 0;
    return idx;
}

/* append three strings into the chosen block of a domain.
 * block_off is 0 / 0x3000 / 0x6000  → list_kind 0/1/2
 */
static void append_entry(size_t dom_idx, uintptr_t block_off,
                         const char *a, const char *b, const char *c)
{
    int list_kind = (int)(block_off / BLOCK_SIZE);
    size_t *usedp = &domain_used[dom_idx * 3 + list_kind];
    uintptr_t base = domain_matrix[dom_idx * 2 + 1] + block_off;
    char *p = (char *)base;
    size_t used = *usedp;

    #define COPY_ONE(s) do {                                    \
    size_t n = 0;                                           \
    while (s[n] && n < ENTRY_MAX - 1) n++;                  \
        if (used + n + 1 >= BLOCK_SIZE) die("block overflow");  \
            memcpy(p + used, s, n);                                 \
            used += n;                                              \
            p[used++] = 0;                                          \
    } while (0)

    COPY_ONE(a);
    COPY_ONE(b);
    COPY_ONE(c);
    *usedp = used;
    #undef COPY_ONE
}

/*
 * append a new node at the end of a snake
 * head_ptr is address of the head variable
 * block    is the 0x3000 data pointer to store
 * walk to tail
 */
static void snake_append(uintptr_t *head_ptr, uintptr_t block)
{
    uintptr_t *node = (uintptr_t *)malloc(2 * sizeof(uintptr_t));
    if (!node) die("oom snake node");
    node[0] = block;   /* pointer to the data block */
    node[1] = 0;       /* next = NULL */
    if (*head_ptr == 0) {
        *head_ptr = (uintptr_t)node;
        return;
    }
    {
        uintptr_t *cur = (uintptr_t *)(*head_ptr);
        while (cur[1] != 0)
            cur = (uintptr_t *)(cur[1]);
        cur[1] = (uintptr_t)node;
    }
}

/*
 * build the three snakes from the domain matrix
 * only blocks that actually contain data are linked
 */
static void build_snakes(void)
{
    size_t d;
    for (d = 0; d < domain_count; d++) {
        uintptr_t base = domain_matrix[d * 2 + 1];
        /* file_list  (offset 0) */
        if (domain_used[d * 3 + 0] > 0)
            snake_append(&file_snake_head, base + 0x0000);

        /* dir_list   (offset 0x3000) */
        if (domain_used[d * 3 + 1] > 0)
            snake_append(&dir_snake_head, base + 0x3000);

        /* proxy_list (offset 0x6000) */
        if (domain_used[d * 3 + 2] > 0)
            snake_append(&proxy_snake_head, base + 0x6000);
    }
}

/*
 * free an entire snake
 */
static void snake_free(uintptr_t head)
{
    while (head) {
        uintptr_t *node = (uintptr_t *)head;
        uintptr_t next = node[1];
        free(node);
        head = next;
    }
}

/*
 * given a block pointer, find the domain name that owns it
 */
static const char *domain_name_for_block(uintptr_t block)
{
    size_t d;
    for (d = 0; d < domain_count; d++) {
        uintptr_t base = domain_matrix[d * 2 + 1];
        if (block == base + 0x0000 ||
            block == base + 0x3000 ||
            block == base + 0x6000)
            return (const char *)domain_matrix[d * 2];
    }
    return "?";
}

/* ---------- file I/O ---------- */
static char *read_whole_file(const char *path, size_t *out_len)
{
    int fd;
    struct stat st;
    char *buf;
    ssize_t n;

    fd = open(path, O_RDONLY);
    if (fd < 0) {
        fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
        die("open failed");
    }
    if (fstat(fd, &st) < 0) die("fstat");
    buf = malloc((size_t)st.st_size + 1);
    if (!buf) die("oom file");
    n = read(fd, buf, (size_t)st.st_size);
    if (n < 0) die("read");
    close(fd);
    buf[n] = 0;
    *out_len = (size_t)n;
    return buf;
}

/* count 0x0A, allocate uintptr_t array of pointers into buf */
static uintptr_t *split_lines(char *buf, size_t len, size_t *out_count)
{
    size_t i, cnt = 0;
    uintptr_t *lines;
    char *p;

    for (i = 0; i < len; i++) {
        if (buf[i] == 0x0A) cnt++;
    }
    lines = calloc(cnt + 2, sizeof(uintptr_t));
    if (!lines) die("oom lines");
    p = buf;
    cnt = 0;
    lines[cnt++] = (uintptr_t)p;
    for (i = 0; i < len; i++) {
        if (buf[i] == 0x0A) {
            buf[i] = 0;
            if (i + 1 < len)
                lines[cnt++] = (uintptr_t)(buf + i + 1);
        }
    }
    *out_count = cnt;
    return lines;
}

/* strip comments: first '#' on a line becomes 0x00 */
static void strip_comments(uintptr_t *lines, size_t nlines)
{
    size_t i;
    for (i = 0; i < nlines; i++) {
        char *p = (char *)lines[i];
        while (*p) {
            if (*p == '#') {
                *p = 0;
                break;
            }
            p++;
        }
    }
}

/* ---------- global keyword extraction ---------- */
static int is_global_key(const char *word)
{
    size_t k;
    for (k = 0; k < GLOBAL_KEY_COUNT; k++) {
        if (streq(word, g_keys[k])) {
            return (int)k;
        }
    }
    return -1;
}

/* copy value from after keyword+space up to ';' */
static char *extract_value(char *after_key)
{
    char *start, *end, *copy;
    size_t n;
    start = skip_ws(after_key);
    end = start;
    while (*end && *end != ';') end++;
    if (*end != ';') return NULL;
    n = (size_t)(end - start);
    while (n > 0 && is_space(start[n - 1])) n--;
    copy = malloc(n + 1);
    if (!copy) die("oom value");
    memcpy(copy, start, n);
    copy[n] = 0;
    return copy;
}

/* ---------- process a comma-separated list buffer ---------- */
static void process_list_buffer(size_t dom_idx, int list_kind, char *acc)
{
    char *p = acc;
    char *fields[3];
    int fcnt = 0;
    while (*p) {
        char *tok_start, *tok_end;
        while (*p && (is_space(*p) || *p == '\n' || *p == '\r')) p++;
        if (!*p) break;
        tok_start = p;
        while (*p && *p != ',') p++;
        tok_end = p;
        if (*p == ',') p++;
        while (tok_end > tok_start &&
            (is_space(tok_end[-1]) || tok_end[-1] == '\n' || tok_end[-1] == '\r'))
            tok_end--;
        if (tok_end == tok_start) continue;
        *tok_end = 0;
        fields[fcnt++] = tok_start;
        if (fcnt == 3) {
            append_entry(dom_idx, (uintptr_t)list_kind * BLOCK_SIZE,
                         fields[0], fields[1], fields[2]);
            fcnt = 0;
        }
    }
    if (fcnt != 0) {
        die("list entry count not multiple of 3");
    }
}

/* ---------- parse one buffer (main or included) ---------- */
static void parse_buffer(char *buf, size_t len, int is_main)
{
    uintptr_t *lines;
    size_t nlines, i;
    int in_domain = 0;
    size_t cur_dom = (size_t)-1;
    int cur_list = -1;
    int brace_depth = 0;
    char *list_acc = NULL;
    size_t list_acc_len = 0;

    lines = split_lines(buf, len, &nlines);
    strip_comments(lines, nlines);

    list_acc = malloc(LIST_ACCUM_MAX);
    if (!list_acc) die("oom list accum");
    list_acc[0] = 0;

    for (i = 0; i < nlines; i++) {
        char *line = (char *)lines[i];
        char *p = skip_ws(line);

        if (*p == 0) continue;

        /* closing brace */
        if (*p == '}') {
            if (cur_list >= 0) {
                process_list_buffer(cur_dom, cur_list, list_acc);
                list_acc[0] = 0;
                list_acc_len = 0;
                cur_list = -1;
            }
            if (brace_depth > 0) brace_depth--;
            if (brace_depth == 0) {
                in_domain = 0;
                cur_dom = (size_t)-1;
            }
            continue;
        }

        /* include (main file only, outside domains) */
        if (is_main && !in_domain && starts_with(p, "include")) {
            char *path_start, *path_end, *path;
            size_t plen;
            char *inc_buf;
            size_t inc_len;

            p += 7;
            p = skip_ws(p);
            path_start = p;
            while (*p && *p != ';' && !is_space(*p)) p++;
            path_end = p;
            plen = (size_t)(path_end - path_start);
            if (plen == 0 || plen >= PATH_MAX_LEN) die("bad include path");

            path = malloc(plen + 1);
            if (!path) die("oom include");
            memcpy(path, path_start, plen);
            path[plen] = 0;
            if (path[plen - 1] == ';') path[plen - 1] = 0;

            inc_buf = read_whole_file(path, &inc_len);
            free(path);
            parse_buffer(inc_buf, inc_len, 0);
            free(inc_buf);
            continue;
        }

        /* global keywords */
        if (!in_domain) {
            int k = -1;
            char *word_end = p;
            char saved;
            while (*word_end && !is_space(*word_end) && *word_end != ';')
                word_end++;
            saved = *word_end;
            *word_end = 0;
            k = is_global_key(p);
            *word_end = saved;

            if (k >= 0) {
                char *val;
                if (word_end[0] != ' ' && word_end[0] != '\t')
                    die("global key must be followed by space");
                val = extract_value(word_end);
                if (!val) die("global value missing ';'");
                if (g_vals[k]) free((void *)g_vals[k]);
                g_vals[k] = (uintptr_t)val;
                continue;
            }
        }

        /* inside a domain */
        if (in_domain && cur_dom != (size_t)-1) {

            if (cur_list < 0) {
                if (starts_with(p, "file_list")) {
                    p += 9;
                    p = skip_ws(p);
                    if (*p != '[') die("file_list expects [");
                    cur_list = 0;
                    list_acc[0] = 0;
                    list_acc_len = 0;
                    p = skip_ws(p + 1);
                    if (*p && *p != ']') {
                        size_t l = strlen(p);
                        if (list_acc_len + l + 2 >= LIST_ACCUM_MAX)
                            die("list too large");
                        memcpy(list_acc + list_acc_len, p, l);
                        list_acc_len += l;
                        list_acc[list_acc_len++] = '\n';
                        list_acc[list_acc_len] = 0;
                    }
                    continue;
                }
                if (starts_with(p, "dir_list")) {
                    p += 8;
                    p = skip_ws(p);
                    if (*p != '[') die("dir_list expects [");
                    cur_list = 1;
                    list_acc[0] = 0;
                    list_acc_len = 0;
                    p = skip_ws(p + 1);
                    if (*p && *p != ']') {
                        size_t l = strlen(p);
                        if (list_acc_len + l + 2 >= LIST_ACCUM_MAX)
                            die("list too large");
                        memcpy(list_acc + list_acc_len, p, l);
                        list_acc_len += l;
                        list_acc[list_acc_len++] = '\n';
                        list_acc[list_acc_len] = 0;
                    }
                    continue;
                }
                if (starts_with(p, "proxy_list")) {
                    p += 10;
                    p = skip_ws(p);
                    if (*p != '[') die("proxy_list expects [");
                    cur_list = 2;
                    list_acc[0] = 0;
                    list_acc_len = 0;
                    p = skip_ws(p + 1);
                    if (*p && *p != ']') {
                        size_t l = strlen(p);
                        if (list_acc_len + l + 2 >= LIST_ACCUM_MAX)
                            die("list too large");
                        memcpy(list_acc + list_acc_len, p, l);
                        list_acc_len += l;
                        list_acc[list_acc_len++] = '\n';
                        list_acc[list_acc_len] = 0;
                    }
                    continue;
                }
            }

            if (cur_list >= 0) {
                char *q = skip_ws(p);
                if (*q == ']') {
                    process_list_buffer(cur_dom, cur_list, list_acc);
                    list_acc[0] = 0;
                    list_acc_len = 0;
                    cur_list = -1;
                    continue;
                }
                {
                    size_t l = strlen(p);
                    if (list_acc_len + l + 2 >= LIST_ACCUM_MAX)
                        die("list too large");
                    memcpy(list_acc + list_acc_len, p, l);
                    list_acc_len += l;
                    list_acc[list_acc_len++] = '\n';
                    list_acc[list_acc_len] = 0;
                }
                continue;
            }
        }

        /* domain header: name { */
        if (!in_domain) {
            char *name_end = p;
            char saved;
            char *brace;
            size_t j;
            while (*name_end && !is_space(*name_end) && *name_end != '{') {
                name_end++;
            }
            if (name_end == p) {
                continue;
            }
            saved = *name_end;
            *name_end = 0;
            brace = name_end + 1;
            brace = skip_ws(brace);
            if (*brace != '{') {
                for (j = i + 1; j < nlines; j++) {
                    char *nl = skip_ws((char *)lines[j]);
                    if (*nl == 0) continue;
                    if (*nl == '{') {
                        brace = nl;
                        break;
                    }
                    break;
                }
            }

            if (brace && *brace == '{') {
                size_t idx = find_domain(p);
                if (idx == (size_t)-1)
                    idx = alloc_domain(p);
                cur_dom = idx;
                in_domain = 1;
                brace_depth = 1;
                cur_list = -1;
                *name_end = saved;
                continue;
            }
            *name_end = saved;
        }
    }

    free(list_acc);
    free(lines);
}

/* ---------- final validation ---------- */
static void check_globals(void)
{
    size_t k;
    for (k = 0; k < GLOBAL_KEY_COUNT; k++) {
        if (g_vals[k] == 0) {
            fprintf(stderr, A_RED "missing global: %s" A_RESET "\n", g_keys[k]);
            die("incomplete global config");
        }
    }
}

/* ---------- first dump (by domain matrix) ---------- */
static void print_block(const char *title, uintptr_t base)
{
    const char *p = (const char *)base;
    size_t off = 0;
    int entry = 0;

    printf("    " A_YELLOW "%s" A_RESET ":\n", title);

    while (off + 3 < BLOCK_SIZE) {
        const char *a = p + off;
        size_t la = strlen(a);
        if (la == 0 && p[off + 1] == 0) break;

        off += la + 1;
        const char *b = p + off;
        size_t lb = strlen(b);
        off += lb + 1;
        const char *c = p + off;
        size_t lc = strlen(c);
        off += lc + 1;

        printf("      " A_GREEN "[%d]" A_RESET "  %-45s , %-30s , %s\n",
               entry++, a, b, c);
    }
    if (entry == 0)
        printf("      (empty)\n");
}

static void dump_all(void)
{
    size_t k, d;

    printf("\n" A_BOLD A_CYAN "=== GLOBAL CONFIG ===" A_RESET "\n");
    for (k = 0; k < GLOBAL_KEY_COUNT; k++) {
        printf("  " A_MAGENTA "%-22s" A_RESET " = " A_GREEN "%s" A_RESET "\n",
               g_keys[k], (char *)g_vals[k]);
    }

    printf("\n" A_BOLD A_CYAN "=== DOMAINS (%zu) ===" A_RESET "\n", domain_count);
    for (d = 0; d < domain_count; d++) {
        char *name = (char *)domain_matrix[d * 2];
        uintptr_t base = domain_matrix[d * 2 + 1];

        printf("\n  " A_BOLD A_BLUE "%s" A_RESET " {\n", name);
        print_block("file_list ", base + 0x0000);
        print_block("dir_list  ", base + 0x3000);
        print_block("proxy_list", base + 0x6000);
        printf("  }\n");
    }
    printf("\n");
}

/* ---------- second dump (walk the three snakes) + write .h files ---------- */

/* walk one 0x3000 block:
 *  - print to CLI
 *  - append C array rows to the open FILE*
 */
static void walk_block(uintptr_t block, FILE *hf)
{
    const char *p = (const char *)block;
    size_t off = 0;
    int entry = 0;

    while (off + 3 < BLOCK_SIZE) {
        const char *a = p + off;
        size_t la = strlen(a);
        if (la == 0 && p[off + 1] == 0) break;

        off += la + 1;
        const char *b = p + off;
        size_t lb = strlen(b);
        off += lb + 1;
        const char *c = p + off;
        size_t lc = strlen(c);
        off += lc + 1;

        /* CLI */  // ##################
        printf("        " A_GREEN "%-8s" A_RESET "  %-45s , %-30s , %s\n",
               get_memmory_address(entry, ((uintptr_t) a)), a, b, c);

        /* .h  →  {"a", "b", "c"}, */
        if (hf) {
            fprintf(hf, "    {\"%s\", \"%s\", \"%s\"},\n", a, b, c);
        }

        entry++;
    }
    if (entry == 0)
        printf("        " A_DIM "(empty)" A_RESET "\n");
}

/* walk one complete snake:
 *  - print CLI view
 *  - write every entry into the matching .h file
 */
static void dump_one_snake(const char *title, uintptr_t head, FILE *hf)
{
    int node_nr = 0;

    printf("\n  " A_BOLD A_YELLOW "%s" A_RESET "  "
    A_DIM "(snake walk)" A_RESET "\n", title);
    printf("  " A_DIM "────────────────────────────────────────────────────────────" A_RESET "\n");

    if (head == 0) {
        printf("    " A_DIM "(snake empty)" A_RESET "\n");
        return;
    }

    while (head) {
        uintptr_t *node = (uintptr_t *)head;
        uintptr_t block = node[0];
        const char *dom = domain_name_for_block(block);

        printf("    " A_CYAN "node[%d]" A_RESET "  "
        A_DIM "block=" A_RESET A_WHITE "%p" A_RESET
        "  " A_DIM "domain=" A_RESET A_BLUE "%s" A_RESET "\n",
        node_nr, (void *)block, dom);

        /* optional comment inside the .h so the origin domain is visible */
        if (hf)
            fprintf(hf, "    /* domain: %s */\n", dom);

        walk_block(block, hf);

        head = node[1];
        node_nr++;
    }
}

/* open a .h file, write header guard + array start, return FILE* */
static FILE *open_h_file(const char *keyword)
{
    char fname[64];
    FILE *f;
    snprintf(fname, sizeof(fname), "%s/%s.h", ENDPOINT_HEADER_DIR, keyword);
    f = fopen(fname, "w");
    if (!f) {
        fprintf(stderr, A_RED "cannot create %s\n" A_RESET, fname);
        die("fopen .h failed");
    }
    printf("  " A_GREEN "→ writing %s" A_RESET "\n", fname);
    return f;
}

/* finish and close a .h file */
static void close_h_file(FILE *f, const char *keyword)
{
    if (!f) return;
    (void)keyword;
    fclose(f);
}

static int cmp_domain_len_desc(const void *a, const void *b)
{
    const char *sa = *(const char * const *)a;
    const char *sb = *(const char * const *)b;
    size_t la = strlen(sa);
    size_t lb = strlen(sb);
    if (la != lb)
        return (la < lb) ? 1 : -1;   /* längere zuerst */
        return strcmp(sa, sb);
}

/* Schreibt die sortierte Domain-Liste in den offenen FILE* */
static void write_domain_list_h(FILE *f)
{
    const char **names;
    size_t count = 0;
    size_t i, n;
    fprintf(f, "#include <stddef.h>\n");
    if (domain_count == 0) {
        fprintf(f, "\n/* no domains */\n");
        fprintf(f, "static const char * const GC_DOMAIN_LIST[] = { NULL };\n");
        fprintf(f, "#define GC_DOMAIN_COUNT 0\n");
        return;
    }

    names = malloc(domain_count * sizeof(const char *));
    if (!names) die("oom domain list");

    /* nur Domains aufnehmen, die NICHT ausschließlich im 3. Slot (proxy) liegen */
    for (i = 0; i < domain_count; i++) {
        size_t used_file  = domain_used[i * 3 + 0];
        size_t used_dir   = domain_used[i * 3 + 1];
        size_t used_proxy = domain_used[i * 3 + 2];

        /* ausschließen, wenn nur proxy_list befüllt ist */
        if (used_file == 0 && used_dir == 0 && used_proxy > 0)
            continue;

        names[count++] = (const char *)domain_matrix[i * 2];
    }

    /* nach Länge absteigend sortieren */
    qsort(names, count, sizeof(const char *), cmp_domain_len_desc);

    fprintf(f, "\n/* domains sorted by length (longest first), proxy-only domains excluded */\n");
    fprintf(f, "static const char * const IXXC_ROUTET_DOMAINS[] = {\n");
    for (n = 0; n < count; n++) {
        fprintf(f, "    \"%s\",\n", names[n]);
    }
    fprintf(f, "    NULL\n");
    fprintf(f, "};\n");
    fprintf(f, "#define NR_OF_POSSIBLE_ROUTABLE_DOMAINS %zu\n", count);

    free(names);
}

static void write_global_h(void)
{
    FILE *f;
    size_t k;

    f = open_h_file("global");
    if (!f) return;

    fprintf(f, "/* auto-generated by config_parser – do not edit */\n");
    fprintf(f, "#ifndef GLOBAL_H\n");
    fprintf(f, "#define GLOBAL_H\n\n");

    for (k = 0; k < GLOBAL_KEY_COUNT; k++) {
        if (g_datatype_def[k][0] == 's') {
            fprintf(f, "#define %-24s \"%s\"\n", g_keys_header[k], (char *)g_vals[k]);
        } else if (g_datatype_def[k][0] == 'u') {
            fprintf(f, "#define %-24s %s\n", g_keys_header[k], (char *)g_vals[k]);
        } else {
            printf("ERROR INVALID DATATYPE: %s\n", g_datatype_def[k]);
        }
    }
    write_domain_list_h(f);
    fprintf(f, "\n#endif /* GLOBAL_H */\n");
    close_h_file(f, "global");
}

static void dump_snakes(void)
{
    FILE *hf_file  = NULL;
    FILE *hf_dir   = NULL;
    FILE *hf_proxy = NULL;

    printf("\n" A_BOLD A_CYAN "=== SNAKE VIEW (linked lists of 2×uintptr_t) ===" A_RESET "\n");
    printf(A_DIM "  each node:  [0] = data-block pointer   [1] = next node\n" A_RESET);

    /* create the three .h files */
    hf_file  = open_h_file("file_list");
    hf_dir   = open_h_file("dir_list");
    hf_proxy = open_h_file("proxy_list");


    /* walk each snake: CLI print + write into the matching .h */
    dump_one_snake("file_list  snake", file_snake_head,  hf_file);
    dump_one_snake("dir_list   snake", dir_snake_head,   hf_dir);
    dump_one_snake("proxy_list snake", proxy_snake_head, hf_proxy);


    /* finish the header files */
    close_h_file(hf_file,  "file_list");
    close_h_file(hf_dir,   "dir_list");
    close_h_file(hf_proxy, "proxy_list");
    write_global_h();

    printf("\n" A_BOLD A_GREEN "=== wrote global.h  file_list.h  dir_list.h  proxy_list.h ===" A_RESET "\n\n");
}

int main(void)
{
    init_g_keys();
    const char *path = "ixxc.conf";
    char *buf;
    size_t len;
    memset(g_vals, 0, sizeof(g_vals));
    memset(domain_matrix, 0, sizeof(domain_matrix));
    memset(domain_used, 0, sizeof(domain_used));

    buf = read_whole_file(path, &len);
    parse_buffer(buf, len, 1);
    free(buf);

    check_globals();

    /* first view: classic domain matrix dump */
    dump_all();

    /* build the three snakes from the matrix */
    build_snakes();

    /* second view: walk the snakes + write .h files */
    dump_snakes();

    /* memmory adress layout */
    print_matrix_view();

    /* cleanup */
    {
        size_t k, d;
        for (k = 0; k < GLOBAL_KEY_COUNT; k++) {
            free((void *)g_vals[k]);
        }
        for (d = 0; d < domain_count; d++) {
            free((void *)domain_matrix[d * 2]);
            free((void *)domain_matrix[d * 2 + 1]);
        }
        snake_free(file_snake_head);
        snake_free(dir_snake_head);
        snake_free(proxy_snake_head);
    }
    return 0;
}
