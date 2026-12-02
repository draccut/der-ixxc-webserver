#include "../../header/prod/path_walk.h"
#include "../../header/prod/walk_table.h"

static unsigned char *expected_buffer = NULL;
static size_t lenbuf = 0;
static size_t counter_callback_calls = 0;
static WalkTable g_table;                                       /* ls file system matrix */
static size_t refcounted = 0;

static void walk_table_init(WalkTable *t);
static int  walk_table_push(
    WalkTable *t, const char *path,
    const char *name, char kind
);
static void walk_table_free(WalkTable *t);
static void walk_table_print(
    const WalkTable *table,
    size_t length
);

static int callback_char_counter(int argc, char **argv);        /* max pointer to paths in File-Sharing-CMS */
static int callback_collect_and_print(int argc, char **argv);
static int callback_collect_and_process(int argc, char **argv);

static int  walk_recursive(const char *base_path, walk_fn_t fn);

static void walk_table_init(WalkTable *t)
{
    if (t == NULL) {
        return;
    }
    t->rows = NULL;
    t->len = 0;
    t->capacity = 0;
}

static void walk_table_free(WalkTable *t)
{
    if (t == NULL) {
        return;
    }
    free(t->rows);
    t->rows = NULL;
    t->len = 0;
    t->capacity = 0;
}

static int walk_table_push(WalkTable *t, const char *path, const char *name, char kind)
{
    WalkEntry *nr;
    WalkEntry *e;
    size_t ncap;
    if (t == NULL) {
        return -1;
    }
    if (t->len == t->capacity) {
        ncap = t->capacity != 0 ? t->capacity * 2 : 8;
        nr = realloc(t->rows, ncap * sizeof(*nr));
        if (nr == NULL) {
            return -1;
        }
        t->rows = nr;
        t->capacity = ncap;
    }
    e = &t->rows[t->len++];
    memset(e, 0, sizeof(*e));
    snprintf(e->path, sizeof(e->path), "%s", path != NULL ? path : "");
    snprintf(e->name, sizeof(e->name), "%s", name != NULL ? name : "");
    e->kind = kind != '\0' ? kind : '?';
    return 0;
}

/*
static unsigned char *table_render(const char *root, const WalkTable *t, size_t *out_len)
{
    size_t i;
    size_t w_idx = 4;
    size_t w_kind = 4;
    size_t w_name = 4;
    size_t w_path = 4;
    size_t n;
    size_t w;
    char *buf = NULL;
    size_t buf_sz = 0;
    FILE *ms;
    if (t == NULL) {
        return NULL;
    }
    ms = open_memstream(&buf, &buf_sz);
    if (ms == NULL) {
        return NULL;
    }
    for (i = 0; i < t->len; i++) {
        n = (size_t)snprintf(NULL, 0, "%zu", i);
        if (n > w_idx) {
            w_idx = n;
        }
        n = strlen(t->rows[i].name);
        if (n > w_name) {
            w_name = n;
        }
        n = strlen(t->rows[i].path);
        if (n > w_path) {
            w_path = n;
        }
    }
    w = w_idx + w_kind + w_name + w_path + 11;
    fprintf(ms, "walking: %s\n", root != NULL ? root : ".");
    fputc('+', ms);
    for (i = 0; i < w; i++) {
        fputc('-', ms);
    }
    fputc('+', ms);
    fputc('\n', ms);
    fprintf(ms, "| %-*s | %-*s | %-*s | %-*s |\n",
            (int)w_idx, "#",
            (int)w_kind, "kind",
            (int)w_name, "name",
            (int)w_path, "path");
    fputc('+', ms);
    for (i = 0; i < w; i++) {
        fputc('-', ms);
    }
    fputc('+', ms);
    fputc('\n', ms);
    for (i = 0; i < t->len; i++) {
        char kbuf[2];
        kbuf[0] = t->rows[i].kind;
        kbuf[1] = '\0';
        fprintf(ms, "| %-*zu | %-*s | %-*s | %-*s |\n",
                (int)w_idx, i,
                (int)w_kind, kbuf,
                (int)w_name, t->rows[i].name,
                (int)w_path, t->rows[i].path);
    }
    fputc('+', ms);
    for (i = 0; i < w; i++) {
        fputc('-', ms);
    }
    fputc('+', ms);
    fputc('\n', ms);
    fprintf(ms, "rows: %zu\n", t->len);
    if (fflush(ms) != 0) {
        fclose(ms);
        free(buf);
        return NULL;
    }
    fclose(ms);
    if (out_len != NULL) {
        *out_len = buf_sz;
    }
    return (unsigned char *)buf;
}
*/

