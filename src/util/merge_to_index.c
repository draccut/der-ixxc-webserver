#define _XOPEN_SOURCE 700

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>

typedef struct {
    char **items; size_t n;
} List;

static void list_add(List *L, const char *s) {
    if(!s) return;
    char *d = strdup(s);
    if(!d) return;
    char **tmp = realloc(L->items, (L->n + 1) * sizeof(char*));
    if(!tmp){ free(d); return; }
    L->items = tmp; L->items[L->n++] = d;
}

static void list_free(List *L) {
    if(!L) return;
    for(size_t i=0;i<L->n;i++) free(L->items[i]);
    free(L->items); L->items = NULL; L->n = 0;
}

static const char *ext(const char *p)
{
    const char *s = strrchr(p, '.');
    return s ? s+1 : "";
}

static int is_css(const char *e){
    return e && !strcasecmp(e,"css");
}

static int is_js(const char *e){
    return e && !strcasecmp(e,"js");
}

static int is_html(const char *e){
    return e && (!strcasecmp(e,"html")||!strcasecmp(e,"htm")||!strcasecmp(e,"xhtml")||!strcasecmp(e,"php"));
}

static int is_image(const char *e)
{
    return e && (!strcasecmp(e,"png")||!strcasecmp(e,"jpg")||!strcasecmp(e,"jpeg")||!strcasecmp(e,"gif")||!strcasecmp(e,"svg")||!strcasecmp(e,"webp"));
}

