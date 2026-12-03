#include "../../header/prod/frontend_res.h"

#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <ftw.h>

#ifdef USE_TEST_ENDPOINTS
#define CMS_OUT_ROOT "build/generated/test/cms"
#else
#define CMS_OUT_ROOT "build/generated/prod/cms"
#endif

#define CMS_TYPE_FOLDER 'f'
#define CMS_TYPE_MEDIA  'm'

struct object;

struct interface {
    int  (*interface_init)(struct object *obj, size_t expected);
    int  (*interface_push)(struct object *obj, uint64_t item);
    int  (*interface_process)(struct object *obj);
    void (*interface_free)(struct object *obj);
};

struct object {
    size_t length;
    size_t capacity;
    uint64_t *data;
    const struct interface *ops;
    void *private_data;
};

struct cms_node {
    char *name;
    char *endpoint;
    int type;
    struct object children;
};

struct chmod_ctx {
    mode_t mode;
    int    err;
};

static mode_t g_chmod_mode;

static int mkdir_p(const char *path, mode_t mode);
static int chmod_cb_real(const char *fpath, const struct stat *sb, int typeflag, struct FTW *ftwbuf);
static int remove_cb(const char *fpath, const struct stat *sb, int typeflag, struct FTW *ftwbuf);
static int remove_path_recursive(const char *path);
static int chmod_recursive(const char *path, mode_t mode);
static int mkdir_p_chmod(const char *path, mode_t mode);
static int mkdir_p_by_path(const char *dir_path);
static int default_init(struct object *obj, size_t expected);
static int default_push(struct object *obj, uint64_t item);
static int default_process(struct object *obj);
static void default_free(struct object *obj);
static void object_bind(struct object *obj, const struct interface *ops);
static int object_init(struct object *obj, size_t expected);
static int object_push(struct object *obj, uint64_t item);
static void object_free(struct object *obj);
static const char *cms_css_blob(void);
static const char *cms_js_blob(void);
static int join_path(char *dst, size_t dst_sz, const char *dir, const char *name);
static char *json_escape(const char *s);
static char *html_escape(const char *s);
static int cms_node_init(struct cms_node *n, const char *name, const char *endpoint, int type);
static int cms_node_add_child(struct cms_node *parent, struct cms_node *child);
static void cms_node_free_tree(struct cms_node *n);
static int cms_write_map_json(FILE *fp, const struct cms_node *folder, const char *parent_html);
static int cms_write_folder_page(const char *out_dir, const struct cms_node *folder, const char *parent_html);
static int cms_generate(const char *out_root, const struct cms_node *root);

static const char *cms_css_blob(void) {
    return CSS_BLOB;
}

static const char *cms_js_blob(void)  {
    return JS_BLOB;
}

static int chmod_cb_real(const char *fpath, const struct stat *sb, int typeflag, struct FTW *ftwbuf)
{
    (void)sb;
    (void)typeflag;
    (void)ftwbuf;
    if (chmod(fpath, g_chmod_mode) != 0) {
        perror(fpath);
        return -1;
    }
    return 0;
}

static int remove_cb(const char *fpath, const struct stat *sb, int typeflag, struct FTW *ftwbuf)
{
    (void)sb;
    (void)typeflag;
    (void)ftwbuf;
    if (remove(fpath) != 0) {
        perror(fpath);
        return -1;
    }
    return 0;
}

static int remove_path_recursive(const char *path)
{
    struct stat st;
    if (!path || !*path) {
        errno = EINVAL;
        return -1;
    }
    if (stat(path, &st) != 0) {
        if (errno == ENOENT) {
            return 0;
        }
        return -1;
    }
    if (S_ISDIR(st.st_mode)) {
        return nftw(path, remove_cb, 64, FTW_DEPTH | FTW_PHYS);
    }
    return remove(path);
}

static int chmod_recursive(const char *path, mode_t mode)
{
    struct stat st;
    if (!path || !*path) {
        errno = EINVAL;
        return -1;
    }
    if (stat(path, &st) != 0) {
        return -1;
    }
    g_chmod_mode = mode;
    if (S_ISDIR(st.st_mode)) {
        return nftw(path, chmod_cb_real, 64, FTW_PHYS);
    }
    return chmod(path, mode);
}

static int mkdir_p_chmod(const char *path, mode_t mode)
{
    if (mkdir_p(path, 0700) != 0) {
        return -1;
    }
    return chmod_recursive(path, mode);
}

/*
 * @return: 0: ok
 * @return: 1: error
 */