/*
 * collect rows: argv[1]=path, argv[2]=name, argv[3]=kind
 */
static int callback_collect_and_print(int argc, char **argv)
{
    const char *path;
    const char *name;
    char kind;
    if (argc < 4 || !argv) return 0;
    path = argv[1] ? argv[1] : "";
    name = argv[2] ? argv[2] : "";
    kind = argv[3] && argv[3][0] ? argv[3][0] : '?';
    if (walk_table_push(&g_table, path, name, kind) < 0) {
        return -1;
    }
    printf("%s\n", path);
    counter_callback_calls++;
    return 0;
}

static int callback_collect_and_process(int argc, char **argv)
{
    const char *path;
    const char *name;
    char kind;
    if (argc < 4 || !argv) return 0;
    path = argv[1] ? argv[1] : "";
    name = argv[2] ? argv[2] : "";
    kind = argv[3] && argv[3][0] ? argv[3][0] : '?';
    if (walk_table_push(&g_table, path, name, kind) < 0) {
        return -1;
    }
    printf("%s\n", path);
    counter_callback_calls++;
    return 0;
}

static int callback_char_counter(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    ++counter_callback_calls;
    return 0;
}

/*
static int table_reserve(WalkTable *table, size_t need)
{
    WalkEntry *new_rows;
    size_t new_capacity;
    if (table == NULL) {
        return -1;
    }
    if (need <= table->capacity) {
        return 0;
    }
    new_capacity = table->capacity ? table->capacity * 2 : 64;
    while (new_capacity < need) {
        new_capacity *= 2;
    }
    new_rows = realloc(table->rows, new_capacity * sizeof(*new_rows));
    if (new_rows == NULL) {
        return -1;
    }
    table->rows = new_rows;
    table->capacity = new_capacity;
    return 0;
}
*/

static int pb_flush(PrintBuf *print_buf)
{
    unsigned char *new_buffer;
    if (print_buf == NULL || print_buf->length == 0) {
        return 0;
    }
    if (fwrite(print_buf->data, 1, print_buf->length, stdout) != print_buf->length) {
        return -1;
    }
    new_buffer = realloc(expected_buffer, lenbuf + print_buf->length);
    if (new_buffer == NULL) {
        return -1;
    }
    expected_buffer = new_buffer;
    memcpy(expected_buffer + lenbuf, print_buf->data, print_buf->length);
    lenbuf += print_buf->length;
    print_buf->length = 0;
    return 0;
}

static int pb_printf(PrintBuf *print_buf, const char *format, ...)
{
    va_list args;
    int written;
    size_t available;
    if (print_buf == NULL || print_buf->data == NULL) {
        return -1;
    }
    for (;;) {
        available = print_buf->capacity - print_buf->length;
        va_start(args, format);
        written = vsnprintf(print_buf->data + print_buf->length, available, format, args);
        va_end(args);
        if (written < 0) {
            return -1;
        }
        if ((size_t)written < available) {
            print_buf->length += (size_t)written;
            return written;
        }
        if (pb_flush(print_buf) != 0) {
            return -1;
        }
        if ((size_t)written + 1 > print_buf->capacity) {
            return -1;
        }
    }
}

