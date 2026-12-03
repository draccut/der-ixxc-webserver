#include "../../header/prod/meme_types_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

size_t *IXXC_Archieved_File_Sizes = NULL;

#define IXXC_SERVER_HEADER \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: text/html; charset=utf-8\r\n" \
"Content-Length: %zu\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"X-Frame-Options: DENY\r\n" \
"Referrer-Policy: no-referrer\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_SERVER_HEADER_DOWNLOAD \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: application/octet-stream\r\n" \
"Content-Disposition: attachment\r\n" \
"Content-Length: %zu\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_SERVER_HEADER_WEBP \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: image/webp\r\n" \
"Content-Length: %zu\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"X-Frame-Options: DENY\r\n" \
"Referrer-Policy: no-referrer\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_SERVER_HEADER_JS \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: application/javascript; charset=utf-8\r\n" \
"Content-Length: %zu\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"X-Frame-Options: DENY\r\n" \
"Referrer-Policy: no-referrer\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_SERVER_HEADER_CSS \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: text/css; charset=utf-8\r\n" \
"Content-Length: %zu\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"X-Frame-Options: DENY\r\n" \
"Referrer-Policy: no-referrer\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_SERVER_HEADER_AUDIO \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: audio/mpeg\r\n" \
"Content-Length: %zu\r\n" \
"Accept-Ranges: bytes\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"Cache-Control: public, max-age=86400\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_SERVER_HEADER_VIDEO \
"HTTP/1.1 200 OK\r\n" \
"Content-Type: video/mp4\r\n" \
"Content-Length: %zu\r\n" \
"Accept-Ranges: bytes\r\n" \
"Connection: close\r\n" \
"X-Content-Type-Options: nosniff\r\n" \
"Cache-Control: public, max-age=86400\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n"

#define IXXC_FORBIDDEN \
"HTTP/1.1 403 Forbidden\r\n" \
"Content-Type: text/html; charset=utf-8\r\n" \
"Content-Length: 68\r\n" \
"Connection: close\r\n" \
"Server: ixxc/1.2\r\n" \
"\r\n" \
"<h1>ERROR: 403</h1>" \
"<h1>Forbidden</h1>"

/*
 * The header macros contain "%zu" as a placeholder for Content-Length.
 * sizeof( . . . ) counts the 3 characters of "%zu" as well.
 * These are replaced by the actual number and
 * do not appear in the final output.
 * Therefore: sizeof(format string) - 3 + maximum digit length of a uint64_t.
 * len("18446744073709551615") = 20 --> 20UL have type size_t
 */
#define MAX_UINT64_STR_LEN 20UL
#define IXXC_SERVER_HEADER_LEN            (sizeof(IXXC_SERVER_HEADER)           + MAX_UINT64_STR_LEN)
#define IXXC_SERVER_HEADER_DOWNLOAD_LEN   (sizeof(IXXC_SERVER_HEADER_DOWNLOAD)  + MAX_UINT64_STR_LEN)
#define IXXC_SERVER_HEADER_WEBP_LEN       (sizeof(IXXC_SERVER_HEADER_WEBP)      + MAX_UINT64_STR_LEN)
#define IXXC_SERVER_HEADER_JS_LEN         (sizeof(IXXC_SERVER_HEADER_JS)        + MAX_UINT64_STR_LEN)
#define IXXC_SERVER_HEADER_CSS_LEN        (sizeof(IXXC_SERVER_HEADER_CSS)       + MAX_UINT64_STR_LEN)
#define IXXC_SERVER_HEADER_AUDIO_LEN      (sizeof(IXXC_SERVER_HEADER_AUDIO)     + MAX_UINT64_STR_LEN)
#define IXXC_SERVER_HEADER_VIDEO_LEN      (sizeof(IXXC_SERVER_HEADER_VIDEO)     + MAX_UINT64_STR_LEN)
#define IXXC_FORBIDDEN_LEN                (sizeof(IXXC_FORBIDDEN))

typedef enum {
    MEME_TYPE_DOWNLOAD,
    MEME_TYPE_TEXT,
    MEME_TYPE_FORBIDDEN,
    MEME_TYPE_WEBP,
    MEME_TYPE_JS,
    MEME_TYPE_CSS,
    MEME_TYPE_AUDIO,
    MEME_TYPE_VIDEO,
} Meme_type_enum_e;

static int is_audio_ext(const char *ext) {
    return !strcmp(ext, "mp3") || !strcmp(ext, "wav") ||
    !strcmp(ext, "ogg") || !strcmp(ext, "m4a") ||
    !strcmp(ext, "flac");
}

static int is_video_ext(const char *ext) {
    return !strcmp(ext, "mp4") || !strcmp(ext, "webm") ||
    !strcmp(ext, "mkv") || !strcmp(ext, "mov") ||
    !strcmp(ext, "avi");
}

/*
 * Checks if a file extension should be delivered as a download
 */
