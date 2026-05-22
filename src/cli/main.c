#include "pseudo/formatter.h"
#include "pseudo/check.h"
#include "pseudo/parser.h"
#include "pseudo/runtime.h"
#include "pseudo/transpiler.h"
#include "pseudo/equivalence.h"
#include "pseudo/io.h"
#include "pseudo/string.h"
#include <tree_sitter/api.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog_name) {
    printf("Usage: %s <command> [options]\n\n", prog_name);
    printf("Commands:\n");
    printf("  run <file>                    Execute pseudocode file\n");
    printf("  format <file>                 Format pseudocode file (normalize symbols)\n");
    printf("  check <file>                  Analiza statica (linter) a pseudocodului\n");
    printf("  parse <file>                  Parse and show syntax tree\n");
    printf("  debug <file>                  Debug tree (shows all nodes + ERROR/MISSING)\n");
    printf("  transpile <target> <file>     Transpile to C, C++ or Pascal\n");
    printf("                                target: c | cpp | pascal\n");
    printf("  equivalence <file> <line> <target>  Convert loop to equivalent\n");
    printf("                                line: 0-indexed line of loop keyword\n");
    printf("                                target: for | while | do_while | repeat\n");
    printf("  help                          Show this help message\n");
    printf("\nExample:\n");
    printf("  %s run program.pseudo\n", prog_name);
    printf("  %s transpile c program.pseudo\n", prog_name);
    printf("  %s equivalence program.pseudo 3 while\n", prog_name);
}

static string_t* read_file(const char* filename) {
    FILE* file = fopen(filename, "r");
    if (!file) {
        fprintf(stderr, "Eroare: Nu se poate deschide fisierul '%s'\n", filename);
        return NULL;
    }

    string_t* content = string_create();
    char buffer[4096];
    size_t bytes_read;

    while ((bytes_read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        string_append_buf(content, buffer, bytes_read);
    }

    fclose(file);
    return content;
}

static int cmd_format(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Eroare: comanda format necesita un fisier\n\n");
        print_usage(argv[0]);
        return 1;
    }

    string_t* input = read_file(argv[2]);
    if (!input) {
        return 1;
    }

    string_t* output = format_source(input);
    printf("%s", string_cstr(output));

    string_destroy(input);
    string_destroy(output);

    return 0;
}

static int cmd_parse(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Eroare: comanda parse necesita un fisier\n\n");
        print_usage(argv[0]);
        return 1;
    }

    // Read file
    string_t* input = read_file(argv[2]);
    if (!input) {
        return 1;
    }

    // Lint first
    string_t* linted = format_source(input);
    string_destroy(input);

    // Parse
    parser_t* parser = parser_create();
    if (!parser) {
        fprintf(stderr, "Eroare: Nu s-a putut crea parser-ul\n");
        string_destroy(linted);
        return 1;
    }

    parser_error_t error = parser_parse(parser, linted);

    if (error.type != PARSER_OK) {
        fprintf(stderr, "Eroare de sintaxa la linia %u, coloana %u:\n\n",
                error.line + 1, error.column + 1);
        if (error.message) {
            fprintf(stderr, "%s\n", string_cstr(error.message));
        }
        parser_error_free(&error);
        parser_destroy(parser);
        string_destroy(linted);
        return 1;
    }

    // Print tree
    string_t* tree_str = parser_pretty_tree(parser);
    printf("%s", string_cstr(tree_str));
    string_destroy(tree_str);

    parser_destroy(parser);
    string_destroy(linted);

    return 0;
}

static int cmd_debug(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Eroare: comanda debug necesita un fisier\n\n");
        print_usage(argv[0]);
        return 1;
    }

    // Read file
    string_t* input = read_file(argv[2]);
    if (!input) {
        return 1;
    }

    // Lint first
    string_t* linted = format_source(input);
    string_destroy(input);

    // Parse (ignore errors - we want to see the tree anyway)
    parser_t* parser = parser_create();
    if (!parser) {
        fprintf(stderr, "Eroare: Nu s-a putut crea parser-ul\n");
        string_destroy(linted);
        return 1;
    }

    parser_error_t error = parser_parse(parser, linted);
    parser_error_free(&error);  // Ignore errors

    // Print debug tree
    string_t* tree_str = parser_debug_tree(parser);
    printf("%s", string_cstr(tree_str));
    string_destroy(tree_str);

    parser_destroy(parser);
    string_destroy(linted);

    return 0;
}

