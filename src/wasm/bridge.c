#include "pseudo/runtime.h"
#include "pseudo/debugger.h"
#include "pseudo/formatter.h"
#include "pseudo/check.h"
#include "pseudo/transpiler.h"
#include "pseudo/equivalence.h"
#include "pseudo/string.h"
#include "pseudo/io.h"
#include <emscripten.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static runtime_t* g_runtime = NULL;
static io_t* g_io = NULL;
static const char* g_init_error = NULL;

EMSCRIPTEN_KEEPALIVE
int pseudo_init(void) {
    g_init_error = NULL;

    if (g_runtime) {
        runtime_destroy(g_runtime);
        g_runtime = NULL;
    }
    if (g_io) {
        g_io->ops.destroy(g_io);
        g_io = NULL;
    }

    g_io = io_buffered_create();
    if (!g_io) {
        g_init_error = "Failed to create I/O buffer";
        return 0;
    }

    g_runtime = runtime_create(g_io);
    if (!g_runtime) {
        g_init_error = "Failed to create runtime (parser initialization failed)";
        g_io->ops.destroy(g_io);
        g_io = NULL;
        return 0;
    }

    return 1;
}

EMSCRIPTEN_KEEPALIVE
const char* pseudo_get_init_error(void) {
    return g_init_error;
}