__attribute__((unused))
static int mkdir_p_by_path(const char *dir_path)
{
    const char *p = dir_path;
    if (remove_path_recursive(p) != 0) {
        perror("remove_path_recursive");
        return 1;
    }
    printf("gelöscht: %s\n", p);
    if (mkdir_p_chmod(p, 0700) != 0) {
        perror("mkdir_p_chmod");
        return 1;
    }
    printf("angelegt + 0700: %s\n", p);
    return 0;
}

static int default_init(struct object *obj, size_t expected)
{
    if (!obj) {
        return -EINVAL;
    }
    if (expected == 0) {
        expected = 1;
    }
    obj->data = calloc(expected, sizeof(*obj->data));
    if (!obj->data) {
        return -ENOMEM;
    }
    obj->length = 0;
    obj->capacity = expected;
    return 0;
}

static int default_push(struct object *obj, uint64_t item)
{
    if (!obj) {
        return -EINVAL;
    }
    if (obj->length >= obj->capacity) {
        size_t new_cap = obj->capacity ? obj->capacity * 2 : 1;
        uint64_t *tmp = realloc(obj->data, new_cap * sizeof(*obj->data));
        if (!tmp) {
            return -ENOMEM;
        }
        obj->data = tmp;
        obj->capacity = new_cap;
    }
    obj->data[obj->length++] = item;
    return 0;
}

static int default_process(struct object *obj)
{
    size_t i;
    if (!obj || !obj->data) {
        return -EINVAL;
    }
    for (i = 0; i < obj->length; i++) {
        printf("slot[%zu] = 0x%llx\n", i, (unsigned long long)obj->data[i]);
    }
    return 0;
}

static void default_free(struct object *obj)
{
    if (!obj) {
        return;
    }
    free(obj->data);
    obj->data = NULL;
    obj->length = 0;
    obj->capacity = 0;
    obj->private_data = NULL;
}

static const struct interface default_ops = {
    .interface_init = default_init,
    .interface_push = default_push,
    .interface_process = default_process,
    .interface_free = default_free,
};

static void object_bind(struct object *obj, const struct interface *ops)
{
    if (!obj) {
        return;
    }
    memset(obj, 0, sizeof(*obj));
    obj->ops = ops;
}

static int object_init(struct object *obj, size_t expected)
{
    if (!obj || !obj->ops || !obj->ops->interface_init) {
        return -EINVAL;
    }
    return obj->ops->interface_init(obj, expected);
}

static int object_push(struct object *obj, uint64_t item)
{
    if (!obj || !obj->ops || !obj->ops->interface_push) {
        return -EINVAL;
    }
    return obj->ops->interface_push(obj, item);
}

static void object_free(struct object *obj)
{
    if (!obj || !obj->ops || !obj->ops->interface_free) {
        return;
    }
    obj->ops->interface_free(obj);
}

/*
 * mkdir_p create directory path recursively with permissions
 * like:
 *
 * mkdir -p $p && chmod 700 -R $p
 *
 * returns  0 on success
 * returns -1 on error
 */
