#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <assert.h>
#include <unistd.h>   /* for mkstemp / close if needed */

/*
 * X-Macro table: only URL and display name.
 * Expand this table with different definitions of X.
 */
#define NAV_LINK_TABLE \
X("https://ixxc.de/docker",           "Docker") \
X("https://ixxc.de/howto",            "Setup Docker") \
X("https://ixxc.de/compile",          "Howto compile") \
X("https://ixxc.de/games",            "Games") \
X("https://ixxc.de/sha256sum",        "sha256 online") \
X("https://ixxc.de/impressum.html",   "Impressum") \
X("https://ixxc.de/datenschutz.html", "Datenschutz") \
X("https://ixxc.de/gitea/explore/repos", "Git") \
X("https://ixxc.de/login",            "Login")

/*
 * Placeholder that will be replaced inside the HTML files.
 */
static const char *PLACEHOLDER = "{{NAV_LINK_LIST_HTML}}";

/*
 * List of files that will be processed.
 */
static const char *target_files[] = {
    "/dat/src/page/index.html",
    "/dat/src/red_docker/index.html"
};
static const size_t target_files_count = sizeof(target_files) / sizeof(target_files[0]);

/*
 * Temporary backup paths (filled by tmp_fileman).
 * These hold the original content before any replacement.
 */
static char *tmp_files[2] = { NULL, NULL };

/*
 * Counts how many entries the X-Macro table contains.
 */
static size_t count_nav_links(void)
{
    size_t count = 0;
    #define X(url, name) count++;
    NAV_LINK_TABLE
    #undef X
    return count;
}

/*
 * Builds one single <li><a href="...">...</a></li>\n string for a given
 * URL and name. The returned buffer must be freed by the caller.
 * Returns NULL on allocation failure.
 */
static char *build_single_link(const char *url, const char *name)
{
    size_t needed;
    char *buf;
    int written;
    needed = 64 + strlen(url) + strlen(name);
    buf = (char *)malloc(needed);
    if (buf == NULL) {
        return NULL;
    }
    written = snprintf(buf, needed, "                <li><a href=\"%s\">%s</a></li>\n", url, name);
    if (written < 0 || (size_t)written >= needed) {
        free(buf);
        return NULL;
    }
    return buf;
}

/*
 * Generates the complete navigation list by expanding the X-Macro.
 * First every single link is materialised into its own heap buffer,
 * then the required total size is calculated, one large buffer is
 * allocated and all individual links are concatenated into it.
 * The caller must free the returned pointer.
 * Returns NULL on any allocation error.
 */
static char *build_nav_list_html(void)
{
    size_t link_count = count_nav_links();
    char **link_buffers = NULL;
    size_t *link_lengths = NULL;
    size_t total_size = 0;
    size_t i = 0;
    size_t offset = 0;
    char *result = NULL;
    int failed = 0;
    if (link_count == 0) {
        return NULL;
    }
    link_buffers = (char **)calloc(link_count, sizeof(char *));
    link_lengths = (size_t *)calloc(link_count, sizeof(size_t));
    if (link_buffers == NULL || link_lengths == NULL) {
        free(link_buffers);
        free(link_lengths);
        return NULL;
    }
    #define X(url, name) \
    do { \
        if (failed == 0) { \
            link_buffers[i] = build_single_link(url, name); \
            if (link_buffers[i] == NULL) { \
                failed = 1; \
            } else { \
                link_lengths[i] = strlen(link_buffers[i]); \
                total_size += link_lengths[i]; \
            } \
            i++; \
        } \
    } while (0);
    NAV_LINK_TABLE
    #undef X
    if (failed != 0) {
        for (i = 0; i < link_count; i++) {
            free(link_buffers[i]);
        }
        free(link_buffers);
        free(link_lengths);
        return NULL;
    }
    result = (char *)malloc(total_size + 1);
    if (result == NULL) {
        for (i = 0; i < link_count; i++) {
            free(link_buffers[i]);
        }
        free(link_buffers);
        free(link_lengths);
        return NULL;
    }
    offset = 0;
    for (i = 0; i < link_count; i++) {
        memcpy(result + offset, link_buffers[i], link_lengths[i]);
        offset += link_lengths[i];
        free(link_buffers[i]);
    }
    result[offset] = '\0';
    free(link_buffers);
    free(link_lengths);
    return result;
}

/*
 * Builds a Gitea-compatible version of the same links
 * (simple <a class="item" href="...">Name</a>).
 * Uses the identical X-Macro table.
 * Caller must free the returned buffer.
 */
static char *build_gitea_tabs_html(void)
{
    size_t total_size = 0;
    size_t offset = 0;
    char *result = NULL;
    #define X(url, name) total_size += 40 + strlen(url) + strlen(name);
    NAV_LINK_TABLE
    #undef X
    result = (char *)malloc(total_size + 1);
    if (result == NULL) {
        return NULL;
    }
    result[0] = '\0';
    offset = 0;
    #define X(url, name) \
    do { \
        int written = snprintf(result + offset, total_size - offset + 1, \
        "<a class=\"item\" href=\"%s\">%s</a>\n", \
        url, name); \
        if (written > 0) { \
            offset += (size_t)written; \
        } \
    } while (0);
    NAV_LINK_TABLE
    #undef X
    return result;
}

