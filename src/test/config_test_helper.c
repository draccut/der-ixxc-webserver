#include "../../header/prod/config_parser.h"

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    server_meta_config_t meta;
    file_entry_t files[MAX_ENTRIES];
    dir_entry_t dirs[MAX_ENTRIES];
    proxy_entry_t proxies[MAX_ENTRIES];
    size_t fc=0, dc=0, pc=0;
    return parse_server_config(argv[1], &meta, files, &fc, dirs, &dc, proxies, &pc);
}