static int mkdir_p(const char *path, mode_t mode)
{
    char tmp[0x1000];
    size_t len;
    size_t i;
    if (!path || !path[0]) {
        errno = EINVAL;
        return -1;
    }
    len = strlen(path);
    if (len >= sizeof(tmp)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(tmp, path, len + 1);
    for (i = 1; i < len; i++) {
        if (tmp[i] != '/') {
            continue;
        }
        tmp[i] = '\0';
        if (tmp[0] != '\0') {
            if (mkdir(tmp, mode) != 0 && errno != EEXIST) {
                return -1;
            }
        }
        tmp[i] = '/';
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

/*
 * write dir/name into dst that is a null terminated string
 * returns  0 on success
 * returns -1 if truncated
 */
static int join_path(char *dst, size_t dst_sz, const char *dir, const char *name)
{
    int n;
    if (!dst || dst_sz == 0 || !dir || !name) {
        return -1;
    }
    n = snprintf(dst, dst_sz, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= dst_sz) {
        return -1;
    }
    return 0;
}

static char *json_escape(const char *s)
{
    size_t i;
    size_t len;
    size_t cap;
    char *out;
    size_t o;
    if (!s) {
        s = "";
    }
    len = strlen(s);
    cap = len * 6 + 1;
    out = malloc(cap);
    if (!out) {
        return NULL;
    }
    o = 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\"' || c == '\\') {
            out[o++] = '\\';
            out[o++] = (char)c;
        } else if (c == '\n') {
            out[o++] = '\\';
            out[o++] = 'n';
        } else if (c == '\r') {
            out[o++] = '\\';
            out[o++] = 'r';
        } else if (c == '\t') {
            out[o++] = '\\';
            out[o++] = 't';
        } else if (c < 0x20) {
            o += (size_t)snprintf(out + o, cap - o, "\\u%04x", c);
        } else {
            out[o++] = (char)c;
        }
    }
    out[o] = '\0';
    return out;
}

/*
 * html_escape ,  heap buffer with HTML entity escapes for text nodes.
 * Caller frees. Returns NULL on OOM.
 */
static char *html_escape(const char *s)
{
    size_t i;
    size_t len;
    size_t cap;
    char *out;
    size_t o;
    if (!s) {
        s = "";
    }
    len = strlen(s);
    cap = len * 6 + 1;
    out = malloc(cap);
    if (!out) {
        return NULL;
    }
    o = 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '&') {
            memcpy(out + o, "&amp;", 5);
            o += 5;
        } else if (c == '<') {
            memcpy(out + o, "&lt;", 4);
            o += 4;
        } else if (c == '>') {
            memcpy(out + o, "&gt;", 4);
            o += 4;
        } else if (c == '\"') {
            memcpy(out + o, "&quot;", 6);
            o += 6;
        } else {
            out[o++] = (char)c;
        }
    }
    out[o] = '\0';
    return out;
}

__attribute__((unused))
static int cms_node_init(struct cms_node *n, const char *name, const char *endpoint, int type)
{
    int rc;
    if (!n || !name || !endpoint) {
        return -EINVAL;
    }
    memset(n, 0, sizeof(*n));
    n->name = strdup(name);
    n->endpoint = strdup(endpoint);
    if (!n->name || !n->endpoint) {
        free(n->name);
        free(n->endpoint);
        n->name = NULL;
        n->endpoint = NULL;
        return -ENOMEM;
    }
    n->type = type;
    object_bind(&n->children, &default_ops);
    rc = object_init(&n->children, 4);
    if (rc) {
        free(n->name);
        free(n->endpoint);
        n->name = NULL;
        n->endpoint = NULL;
        return rc;
    }
    return 0;
}

/*
 * take ownership of child pointer in parent vector
 */
__attribute__((unused))
static int cms_node_add_child(struct cms_node *parent, struct cms_node *child)
{
    if (!parent || !child) {
        return -EINVAL;
    }
    return object_push(&parent->children, (uint64_t)(uintptr_t)child);
}

/*
 * free node and all descendants post-order
 */
__attribute__((unused))
static void cms_node_free_tree(struct cms_node *n)
{
    size_t i;
    if (!n) {
        return;
    }
    for (i = 0; i < n->children.length; i++) {
        struct cms_node *ch =
        (struct cms_node *)(uintptr_t)n->children.data[i];
        cms_node_free_tree(ch);
    }
    object_free(&n->children);
    free(n->name);
    free(n->endpoint);
    free(n);
}

/*
 * here are map.json the API document file for client side JavaScript
 * also index.html is generated here for every directory inside the cms folders
 * parent_html: relative href to parent index, or NULL for root.
 */
static int cms_write_map_json(FILE *fp, const struct cms_node *folder, const char *parent_html)
{
    char *jn;
    char *ph;
    size_t i;
    if (!fp || !folder) {
        return -EINVAL;
    }
    jn = json_escape(folder->name);
    if (!jn) {
        return -ENOMEM;
    }
    fputs("{\n", fp);
    fprintf(fp, "  \"name\": \"%s\",\n", jn);
    fputs("  \"type\": \"folder\",\n", fp);
    free(jn);
    if (parent_html && parent_html[0]) {
        ph = json_escape(parent_html);
        if (!ph) {
            return -ENOMEM;
        }
        fprintf(fp, "  \"parentHtml\": \"%s\",\n", ph);
        free(ph);
    } else {
        fputs("  \"parentHtml\": null,\n", fp);
    }
    fputs("  \"contents\": [\n", fp);
    for (i = 0; i < folder->children.length; i++) {
        struct cms_node *ch =
        (struct cms_node *)(uintptr_t)folder->children.data[i];
        char *cn;
        const char *comma = (i + 1 < folder->children.length) ? "," : "";
        cn = json_escape(ch->name);
        if (!cn) {
            return -ENOMEM;
        }
        if (ch->type == CMS_TYPE_FOLDER) {
            char href[0x400];
            char *jh;
            if (snprintf(href, sizeof(href), "%s/index.html", ch->name) >= (int)sizeof(href)) {
                free(cn);
                return -ENAMETOOLONG;
            }
            jh = json_escape(href);
            if (!jh) {
                free(cn);
                return -ENOMEM;
            }
            fprintf(fp, "    {\"type\":\"folder\",\"name\":\"%s\"," "\"href\":\"%s\",\"contents\":[]}%s\n", cn, jh, comma);
            free(jh);
        } else {
            char *jp = json_escape(ch->endpoint);
            if (!jp) {
                free(cn);
                return -ENOMEM;
            }
            fprintf(fp, "    {\"type\":\"file\",\"name\":\"%s\"," "\"path\":\"%s\"}%s\n", cn, jp, comma);
            free(jp);
            fprintf(stdout, "ENDPOINT %s\n", ch->endpoint);
        }
        free(cn);
    }
    fputs("  ]\n}\n", fp);
    return 0;
}