/*
 * Reads an entire file into a newly allocated heap buffer.
 * On success *out_size receives the byte count (without the terminating NUL).
 * Returns the buffer or NULL on error.
 */
static char *read_file_to_heap(const char *path, size_t *out_size)
{
    FILE *fp;
    long file_size;
    char *buffer;
    size_t read_bytes;
    fp = fopen(path, "rb");
    if (fp == NULL) {
        fprintf(stderr, "Cannot open '%s': %s\n", path, strerror(errno));
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fprintf(stderr, "fseek failed on '%s'\n", path);
        fclose(fp);
        return NULL;
    }
    file_size = ftell(fp);
    if (file_size < 0) {
        fprintf(stderr, "ftell failed on '%s'\n", path);
        fclose(fp);
        return NULL;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fprintf(stderr, "fseek failed on '%s'\n", path);
        fclose(fp);
        return NULL;
    }
    buffer = (char *)malloc((size_t)file_size + 1);
    if (buffer == NULL) {
        fprintf(stderr, "Out of memory while reading '%s'\n", path);
        fclose(fp);
        return NULL;
    }
    read_bytes = fread(buffer, 1, (size_t)file_size, fp);
    fclose(fp);
    if (read_bytes != (size_t)file_size) {
        fprintf(stderr, "Incomplete read of '%s'\n", path);
        free(buffer);
        return NULL;
    }
    buffer[file_size] = '\0';
    if (out_size != NULL) {
        *out_size = (size_t)file_size;
    }
    return buffer;
}

/*
 * Writes a complete buffer to a file (overwrite).
 * Returns 0 on success, -1 on error.
 */
static int write_file_from_heap(const char *path, const char *data, size_t len)
{
    FILE *fp;
    size_t written;
    fp = fopen(path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "Cannot write '%s': %s\n", path, strerror(errno));
        return -1;
    }
    written = fwrite(data, 1, len, fp);
    fclose(fp);
    if (written != len) {
        fprintf(stderr, "Incomplete write to '%s'\n", path);
        return -1;
    }
    return 0;
}

/*
 * Creates temporary backup copies of all target files.
 * The temporary paths are stored in the global tmp_files[] array.
 * Returns 0 on success, -1 on any error.
 */
static int tmp_fileman_create_backups(void)
{
    size_t i;
    char template[] = "/tmp/nav_backup_XXXXXX";
    int fd;
    char *content;
    size_t content_len;
    for (i = 0; i < target_files_count; i++) {
        memcpy(template, "/tmp/nav_backup_XXXXXX", sizeof(template));
        fd = mkstemp(template);
        if (fd < 0) {
            fprintf(stderr, "mkstemp failed: %s\n", strerror(errno));
            return -1;
        }
        close(fd);
        content = read_file_to_heap(target_files[i], &content_len);
        if (content == NULL) {
            return -1;
        }
        if (write_file_from_heap(template, content, content_len) != 0) {
            free(content);
            return -1;
        }
        free(content);
        tmp_files[i] = strdup(template);
        if (tmp_files[i] == NULL) {
            fprintf(stderr, "strdup failed for temporary path\n");
            return -1;
        }
        printf("Backup created: %s   ->   %s\n", target_files[i], tmp_files[i]);
    }
    return 0;
}

/*
 * Frees all temporary backup paths stored by tmp_fileman.
 */
static void tmp_fileman_cleanup(void)
{
    size_t i;
    for (i = 0; i < target_files_count; i++) {
        if (tmp_files[i] != NULL) {
            free(tmp_files[i]);
            tmp_files[i] = NULL;
        }
    }
}

/*
 * Locates the placeholder, splits the file into "before" and "after"
 * heap buffers, concatenates before + generated links + after and
 * overwrites the original file.
 * Returns 0 on success, -1 on any error.
 */