static int walk_dir(const char *dirpath, List *out) {
    DIR *d = opendir(dirpath);
    if(!d) return -1;
    struct dirent *ent;
    while((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char path[4096];
        int r = snprintf(path, sizeof(path), "%s/%s", dirpath, ent->d_name);
        if (r < 0 || (size_t)r >= sizeof(path)) continue;
        struct stat st;
        if (lstat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            walk_dir(path, out);
        } else if (S_ISREG(st.st_mode)) {
            char *rp = realpath(path, NULL);
            if (rp) { list_add(out, rp); free(rp); }
            else list_add(out, path);
        }
    }
    closedir(d);
    return 0;
}

static char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0){
        fclose(f); 
        return NULL;
    }
    long L = ftell(f);
    if (L < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = malloc((size_t)L + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t r = 0;
    if (L > 0) r = fread(buf, 1, (size_t)L, f);
    buf[r] = '\0';
    if(out_len) *out_len = r;
    fclose(f);
    return buf;
}

static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static char *base64_encode(const unsigned char *in, size_t len) {
    size_t outlen = 4 * ((len + 2) / 3);
    char *out = malloc(outlen + 1);
    if (!out) return NULL;
    char *p = out;
    for(size_t i = 0; i < len; i += 3) {
        int a = in[i];
        int b = (i+1<len)? in[i+1]:0;
        int c = (i+2<len)? in[i+2]:0;
        *p++ = b64[(a>>2)&0x3F];
        *p++ = b64[((a&3)<<4)|((b>>4)&0x0F)];
        *p++ = (i+1<len)? b64[((b&0x0F)<<2)|((c>>6)&0x03)] : '=';
        *p++ = (i+2<len)? b64[c&0x3F] : '=';
    }
    *p = '\0';
    return out;
}

static char *strcasestr_safe(const char *hay, const char *needle){
    if(!hay || !needle) return NULL;
    size_t nlen = strlen(needle);
    if(nlen == 0) return (char*)hay;
    for(const char *p = hay; *p; ++p){
        if(strncasecmp(p, needle, nlen) == 0) return (char*)p;
    }
    return NULL;
}

static char *find_attr_value(const char *pos, const char *attr){
    const char *p = pos;
    while((p = strcasestr_safe(p, attr))){
        const char *eq = strchr(p, '=');
        if(!eq){ p += strlen(attr); continue; }
        const char *v = eq + 1;
        while(*v && isspace((unsigned char)*v)) v++;
        if(*v == '"' || *v == '\''){
            char quote = *v++;
            const char *end = strchr(v, quote);
            if(end){
                size_t L = end - v;
                char *res = malloc(L + 1);
                if(!res) return NULL;
                memcpy(res, v, L); res[L] = '\0';
                return res;
            }
        } else {
            const char *end = v;
            while(*end && !isspace((unsigned char)*end) && *end != '>') end++;
            size_t L = end - v;
            char *res = malloc(L + 1);
            if(!res) return NULL;
            memcpy(res, v, L); res[L] = '\0';
            return res;
        }
        p++;
    }
    return NULL;
}

static char *join_path(const char *base_file, const char *rel, const char *root){
    if(!base_file || !rel) return NULL;
    char dir[4096];
    strncpy(dir, base_file, sizeof(dir)-1);
    dir[sizeof(dir)-1] = '\0';
    char *last = strrchr(dir, '/');
    if(last) *last = '\0'; else strcpy(dir, ".");
    char tmp[8192];
    if(rel[0] == '/'){
        snprintf(tmp, sizeof(tmp), "%s%s", root, rel);
    } else {
        snprintf(tmp, sizeof(tmp), "%s/%s", dir, rel);
    }
    char *rp = realpath(tmp, NULL);
    if(rp) return rp;
    return strdup(tmp);
}

static char *replace_all(const char *s, const char *needle, const char *repl){
    if(!s || !needle || !*needle) return strdup(s ? s : "");
    size_t nlen = strlen(needle), rlen = strlen(repl);
    size_t count = 0;
    const char *p = s;
    while((p = strstr(p, needle))){ count++; p += nlen; }
    if(count == 0) return strdup(s);
    size_t newlen = strlen(s) + count * (rlen - nlen);
    char *out = malloc(newlen + 1);
    if(!out) return NULL;
    char *q = out;
    const char *cur = s;
    while((p = strstr(cur, needle))){
        size_t chunk = p - cur;
        memcpy(q, cur, chunk); q += chunk;
        memcpy(q, repl, rlen); q += rlen;
        cur = p + nlen;
    }
    strcpy(q, cur);
    return out;
}

static char *global_root = NULL;

static int path_depth_rel(const char *p){
    if(!p) return 0;
    const char *rel = p;
    if(global_root){
        size_t rl = strlen(global_root);
        if(strncmp(p, global_root, rl) == 0) rel = p + rl;
    }
    int d = 0;
    for(const char *q = rel; *q; ++q) if(*q == '/') d++;
    return d;
}

static int cmp_paths_qsort(const void *a, const void *b){
    const char *pa = *(const char**)a;
    const char *pb = *(const char**)b;
    int da = path_depth_rel(pa), db = path_depth_rel(pb);
    if(da != db) return da - db;
    return strcmp(pa, pb);
}

static int check_output(const char *root, const char *outpath, size_t expected_bytes, size_t path_count){
    struct stat st;
    if(stat(outpath, &st) != 0){
        fprintf(stderr, "check_output: stat(%s) failed: %s\n", outpath, strerror(errno));
        return 1;
    }
    size_t actual = (size_t)st.st_size;
    fprintf(stderr, "check_output: root=%s\n", root);
    fprintf(stderr, "check_output: paths=%zu, expected_bytes=%zu, actual_bytes=%zu\n",
            path_count, expected_bytes, actual);
    return 0;
}

int merge_site(const char *root_dir, const char *outpath){
    char *root = realpath(root_dir, NULL);
    if(!root){ fprintf(stderr, "realpath(%s) failed: %s\n", root_dir, strerror(errno)); return 1; }
    global_root = strdup(root);
    if(!global_root){ fprintf(stderr, "strdup failed\n"); free(root); return 1; }
    List files = {NULL,0};
    if(walk_dir(root, &files) != 0){ fprintf(stderr, "walk_dir failed\n"); free(root); free(global_root); return 1; }
    if(files.n == 0){ fprintf(stderr, "no files under %s\n", root); free(root); free(global_root); return 1; }
    qsort(files.items, files.n, sizeof(char*), cmp_paths_qsort);
    List css_list = {NULL,0}, js_list = {NULL,0}, html_list = {NULL,0}, img_list = {NULL,0};
    for(size_t i=0;i<files.n;i++){
        const char *p = files.items[i];
        const char *e = ext(p);
        if(is_css(e)) list_add(&css_list, p);
        else if(is_js(e)) list_add(&js_list, p);
        else if(is_html(e)) list_add(&html_list, p);
        else if(is_image(e)) list_add(&img_list, p);
    }
    List used_css = {NULL,0}, used_js = {NULL,0};
    for(size_t i=0;i<html_list.n;i++){
        size_t L; char *html = read_file(html_list.items[i], &L);
        if(!html) continue;
        const char *p = html;
        while((p = strcasestr_safe(p, "<link"))){
            char *rel = find_attr_value(p, "rel");
            char *href = find_attr_value(p, "href");
            if(rel && href && strcasestr_safe(rel, "stylesheet")){
                char *rp = join_path(html_list.items[i], href, root);
                if(rp){
                    for(size_t j=0;j<css_list.n;j++){
                        if(strcmp(rp, css_list.items[j])==0){
                            int found = 0;
                            for(size_t k=0;k<used_css.n;k++) if(strcmp(used_css.items[k], rp)==0){ found=1; break; }
                            if(!found) list_add(&used_css, rp);
                            break;
                        }
                    }
                    free(rp);
                }
            }
            free(rel); free(href);
            p++;
        }
        p = html;
        while((p = strcasestr_safe(p, "<script"))){
            char *src = find_attr_value(p, "src");
            if(src){
                char *rp = join_path(html_list.items[i], src, root);
                if(rp){
                    for(size_t j=0;j<js_list.n;j++){
                        if(strcmp(rp, js_list.items[j])==0){
                            int found = 0;
                            for(size_t k=0;k<used_js.n;k++) if(strcmp(used_js.items[k], rp)==0){ found=1; break; }
                            if(!found) list_add(&used_js, rp);
                            break;
                        }
                    }
                    free(rp);
                }
            }
            free(src);
            p++;
        }
        free(html);
    }
    FILE *out = fopen(outpath, "w");
    if(!out){ fprintf(stderr, "fopen(%s): %s\n", outpath, strerror(errno)); goto cleanup; }
    size_t bytes_written = 0;
    const char *head1 = "<!doctype html><html><head><meta charset=\"utf-8\">";
    fwrite(head1,1,strlen(head1),out); bytes_written += strlen(head1);
    const char *style_open = "<style>";
    fwrite(style_open,1,strlen(style_open),out); bytes_written += strlen(style_open);
    for(size_t i=0;i<used_css.n;i++){
        size_t L; char *s = read_file(used_css.items[i], &L);
        if(s){ fwrite(s,1,L,out); bytes_written += L; free(s); }
    }
    const char *style_close = "</style>";
    fwrite(style_close,1,strlen(style_close),out); bytes_written += strlen(style_close);
    const char *script_open = "<script>";
    fwrite(script_open,1,strlen(script_open),out); bytes_written += strlen(script_open);
    for(size_t i=0;i<used_js.n;i++){
        size_t L; char *s = read_file(used_js.items[i], &L);
        if(s){ fwrite(s,1,L,out); bytes_written += L; free(s); }
    }
    const char *script_close = "</script>";
    fwrite(script_close,1,strlen(script_close),out); bytes_written += strlen(script_close);
    const char *head_body = "</head><body>";
    fwrite(head_body,1,strlen(head_body),out); bytes_written += strlen(head_body);
    for(size_t i=0;i<html_list.n;i++){
        size_t L; char *html = read_file(html_list.items[i], &L);
        if(!html) continue;
        char *out_html = strdup(html);
        if(!out_html){ free(html); continue; }
        char *scan = out_html;
        while((scan = strcasestr_safe(scan, "src="))){
            char *val = find_attr_value(scan, "src");
            if(!val){ scan += 4; continue; }
            char *rp = join_path(html_list.items[i], val, root);
            if(rp){
                const char *e = ext(rp);
                if(is_image(e)){
                    size_t bl; unsigned char *bin = (unsigned char*) read_file(rp, &bl);
                    if(bin){
                        char *b64 = base64_encode(bin, bl);
                        if(b64){
                            const char *mime = "application/octet-stream";
                            if(!strcasecmp(e,"png")) mime = "image/png";
                            else if(!strcasecmp(e,"jpg")||!strcasecmp(e,"jpeg")) mime = "image/jpeg";
                            else if(!strcasecmp(e,"gif")) mime = "image/gif";
                            else if(!strcasecmp(e,"svg")) mime = "image/svg+xml";
                            else if(!strcasecmp(e,"webp")) mime = "image/webp";
                            size_t need = strlen("data:") + strlen(mime) + strlen(";base64,") + strlen(b64) + 1;
                            char *full = malloc(need);
                            if(full){
                                snprintf(full, need, "data:%s;base64,%s", mime, b64);
                                char *new_html = replace_all(out_html, val, full);
                                if(new_html){
                                    free(out_html);
                                    out_html = new_html;
                                    scan = out_html;
                                }
                                free(full);
                            }
                        }
                        free(b64);
                        free(bin);
                    }
                }
                free(rp);
            }
            free(val);
            scan += 4;
        }
        fwrite(out_html,1,strlen(out_html),out);
        bytes_written += strlen(out_html);
        free(out_html);
        free(html);
    }
    const char *end = "</body></html>";
    fwrite(end,1,strlen(end),out); bytes_written += strlen(end);
    fclose(out);
    check_output(root, outpath, bytes_written, files.n);
cleanup:
    list_free(&files);
    list_free(&css_list); list_free(&js_list); list_free(&html_list); list_free(&img_list);
    list_free(&used_css); list_free(&used_js);
    free(root); free(global_root);
    return 0;
}

int main(int argc, char **argv){
    if(argc < 3){
        goto label_message;
    }
    return merge_site(argv[1], argv[2]);
    label_message:
    #define INFO_MSG "\n" \
    "select a dir that contains a index.html file as root" "\n" \
    "frontend files that a linked there will be put in merged index" "\n" \
    "Usage: %s <startdir> <output.html>" "\n" \
    "7a1b58a6dad9615d26682bf6a11f6fb390e80c13ab95aa571c33dec95a3447d9 on currency_game" "\n"
    printf(INFO_MSG, argv[0]);
    #undef INFO_MSG
    return 0;
}