/*
 * here index.html with embedded CSS/JS + MAP_DATA
 * and map.json into out_dir. Recurses into child folders.
 */
static int cms_write_folder_page(const char *out_dir, const struct cms_node *folder, const char *parent_html)
{
    char path_html[0x1000];
    char path_json[0x1000];
    FILE *fp;
    char *title_esc;
    char *jn;
    char *ph;
    const char *css = cms_css_blob();
    const char *js = cms_js_blob();
    size_t i;
    int rc;
    if (!out_dir || !folder) {
        return -EINVAL;
    }
    if (mkdir_p(out_dir, 0755) != 0) {
        fprintf(stderr, "mkdir_p('%s'): %s\n", out_dir, strerror(errno));
        return -1;
    }
    if (join_path(path_json, sizeof(path_json), out_dir, "map.json") != 0) {
        return -ENAMETOOLONG;
    }
    if (join_path(path_html, sizeof(path_html), out_dir, "index.html") != 0) {
        return -ENAMETOOLONG;
    }
    fp = fopen(path_json, "w");
    if (!fp) {
        fprintf(stderr, "fopen('%s'): %s\n", path_json, strerror(errno));
        return -1;
    }
    rc = cms_write_map_json(fp, folder, parent_html);
    fclose(fp);
    if (rc != 0) {
        return rc;
    }
    fp = fopen(path_html, "w");
    if (!fp) {
        fprintf(stderr, "fopen('%s'): %s\n", path_html, strerror(errno));
        return -1;
    }
    title_esc = html_escape(folder->name);
    if (!title_esc) {
        title_esc = strdup("Explorer");
        if (!title_esc) {
            fclose(fp);
            return -ENOMEM;
        }
    }
    fprintf(fp,
            "<!DOCTYPE html>\n"
            "<html lang=\"de\">\n"
            "<head>\n"
            "<meta charset=\"utf-8\">\n"
            "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
            "<title>%s</title>\n"
            "<style>%s</style>\n"
            "</head>\n"
            "<body>\n"
            "<header>\n"
            "  <button type=\"button\" class=\"back-btn\" style=\"display:none\">← Zurück</button>\n"
            "  <h1>%s</h1>\n"
            "  <input type=\"text\" id=\"textfeld_home\" placeholder=\"YouTube Suche . . . \" autocomplete=\"off\">\n"
            "</header>\n"
            "<div class=\"action-up\"></div>\n"
            "<div id=\"fileExplorer\"></div>\n"
            "<script>\n"
            "const MAP_DATA = {\n"
            "  name: \"",
            title_esc, css, title_esc);
    jn = json_escape(folder->name);
    fputs(jn ? jn : "", fp);
    free(jn);
    fputs("\",\n  type: \"folder\",\n", fp);
    if (parent_html && parent_html[0]) {
        ph = json_escape(parent_html);
        fprintf(fp, "  parentHtml: \"%s\",\n", ph ? ph : "");
        free(ph);
    } else {
        fputs("  parentHtml: null,\n", fp);
    }
    fputs("  contents: [\n", fp);
    for (i = 0; i < folder->children.length; i++) {
        struct cms_node *ch =
        (struct cms_node *)(uintptr_t)folder->children.data[i];
        char *cn = json_escape(ch->name);
        const char *comma = (i + 1 < folder->children.length) ? "," : "";
        if (!cn) {
            fclose(fp);
            free(title_esc);
            return -ENOMEM;
        }
        if (ch->type == CMS_TYPE_FOLDER) {
            char href[0x400];
            char *jh;
            snprintf(href, sizeof(href), "%s/index.html", ch->name);
            jh = json_escape(href);
            fprintf(fp,
                    "    { type: \"folder\", name: \"%s\", href: \"%s\", contents: [] }%s\n",
                    cn, jh ? jh : "", comma);
            free(jh);
        } else {
            char *jp = json_escape(ch->endpoint);
            fprintf(fp,
                    "    { type: \"file\", name: \"%s\", path: \"%s\" }%s\n",
                    cn, jp ? jp : "", comma);
            free(jp);
        }
        free(cn);
    }
    fputs("  ]\n};\n", fp);
    fputs(js, fp);
    fputs("\n</script>\n</body>\n</html>\n", fp);
    fclose(fp);
    free(title_esc);
    fprintf(stderr, "wrote %s (%zu items)\n", path_html, folder->children.length);
    for (i = 0; i < folder->children.length; i++) {
        struct cms_node *ch =
        (struct cms_node *)(uintptr_t)folder->children.data[i];
        char child_dir[0x1000];
        if (ch->type != CMS_TYPE_FOLDER) {
            continue;
        }
        if (join_path(child_dir, sizeof(child_dir), out_dir, ch->name) != 0) {
            return -ENAMETOOLONG;
        }
        rc = cms_write_folder_page(child_dir, ch, "../index.html");
        if (rc != 0) {
            return rc;
        }
    }
    return 0;
}