EMSCRIPTEN_KEEPALIVE
int pseudo_load(const char* source) {
    if (!g_runtime || !source) return 0;
    return runtime_load(g_runtime, source) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
int pseudo_step(void) {
    if (!g_runtime) return 1; // EXEC_DONE
    return (int)runtime_step(g_runtime);
}

EMSCRIPTEN_KEEPALIVE
int pseudo_run(void) {
    if (!g_runtime) return 1; // EXEC_DONE
    return (int)runtime_run(g_runtime);
}

EMSCRIPTEN_KEEPALIVE
int pseudo_step_over(void) {
    if (!g_runtime) return 1; // EXEC_DONE
    return (int)runtime_step_over(g_runtime);
}

EMSCRIPTEN_KEEPALIVE
int pseudo_get_stack_depth(void) {
    if (!g_runtime) return -1;
    return runtime_get_stack_depth(g_runtime);
}

EMSCRIPTEN_KEEPALIVE
void pseudo_push_input(const char* value) {
    if (!g_io || !value) return;
    io_buffered_push_input(g_io, value);
    // Resume execution now that input is available
    if (g_runtime) {
        runtime_resume(g_runtime);
    }
}

EMSCRIPTEN_KEEPALIVE
int pseudo_has_output(void) {
    if (!g_io) return 0;
    return io_buffered_has_output(g_io) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
char* pseudo_pop_output(void) {
    if (!g_io) return NULL;
    return io_buffered_pop_output(g_io);
}

EMSCRIPTEN_KEEPALIVE
void pseudo_free_output(char* ptr) {
    free(ptr);
}

EMSCRIPTEN_KEEPALIVE
const char* pseudo_get_error(void) {
    if (!g_runtime) return NULL;
    return runtime_get_error(g_runtime);
}

EMSCRIPTEN_KEEPALIVE
int pseudo_get_line(void) {
    if (!g_runtime) return 0;
    return (int)runtime_get_current_line(g_runtime);
}

EMSCRIPTEN_KEEPALIVE
void pseudo_reset(void) {
    if (g_io) {
        io_buffered_clear(g_io);
    }
    // Runtime will be reset on next load
}

EMSCRIPTEN_KEEPALIVE
int pseudo_needs_input(void) {
    if (!g_io) return 0;
    return io_buffered_needs_input(g_io) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
void pseudo_request_stop(void) {
    if (g_runtime) {
        runtime_request_stop(g_runtime);
    }
}

// === Debugger exports ===

EMSCRIPTEN_KEEPALIVE
void pseudo_set_debug_mode(int enabled) {
    if (g_runtime) {
        runtime_set_debug_mode(g_runtime, enabled != 0);
    }
}

// Build state JSON: {"status":N,"line":N,"variables":[...],"condition":{...}}
// status values match exec_state_t: 0=CONTINUE, 1=DONE, 2=NEEDS_INPUT, 3=ERROR
static char* build_state_json(int status) {
    string_t* vars_json = g_runtime ? runtime_get_variables_json(g_runtime) : NULL;
    condition_info_t cond = g_runtime ? runtime_get_last_condition(g_runtime)
                                      : (condition_info_t){ NULL, false, false };
    uint32_t line = g_runtime ? runtime_get_current_line(g_runtime) : 0;

    size_t vars_len = vars_json ? string_length(vars_json) : 2;
    size_t cond_text_len = cond.valid && cond.condition_text ? strlen(cond.condition_text) : 0;
    size_t buf = vars_len + cond_text_len * 2 + 128;

    char* result = malloc(buf);
    if (!result) {
        string_destroy(vars_json);
        return NULL;
    }

    // condition fragment
    char cond_buf[cond_text_len * 2 + 64 + 1];
    if (cond.valid && cond.condition_text) {
        // minimal escape: replace " with \"
        char escaped[cond_text_len * 2 + 1];
        size_t ei = 0;
        for (const char* p = cond.condition_text; *p; p++) {
            if (*p == '"')  { escaped[ei++] = '\\'; escaped[ei++] = '"'; }
            else            { escaped[ei++] = *p; }
        }
        escaped[ei] = '\0';
        snprintf(cond_buf, sizeof(cond_buf),
                 "{\"text\":\"%s\",\"result\":%s,\"valid\":true}",
                 escaped, cond.result ? "true" : "false");
    } else {
        strcpy(cond_buf, "{\"valid\":false}");
    }

    snprintf(result, buf,
             "{\"status\":%d,\"line\":%u,\"variables\":%s,\"condition\":%s}",
             status, line,
             vars_json ? string_cstr(vars_json) : "[]",
             cond_buf);

    string_destroy(vars_json);
    return result;
}

// Execute one step and return full state JSON (freed by pseudo_free_output)
EMSCRIPTEN_KEEPALIVE
char* pseudo_debug_step(void) {
    int status = g_runtime ? (int)runtime_step(g_runtime) : 1;
    return build_state_json(status);
}

// Return current state without executing (for initial display and after pseudo_run)
EMSCRIPTEN_KEEPALIVE
char* pseudo_debug_get_state(void) {
    return build_state_json(0);
}

// Reset debug state (called on new run)
EMSCRIPTEN_KEEPALIVE
void pseudo_debug_reset(void) {
    // Nothing to reset now that snapshots are gone; kept for API symmetry
}

// === Transpiler export ===

EMSCRIPTEN_KEEPALIVE
char* pseudo_transpile(const char* source, const char* language) {
    if (!source || !language) return NULL;

    int lang = transpile_lang_from_str(language);
    if (lang < 0) return NULL;

    char* error  = NULL;
    char* result = transpile_source(source, (transpile_lang_t)lang, &error);

    if (!result) {
        // Return the error message so JS can display it; caller frees with pseudo_free_output
        return error;
    }
    free(error);
    return result;
}

// === Equivalence exports ===

EMSCRIPTEN_KEEPALIVE
char* pseudo_get_all_loops(const char* source) {
    if (!source) return NULL;
    return equiv_get_all_loops(source);
}

EMSCRIPTEN_KEEPALIVE
char* pseudo_convert_loop(const char* source, int line, int col,
                          const char* target_type) {
    if (!source || !target_type) return NULL;
    return equiv_convert_loop(source, (uint32_t)line, (uint32_t)col, target_type);
}

// === Check (semantic linter) export ===

EMSCRIPTEN_KEEPALIVE
char* pseudo_check(const char* source) {
    if (!source) {
        char* empty = malloc(3);
        if (empty) strcpy(empty, "[]");
        return empty;
    }

    string_t* src = string_create_from(source);
    if (!src) return NULL;
    string_t* formatted = format_source(src);
    string_destroy(src);
    if (!formatted) return NULL;

    parser_t* parser = parser_create();
    if (!parser) {
        string_destroy(formatted);
        return NULL;
    }
    parser_error_t perr = parser_parse(parser, formatted);
    string_destroy(formatted);
    parser_error_free(&perr);

    check_result_t* result = check_analyze(parser);
    parser_destroy(parser);

    if (!result || result->count == 0) {
        check_result_free(result);
        char* empty = malloc(3);
        if (empty) strcpy(empty, "[]");
        return empty;
    }

    // Serialize to JSON: [{"severity":"warning","code":"W001","line":3,"col":8,"message":"..."}]
    size_t buf_size = result->count * 512 + 32;
    char* json = malloc(buf_size);
    if (!json) {
        check_result_free(result);
        return NULL;
    }

    size_t pos = 0;
    json[pos++] = '[';

    for (size_t i = 0; i < result->count; i++) {
        check_diag_t* d = &result->items[i];
        const char* sev = (d->severity == CHECK_ERROR)   ? "error"   :
                          (d->severity == CHECK_WARNING) ? "warning" : "info";
        const char* msg = string_cstr(d->message);

        if (i > 0) json[pos++] = ',';

        // Write prefix
        int n = snprintf(json + pos, buf_size - pos,
            "{\"severity\":\"%s\",\"code\":\"%s\",\"line\":%u,\"col\":%u,\"message\":\"",
            sev, d->code, d->line, d->column);
        if (n < 0 || (size_t)n >= buf_size - pos) break;
        pos += (size_t)n;

        // JSON-escape message
        for (const char* p = msg; *p && pos + 4 < buf_size; p++) {
            if (*p == '"')      { json[pos++] = '\\'; json[pos++] = '"'; }
            else if (*p == '\\') { json[pos++] = '\\'; json[pos++] = '\\'; }
            else if (*p == '\n') { json[pos++] = '\\'; json[pos++] = 'n'; }
            else                 { json[pos++] = *p; }
        }

        if (pos + 4 < buf_size) {
            json[pos++] = '"';
            json[pos++] = '}';
        }
    }

    if (pos + 2 <= buf_size) {
        json[pos++] = ']';
        json[pos] = '\0';
    } else {
        json[buf_size - 1] = '\0';
    }

    check_result_free(result);
    return json;
}

// === Formatter export ===

EMSCRIPTEN_KEEPALIVE
char* pseudo_format(const char* source) {
    if (!source) return NULL;

    string_t* src = string_create_from(source);
    if (!src) return NULL;

    string_t* formatted = format_source(src);
    string_destroy(src);

    if (!formatted) return NULL;

    // Copy to malloc'd buffer for JS to free
    const char* str = string_cstr(formatted);
    size_t len = string_length(formatted);
    char* result = malloc(len + 1);
    if (result) {
        memcpy(result, str, len + 1);
    }
    string_destroy(formatted);
    return result;
}
