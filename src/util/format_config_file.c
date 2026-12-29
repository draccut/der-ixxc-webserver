#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_LINES   2048
#define MAX_LINE    1024
#define MAX_COLS    8
#define MAX_ENTRIES 256

void trim(char *s) {
    char *p = s;
    while (isspace(*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t l = strlen(s);
    while (l > 0 && isspace(s[l-1])) s[--l] = 0;
}

/*
 * calculate col size
 * nr of spaces
 */
void calc_col_widths(char arr[MAX_ENTRIES][MAX_COLS][MAX_LINE], int rows, int cols, int *widths) {
    for (int c = 0; c < cols; ++c) {
        widths[c] = 0;
    }
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            if ((int)strlen(arr[r][c]) > widths[c]) {
                widths[c] = strlen(arr[r][c]);
            }
        }
    }
}

void print_padded_entry(FILE *out, char entry[MAX_COLS][MAX_LINE], int cols, int *widths, int indent) {
    for (int i = 0; i < indent; ++i) {
        fputc(' ', out);
    }
    for (int c = 0; c < cols; ++c) {
        fprintf(out, "%-*s", widths[c], entry[c]);
        if (c < cols-1) {
            fprintf(out, ", ");
        }
    }
    fprintf(out, ",\n");
}

void process_config(FILE *in, FILE *out) {
    char line[MAX_LINE];
    int indent = 0, in_table = 0, table_rows = 0, table_cols = 0;
    char table_type[32];
    char table_entries[MAX_ENTRIES][MAX_COLS][MAX_LINE];
    int col_widths[MAX_COLS];
    while (fgets(line, sizeof(line), in)) {
        char original[MAX_LINE];
        strcpy(original, line);
        line[strcspn(line, "\r\n")] = 0;
        char work[MAX_LINE];
        strcpy(work, line);
        trim(work);
        if (strstr(work, "[") && (strstr(work, "file_list") || strstr(work, "dir_list") || strstr(work, "proxy_list"))) {
            in_table = 1;
            table_rows = 0;
            sscanf(work, "%31s", table_type);
            for (int j = 0; j < indent; ++j) fputc(' ', out);
            fprintf(out, "%s [\n", table_type);
            indent += 4;
            continue;
        }
        if (in_table && strstr(work, "]")) {
            calc_col_widths(table_entries, table_rows, table_cols, col_widths);
            for (int r = 0; r < table_rows; ++r) {
                print_padded_entry(out, table_entries[r], table_cols, col_widths, indent);
            }
            indent -= 4;
            for (int j = 0; j < indent; ++j) fputc(' ', out);
            fprintf(out, "]\n");
            in_table = 0;
            continue;
        }
        if (in_table) {
            char *tok;
            int c = 0;
            char temp[MAX_LINE];
            strcpy(temp, work);
            tok = strtok(temp, ",");
            while (tok && c<MAX_COLS) {
                strncpy(table_entries[table_rows][c], tok, MAX_LINE-1);
                trim(table_entries[table_rows][c]);
                ++c;
                tok = strtok(NULL, ",");
            }
            table_cols = c;
            table_rows++;
            continue;
        }
        if (strchr(work, '{')) {
            for (int j = 0; j < indent; ++j) {
                fputc(' ', out);
            }
            fprintf(out, "%s\n", work);
            indent += 4;
            continue;
        }
        if (strchr(work, '}')) {
            indent -= 4;
            for (int j = 0; j < indent; ++j) {
                fputc(' ', out);
            }
            fprintf(out, "%s\n", work);
            continue;
        }
        if (strlen(work)) {
            for (int j = 0; j < indent; ++j) {
                fputc(' ', out);
            }
            fprintf(out, "%s\n", work);
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("Usage: %s <input.conf> <output.conf>\n", argv[0]);
        return 1;
    }
    char *input_path = argv[1];
    char *output_path = argv[2];
    size_t tmpnam_len = strlen(output_path) + 10;
    char *tmp_path = malloc(tmpnam_len);
    if (!tmp_path) {
        perror("malloc");
        return 1;
    }
    snprintf(tmp_path, tmpnam_len, "%s.tmp", output_path);
    FILE *in = fopen(input_path, "r");
    if (!in) {
        perror("input conf lesen");
        free(tmp_path);
        return 1;
    }
    FILE *out = fopen(tmp_path, "w");
    if (!out) {
        perror("tmp schreiben");
        fclose(in);
        free(tmp_path);
        return 1;
    }
    process_config(in, out);
    fclose(in);
    fclose(out);
    remove(output_path);
    if (rename(tmp_path, output_path) != 0) {
        perror("rename tmp -> output");
        free(tmp_path);
        return 1;
    }
    free(tmp_path);
    return 0;
}