static void walk_table_print(const WalkTable *table, size_t length)
{
    size_t index;
    size_t width_index = 4;
    size_t width_kind = 4;
    size_t width_name = 4;
    size_t width_path = 4;
    size_t name_length;
    size_t path_length;
    size_t total_width;
    int snprintf_result;
    PrintBuf print_buf;
    char kind_buf[2];
    if (table == NULL) {
        return;
    }
    print_buf.capacity = length + 1;
    print_buf.length = 0;
    print_buf.data = (char *)malloc(print_buf.capacity);
    if (print_buf.data == NULL) {
        fprintf(stderr, "table_print: malloc failed\n");
        return;
    }
    free(expected_buffer);
    expected_buffer = NULL;
    lenbuf = 0;
    for (index = 0; index < table->len; index++) {
        snprintf_result = snprintf(NULL, 0, "%zu", index);
        if (snprintf_result > 0 && (size_t)snprintf_result > width_index) {
            width_index = (size_t)snprintf_result;
        }
        name_length = strlen(table->rows[index].name);
        if (name_length > width_name) {
            width_name = name_length;
        }
        path_length = strlen(table->rows[index].path);
        if (path_length > width_path) {
            width_path = path_length;
        }
    }
    total_width = width_index + width_kind + width_name + width_path + 11;
    pb_printf(&print_buf, "+");
    for (index = 0; index < total_width; index++) {
        pb_printf(&print_buf, "%c", '-');
    }
    pb_printf(&print_buf, "+\n");
    pb_printf(&print_buf, "| %-*s | %-*s | %-*s | %-*s |\n",
              (int)width_index, "#",
              (int)width_kind, "kind",
              (int)width_name, "name",
              (int)width_path, "path");
    pb_printf(&print_buf, "+");
    for (index = 0; index < total_width; index++) {
        pb_printf(&print_buf, "%c", '-');
    }
    pb_printf(&print_buf, "+\n");
    for (index = 0; index < table->len; index++) {
        kind_buf[0] = table->rows[index].kind;
        kind_buf[1] = '\0';
        pb_printf(&print_buf, "| %-*zu | %-*s | %-*s | %-*s |\n",
                  (int)width_index, index,
                  (int)width_kind, kind_buf,
                  (int)width_name, table->rows[index].name,
                  (int)width_path, table->rows[index].path);
    }
    pb_printf(&print_buf, "+");
    for (index = 0; index < total_width; index++) {
        pb_printf(&print_buf, "%c", '-');
    }
    pb_printf(&print_buf, "+\n");
    pb_printf(&print_buf, "rows: %zu\n", table->len);
    (void)pb_flush(&print_buf);
    free(print_buf.data);
}

static int walk_recursive(const char *base_path, walk_fn_t fn)
{
    char path[0x1000];
    struct stat status;
    DIR *directory;
    struct dirent *entry;
    int result;
    const char *slash;
    const char *basename;
    char kind[2];
    char *argv[5];
    if (base_path == NULL || fn == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (lstat(base_path, &status) != 0) {
        return -1;
    }
    slash = strrchr(base_path, '/');
    basename = slash ? slash + 1 : base_path;
    kind[0] = '?';
    kind[1] = '\0';
    if (S_ISREG(status.st_mode)) {
        kind[0] = 'f';
    } else if (S_ISDIR(status.st_mode)) {
        kind[0] = 'd';
    } else if (S_ISLNK(status.st_mode)) {
        kind[0] = 'l';
    }
    argv[0] = "walk";
    argv[1] = (char *)base_path;
    argv[2] = (char *)basename;
    argv[3] = kind;
    argv[4] = NULL;
    result = fn(4, argv);
    if (result != 0) {
        return result;
    }
    if (!S_ISDIR(status.st_mode)) {
        return 0;
    }
    directory = opendir(base_path);
    if (directory == NULL) {
        return -1;
    }
    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        if (snprintf(path, sizeof(path), "%s/%s", base_path, entry->d_name) >= (int)sizeof(path)) {
            errno = ENAMETOOLONG;
            closedir(directory);
            return -1;
        }
        result = walk_recursive(path, fn);
        if (result != 0) {
            closedir(directory);
            return result;
        }
    }
    if (closedir(directory) != 0) {
        return -1;
    }
    return 0;
}

void build_html_by_walk(const char *path_html, char **source, char **endpoint, size_t *index)
{
    (void)source;
    (void)endpoint;
    (void)index;
    const char *walk_root = path_html;
    counter_callback_calls = 0;
    walk_table_init(&g_table);
    walk_recursive(walk_root, callback_char_counter);
    refcounted = counter_callback_calls;
    counter_callback_calls = 0;
    walk_recursive(walk_root, callback_collect_and_print);
    walk_table_print(&g_table, refcounted);
    counter_callback_calls = 0;
    walk_recursive(walk_root, callback_collect_and_process);
    walk_table_free(&g_table);
}
