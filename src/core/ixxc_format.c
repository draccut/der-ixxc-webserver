#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_LINES   2048
#define MAX_LINE    1024
#define MAX_COLS    8
#define MAX_ENTRIES 256

// Trimmt führende und nachfolgende Leerzeichen
void trim(char *s) {
    char *p = s;
    while (isspace(*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t l = strlen(s);
    while (l > 0 && isspace(s[l-1])) s[--l] = 0;
}

// Berechnet Spaltenbreiten
void calc_col_widths(char arr[MAX_ENTRIES][MAX_COLS][MAX_LINE], int rows, int cols, int *widths) {
    for (int c = 0; c < cols; ++c) widths[c] = 0;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            if ((int)strlen(arr[r][c]) > widths[c]) widths[c] = strlen(arr[r][c]);
}

// Gibt einen gepaddeten Eintrag aus (mit Einrückung)
void print_padded_entry(FILE *out, char entry[MAX_COLS][MAX_LINE], int cols, int *widths, int indent) {
    for (int i = 0; i < indent; ++i) fputc(' ', out);
    for (int c = 0; c < cols; ++c) {
        fprintf(out, "%-*s", widths[c], entry[c]);
        if (c < cols-1) fprintf(out, ", ");
    }
    fprintf(out, ",\n");
}

// Fügt ggf. "GET" als zweites Element ein
void ensure_get(char entry[MAX_COLS][MAX_LINE], int *cols) {
    if (*cols > 1 && strcmp(entry[1], "GET") != 0) {
        for (int c = *cols; c > 1; --c)
            strcpy(entry[c], entry[c-1]);
        strcpy(entry[1], "GET");
        (*cols)++;
    }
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
            for (int r = 0; r < table_rows; ++r)
                print_padded_entry(out, table_entries[r], table_cols, col_widths, indent);
            indent -= 4;
            for (int j = 0; j < indent; ++j) fputc(' ', out);
            fprintf(out, "]\n");
            in_table = 0;
            continue;
        }
        if (in_table) {
            // Splitte Zeile in Spalten, trimme, GET einfügen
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
            ensure_get(table_entries[table_rows], &table_cols);
            table_rows++;
            continue;
        }

        // Blöcke mit Klammern
        if (strchr(work, '{')) {
            for (int j = 0; j < indent; ++j) fputc(' ', out);
            fprintf(out, "%s\n", work);
            indent += 4;
            continue;
        }
        if (strchr(work, '}')) {
            indent -= 4;
            for (int j = 0; j < indent; ++j) fputc(' ', out);
            fprintf(out, "%s\n", work);
            continue;
        }
        // Normale Zeile
        if (strlen(work)) {
            for (int j = 0; j < indent; ++j) fputc(' ', out);
            fprintf(out, "%s\n", work);
        }
    }
}

#ifndef _TEST
int main(void) {
    FILE *in = fopen("ixxc.conf", "r");
    if (!in) { perror("ixxc.conf lesen"); return 1; }
    FILE *out = fopen("ixxc.conf.tmp", "w");
    if (!out) { perror("ixxc.conf.tmp schreiben"); fclose(in); return 1; }
    process_config(in, out);
    fclose(in); fclose(out);
    // Überschreiben
    remove("ixxc.conf");
    rename("ixxc.conf.tmp", "ixxc.conf");
    return 0;
}
#else
int main(void) {
    // Testdaten
    const char *input =
        "main {\n"
        "file_list [\n"
        "/dat/src/frontends/IIIIIIIIIi1.html,          /howto/asm,           ixxc.de,\n"
        "/dat/src/frontends/i4.html,          GET /sha256sum,           ixxc.de,\n"
        "]\n"
        "subblock {\n"
        "foo = bar\n"
        "}\n"
        "}\n";

    // Schreibe Testdaten in temp Datei
    FILE *in = fopen("test_in.conf", "w");
    fputs(input, in);
    fclose(in);

    in = fopen("test_in.conf", "r");
    FILE *out = fopen("test_out.conf", "w");
    process_config(in, out);
    fclose(in); fclose(out);

    out = fopen("test_out.conf", "r");
    char buf[256];
    while (fgets(buf, sizeof(buf), out))
        fputs(buf, stdout);
    fclose(out);
    remove("test_in.conf");
    remove("test_out.conf");
    return 0;
}
#endif