static int cmd_transpile(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "Eroare: comanda transpile necesita un target si un fisier\n\n");
        print_usage(argv[0]);
        return 1;
    }

    const char* target   = argv[2];
    const char* filename = argv[3];

    int lang = transpile_lang_from_str(target);
    if (lang < 0) {
        fprintf(stderr, "Eroare: target necunoscut '%s' (acceptat: c, cpp, pascal)\n", target);
        return 1;
    }

    string_t* input = read_file(filename);
    if (!input) return 1;

    char* error  = NULL;
    char* result = transpile_source(string_cstr(input), (transpile_lang_t)lang, &error);
    string_destroy(input);

    if (!result) {
        fprintf(stderr, "Eroare de transpilare: %s\n", error ? error : "eroare necunoscuta");
        free(error);
        return 1;
    }

    printf("%s", result);
    free(result);
    return 0;
}

static int cmd_equivalence(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "Eroare: comanda equivalence necesita <file> <line> <target>\n\n");
        print_usage(argv[0]);
        return 1;
    }

    const char* filename = argv[2];
    int line = atoi(argv[3]);
    const char* target = argv[4];

    string_t* input = read_file(filename);
    if (!input) return 1;

    char* result = equiv_convert_loop(string_cstr(input), (uint32_t)line, 0, target);
    string_destroy(input);

    if (!result) {
        fprintf(stderr, "Eroare: conversie esuata\n");
        return 1;
    }

    // Check for error JSON
    if (result[0] == '{') {
        fprintf(stderr, "Eroare: %s\n", result);
        free(result);
        return 1;
    }

    printf("%s", result);
    free(result);
    return 0;
}

static int cmd_check(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Eroare: comanda check necesita un fisier\n\n");
        print_usage(argv[0]);
        return 1;
    }

    string_t* input = read_file(argv[2]);
    if (!input) return 1;

    string_t* formatted = format_source(input);
    string_destroy(input);

    parser_t* parser = parser_create();
    if (!parser) {
        fprintf(stderr, "Eroare: Nu s-a putut crea parser-ul\n");
        string_destroy(formatted);
        return 1;
    }

    parser_error_t error = parser_parse(parser, formatted);
    string_destroy(formatted);
    parser_error_free(&error);

    check_result_t* result = check_analyze(parser);
    parser_destroy(parser);

    if (!result || result->count == 0) {
        printf("Niciun avertisment.\n");
        check_result_free(result);
        return 0;
    }

    for (size_t i = 0; i < result->count; i++) {
        check_diag_t* d = &result->items[i];
        const char* label = (d->severity == CHECK_ERROR) ? "eroare" : "avertisment";
        printf("%s[%s] la linia %u, coloana %u: %s\n",
               label, d->code, d->line, d->column, string_cstr(d->message));
    }

    check_result_free(result);
    return 1;
}

static int cmd_run(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Eroare: comanda run necesita un fisier\n\n");
        print_usage(argv[0]);
        return 1;
    }

    string_t* input = read_file(argv[2]);
    if (!input) {
        return 1;
    }

    // Create runtime with stdio backend
    io_t* io = io_stdio_create();
    if (!io) {
        fprintf(stderr, "Eroare: Nu s-a putut crea interfata I/O\n");
        string_destroy(input);
        return 1;
    }

    runtime_t* rt = runtime_create(io);
    if (!rt) {
        fprintf(stderr, "Eroare: Nu s-a putut crea runtime-ul\n");
        io_destroy(io);
        string_destroy(input);
        return 1;
    }

    // Load and run
    if (!runtime_load(rt, string_cstr(input))) {
        fprintf(stderr, "%s\n", runtime_get_error(rt));
        runtime_destroy(rt);
        io_destroy(io);
        string_destroy(input);
        return 1;
    }

    exec_state_t state = runtime_run(rt);

    if (state == EXEC_ERROR) {
        fprintf(stderr, "\nEroare: %s\n", runtime_get_error(rt));
        runtime_destroy(rt);
        io_destroy(io);
        string_destroy(input);
        return 1;
    }

    runtime_destroy(rt);
    io_destroy(io);
    string_destroy(input);

    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const char* command = argv[1];

    if (strcmp(command, "run") == 0) {
        return cmd_run(argc, argv);
    } else if (strcmp(command, "format") == 0) {
        return cmd_format(argc, argv);
    } else if (strcmp(command, "check") == 0) {
        return cmd_check(argc, argv);
    } else if (strcmp(command, "parse") == 0) {
        return cmd_parse(argc, argv);
    } else if (strcmp(command, "debug") == 0) {
        return cmd_debug(argc, argv);
    } else if (strcmp(command, "transpile") == 0) {
        return cmd_transpile(argc, argv);
    } else if (strcmp(command, "equivalence") == 0) {
        return cmd_equivalence(argc, argv);
    } else if (strcmp(command, "help") == 0 || strcmp(command, "--help") == 0 || strcmp(command, "-h") == 0) {
        print_usage(argv[0]);
        return 0;
    } else {
        fprintf(stderr, "Eroare: Comanda necunoscuta '%s'\n\n", command);
        print_usage(argv[0]);
        return 1;
    }
}