static int is_download_meme_type(const char *dot)
{
    static const char *const file_extensions[] = {
        ".png", ".pdf", ".odt", ".odg", ".docx"
    };
    const size_t n = sizeof(file_extensions) / sizeof(file_extensions[0]);
    size_t i;
    if (!dot) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        if (strcmp(dot, file_extensions[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/*
 * Determines the content/response type of an endpoint based on the file extension.
 */
static Meme_type_enum_e detect_meme_type(size_t index_endpoint)
{
    const char *filename;
    const char *dot;
    if (index_endpoint == IXXC_ENDPOINTS_COUNT) {
        return MEME_TYPE_FORBIDDEN;
    }
    filename = IXXC_ENDPOINTS[index_endpoint].source_file_path;
    if (!filename) {
        return MEME_TYPE_FORBIDDEN;
    }
    dot = strrchr(filename, '.');
    if (dot) {
        if (strcmp(dot, ".webp") == 0) {
            return MEME_TYPE_WEBP;
        }
        if (strcmp(dot, ".js") == 0) {
            return MEME_TYPE_JS;
        }
        if (strcmp(dot, ".css") == 0) {
            return MEME_TYPE_CSS;
        }
        if (is_download_meme_type(dot)) {
            return MEME_TYPE_DOWNLOAD;
        }
        if (is_audio_ext(dot)) {
            return MEME_TYPE_AUDIO;
        }
        if (is_video_ext(dot)) {
            return MEME_TYPE_VIDEO;
        }
    }
    return MEME_TYPE_TEXT;
}

/*
 * Generates the appropriate HTTP header and, if applicable, the 403 body for the given endpoint.
 *
 * Allocates *header on the heap. Caller must free *header with free().
 *
 * @param[out] header  Target pointer for the allocated header string
 * @param[out] phlen   Length of the written header string (without '\0')
 * @param[in]  idx     Endpoint index (or IXXC_ENDPOINTS_COUNT for 403)
 * @param[in]  len     Content-Length for real endpoints
 * @return             0 on success, -1 on error
 */
static int get_header_and_meme(char **header, size_t *phlen, size_t idx, size_t len)
{
    size_t alloc = 0;
    int written = -1;
    if (!header || !phlen) {
        return -1;
    }
    *header = NULL;
    *phlen = 0;
    switch (detect_meme_type(idx)) {
        case MEME_TYPE_DOWNLOAD:
            alloc = IXXC_SERVER_HEADER_DOWNLOAD_LEN + 1;
            *header = malloc(alloc);
            if (!*header) {
                goto error;
            }
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER_DOWNLOAD, len);
            break;
        case MEME_TYPE_TEXT:
            alloc = IXXC_SERVER_HEADER_LEN + 1;
            *header = malloc(alloc);
            if (!*header) {
                goto error;
            }
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER, len);
            break;
        case MEME_TYPE_FORBIDDEN:
            alloc = IXXC_FORBIDDEN_LEN + 1;
            *header = malloc(alloc);
            if (!*header) {
                goto error;
            }
            written = snprintf(*header, alloc, "%s", IXXC_FORBIDDEN);
            break;
        case MEME_TYPE_WEBP:
            alloc = IXXC_SERVER_HEADER_WEBP_LEN + 1;
            *header = malloc(alloc);
            if (!*header) {
                goto error;
            }
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER_WEBP, len);
            break;
        case MEME_TYPE_JS:
            alloc = IXXC_SERVER_HEADER_JS_LEN + 1;
            *header = malloc(alloc);
            if (!*header) {
                goto error;
            }
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER_JS, len);
            break;
        case MEME_TYPE_CSS:
            alloc = IXXC_SERVER_HEADER_CSS_LEN + 1;
            *header = malloc(alloc);
            if (!*header) {
                goto error;
            }
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER_CSS, len);
            break;
        case MEME_TYPE_AUDIO:
            alloc = IXXC_SERVER_HEADER_AUDIO_LEN + 1;
            *header = malloc(alloc);
            if (!*header) goto error;
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER_AUDIO, len);
            break;
        case MEME_TYPE_VIDEO:
            alloc = IXXC_SERVER_HEADER_VIDEO_LEN + 1;
            *header = malloc(alloc);
            if (!*header) goto error;
            written = snprintf(*header, alloc, IXXC_SERVER_HEADER_VIDEO, len);
            break;
        default:
            goto error;
    }
    if (written < 0 || (size_t)written >= alloc) {
        free(*header);
        *header = NULL;
        goto error;
    }
    *phlen = (size_t)written;
    return 0;
    error:
    return -1;
}

void pub_detect_meme_type(char **http_header, size_t *http_header_lengths, const size_t *file_sizes)
{
    size_t index_endpoint;
    if (!http_header || !http_header_lengths || !file_sizes) {
        return;
    }
    for (index_endpoint = 0; index_endpoint < (size_t)IXXC_ENDPOINTS_COUNT; ++index_endpoint) {
        if (get_header_and_meme(&http_header[index_endpoint], &http_header_lengths[index_endpoint], index_endpoint, file_sizes[index_endpoint]) != 0) {
            fprintf(stderr, "Header-Generierung fehlgeschlagen für %zu\n", index_endpoint);
        }
    }
}