static int process_html_file(const char *path, const char *nav_html)
{
    char *content = NULL;
    size_t content_len = 0;
    char *placeholder_pos;
    size_t before_len;
    size_t after_len;
    char *before = NULL;
    char *after = NULL;
    char *result = NULL;
    size_t nav_len;
    size_t result_len;
    int rc = -1;
    content = read_file_to_heap(path, &content_len);
    if (content == NULL) {
        return -1;
    }
    placeholder_pos = strstr(content, PLACEHOLDER);
    if (placeholder_pos == NULL) {
        fprintf(stderr, "Placeholder '%s' not found in '%s'\n", PLACEHOLDER, path);
        free(content);
        return -1;
    }
    before_len = (size_t)(placeholder_pos - content);
    after_len  = content_len - before_len - strlen(PLACEHOLDER);
    before = (char *)malloc(before_len + 1);
    after  = (char *)malloc(after_len + 1);
    if (before == NULL || after == NULL) {
        fprintf(stderr, "Out of memory while splitting '%s'\n", path);
        goto cleanup;
    }
    memcpy(before, content, before_len);
    before[before_len] = '\0';
    memcpy(after, placeholder_pos + strlen(PLACEHOLDER), after_len);
    after[after_len] = '\0';
    nav_len = strlen(nav_html);
    result_len = before_len + nav_len + after_len;
    result = (char *)malloc(result_len + 1);
    if (result == NULL) {
        fprintf(stderr, "Out of memory while building result for '%s'\n", path);
        goto cleanup;
    }
    memcpy(result, before, before_len);
    memcpy(result + before_len, nav_html, nav_len);
    memcpy(result + before_len + nav_len, after, after_len);
    result[result_len] = '\0';
    if (write_file_from_heap(path, result, result_len) != 0) {
        goto cleanup;
    }
    printf("Successfully updated: %s\n", path);
    rc = 0;
    cleanup:
    free(content);
    free(before);
    free(after);
    free(result);
    return rc;
}

/*
 * Writes the Gitea version into a temporary file and prints
 * the exact installation path the administrator must use.
 */
static int write_gitea_temp_and_instructions(const char *gitea_html)
{
    const char *tmp_path = "/tmp/gitea_extra_tabs.tmpl";
    FILE *fp;
    fp = fopen(tmp_path, "w");
    if (fp == NULL) {
        fprintf(stderr, "Cannot create temporary Gitea file: %s\n", strerror(errno));
        return -1;
    }
    fputs(gitea_html, fp);
    fclose(fp);
    printf("\n");
    printf("=== Gitea temporary file written ===\n");
    printf("File created at: %s\n", tmp_path);
    printf("\n");
    printf("After the HTML files have been overwritten, copy this file to:\n");
    printf("\n");
    printf("  $GITEA_CUSTOM/templates/custom/extra_tabs.tmpl\n");
    printf("\n");
    printf("Typical concrete paths:\n");
    printf("  /var/lib/gitea/custom/templates/custom/extra_tabs.tmpl\n");
    printf("  or the path reported by:  gitea help | grep -i custom\n");
    printf("\n");
    printf("Then restart the Gitea service.\n");
    printf("====================================\n");
    return 0;
}


#ifdef _TEST
int main(void)
{
    char *nav_html = NULL;
    nav_html = build_nav_list_html();
    if (nav_html == NULL) {
        fprintf(stderr, "TEST FAILED: could not build navigation HTML list\n");
        return 1;
    }

    {
        /* Expected HTML fragment used for assertion under -D_TEST */
        static const char *expected =
        "                <li><a href=\"https://ixxc.de/docker\">Docker</a></li>\n"
        "                <li><a href=\"https://ixxc.de/howto\">Setup Docker</a></li>\n"
        "                <li><a href=\"https://ixxc.de/compile\">Howto compile</a></li>\n"
        "                <li><a href=\"https://ixxc.de/games\">Games</a></li>\n"
        "                <li><a href=\"https://ixxc.de/sha256sum\">sha256 online</a></li>\n"
        "                <li><a href=\"https://ixxc.de/impressum.html\">Impressum</a></li>\n"
        "                <li><a href=\"https://ixxc.de/datenschutz.html\">Datenschutz</a></li>\n"
        "                <li><a href=\"https://ixxc.de/gitea/explore/repos\">Git</a></li>\n"
        "                <li><a href=\"https://ixxc.de/login\">Login</a></li>\n";

        assert(strcmp(nav_html, expected) == 0);
        printf("_TEST: assertion of generated HTML list passed.\n");
    }

    free(nav_html);
    return 0;
}
#else
/*
 * Normal production entry point.
 * Creates backups first, then performs the replacements.
 */
int main(void)
{
    char *nav_html = NULL;
    char *gitea_html = NULL;
    size_t i;
    int overall_rc = 0;
    if (tmp_fileman_create_backups() != 0) {
        fprintf(stderr, "Failed to create temporary backups\n");
        tmp_fileman_cleanup();
        return 1;
    }
    nav_html = build_nav_list_html();
    if (nav_html == NULL) {
        fprintf(stderr, "Failed to build navigation HTML list\n");
        tmp_fileman_cleanup();
        return 1;
    }
    for (i = 0; i < target_files_count; i++) {
        if (process_html_file(target_files[i], nav_html) != 0) {
            overall_rc = 1;
        }
    }
    gitea_html = build_gitea_tabs_html();
    if (gitea_html == NULL) {
        fprintf(stderr, "Failed to build Gitea tabs HTML\n");
        overall_rc = 1;
    } else {
        if (write_gitea_temp_and_instructions(gitea_html) != 0) {
            overall_rc = 1;
        }
    }
    free(nav_html);
    free(gitea_html);
    tmp_fileman_cleanup();
    return overall_rc;
}
#endif
