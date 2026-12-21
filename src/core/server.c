#include "../../header/prod/common.h"
#include "../../header/prod/log.h"
#include "../../header/prod/process.h"
#include "../../header/prod/socket.h"
#include "../../header/prod/connection.h"
#include "../../header/prod/meme_types_handler.h"
#include "../../header/prod/pidfile.h"

const char LOG_FILE[] = GC_PATH_LOG_FILE;

static int open_log_fd(const char *path)
{
    int fd = open(path, O_CREAT | O_APPEND | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0640);
    if (fd < 0) {
        perror("open log");
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    return fd;
}

int main(void)
{
    if (pidfile_create() == -1) {
        perror("pidfile_create");
        return EXIT_FAILURE;
    }
    ixxc_init_endpoints();
    if (NR_OF_ENDPOINTS != IXXC_ENDPOINTS_COUNT) {
        fprintf(stderr, "NR_OF_ENDPOINTS != IXXC_ENDPOINTS_COUNT\n");
        return 1;
    }
    int log_fd = open_log_fd(LOG_FILE);
    if (log_fd < 0) {
        fprintf(stderr, "[ixxc_logger] open_log_fd failed\n");
        return 1;
    }
    set_logging_file_desc(log_fd);
    if (init_html_attr() != 0) {
        fprintf(stderr, "init_html_attr failed\n");
        return 1;
    }
    #if USE_SSL
    SSL_CTX *ctx = create_ssl_ctx_ixxc();
    if (!ctx) {
        return 1;
    }
    #endif
    int sfd = create_listening_socket_ixxc();
    if (sfd < 0) {
        #if USE_SSL
        SSL_CTX_free(ctx);
        #endif
        return 1;
    }
    printf("Server gestartet %s:%d (%s)\n",
           USE_SSL ? "https://" DOMAIN_WEBPAGE : "http://127.0.0.1",
           PORT,
           USE_SSL ? "HTTPS" : "HTTP");
    if (prepare_logging_subsystem_ixxc() != 0) {
        fprintf(stderr, "logging subsystem init failed\n");
        close(sfd);
        #if USE_SSL
        SSL_CTX_free(ctx);
        #endif
        return 1;
    }
    pid_t logger_pid = bootstrap_children_ixxc(sfd
    #if USE_SSL
    , ctx
    #endif
    );
    int rc = parent_supervise_and_wait_ixxc(sfd, logger_pid
    #if USE_SSL
    , ctx
    #endif
    );
    #if USE_SSL
    SSL_CTX_free(ctx);
    #endif
    if (pidfile_remove() == -1) {
        perror("pidfile_remove");
        return EXIT_FAILURE;
    }
    return rc;
}