__attribute__((unused))
static int cms_generate(const char *out_root, const struct cms_node *root)
{
    if (!out_root || !root) {
        return -EINVAL;
    }
    if (root->type != CMS_TYPE_FOLDER) {
        fprintf(stderr, "cms root must be a folder\n");
        return -EINVAL;
    }
    return cms_write_folder_page(out_root, root, NULL);
}

#ifdef USE_TEST_ENDPOINTS
static struct cms_node *test_build_sample_tree(void)
{
    struct cms_node *root;
    struct cms_node *f1;
    struct cms_node *f2;
    struct cms_node *dir;
    int rc;
    root = calloc(1, sizeof(*root));
    f1 = calloc(1, sizeof(*f1));
    f2 = calloc(1, sizeof(*f2));
    dir = calloc(1, sizeof(*dir));
    if (!root || !f1 || !f2 || !dir) {
        free(root);
        free(f1);
        free(f2);
        free(dir);
        return NULL;
    }
    rc = cms_node_init(root, "Mediathek", ".", CMS_TYPE_FOLDER);
    if (rc) {
        goto fail;
    }
    rc = cms_node_init(f1, "alpha.mp3", "media/alpha.mp3", CMS_TYPE_MEDIA);
    if (rc) {
        goto fail;
    }
    rc = cms_node_init(f2, "beta.mp3", "media/beta.mp3", CMS_TYPE_MEDIA);
    if (rc) {
        goto fail;
    }
    rc = cms_node_init(dir, "F0", "F0", CMS_TYPE_FOLDER);
    if (rc) {
        goto fail;
    }
    rc = cms_node_add_child(root, f1);
    if (rc) {
        goto fail;
    }
    f1 = NULL;
    rc = cms_node_add_child(root, f2);
    if (rc) {
        goto fail;
    }
    f2 = NULL;
    rc = cms_node_add_child(root, dir);
    if (rc) {
        goto fail;
    }
    dir = NULL;
    return root;
    fail:
    if (f1) {
        cms_node_free_tree(f1);
    }
    if (f2) {
        cms_node_free_tree(f2);
    }
    if (dir) {
        cms_node_free_tree(dir);
    }
    if (root) {
        cms_node_free_tree(root);
    }
    return NULL;
}

int run_cms_tests()
{
    mkdir_p_by_path(CMS_OUT_ROOT);
    struct cms_node *root;
    int rc;
    root = test_build_sample_tree();
    if (!root) {
        fprintf(stderr, "test tree alloc/init failed\n");
        return 1;
    }
    rc = cms_generate(CMS_OUT_ROOT, root);
    if (rc != 0) {
        fprintf(stderr, "cms_generate failed: %d\n", rc);
        cms_node_free_tree(root);
        return 1;
    }
    fprintf(stderr,
            "\nDone. Serve HTML from '%s'.\n"
            "Media paths printed as ENDPOINT lines above.\n",
            CMS_OUT_ROOT);
    cms_node_free_tree(root);
    return 0;
}
#endif
