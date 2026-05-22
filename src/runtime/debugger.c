#include "pseudo/debugger.h"
#include "pseudo/runtime_internal.h"
#include "pseudo/environment.h"
#include "pseudo/value.h"
#include "pseudo/string.h"
#include <stdlib.h>
#include <stdio.h>

typedef struct {
    const char* name;
    string_t* value;
    string_t* type;
} var_entry_t;

typedef struct {
    var_entry_t* vars;
    size_t count;
    size_t capacity;
} var_collector_t;

static void collect_variable(const string_t* name, const value_t* value, void* user_data) {
    var_collector_t* c = (var_collector_t*)user_data;

    if (c->count >= c->capacity) {
        c->capacity = c->capacity == 0 ? 8 : c->capacity * 2;
        c->vars = realloc(c->vars, c->capacity * sizeof(var_entry_t));
    }

    var_entry_t* e = &c->vars[c->count];
    e->name = string_cstr(name);
    e->value = value_to_string(value);

    switch (value_type(value)) {
        case VALUE_INT:    e->type = string_create_from("int");    break;
        case VALUE_FLOAT:  e->type = string_create_from("float");  break;
        case VALUE_STRING: e->type = string_create_from("string"); break;
        default:           e->type = string_create_from("unknown"); break;
    }

    c->count++;
}

static void escape_json(string_t* out, const string_t* str) {
    const char* s = string_cstr(str);
    while (*s) {
        switch (*s) {
            case '"':  string_append(out, "\\\""); break;
            case '\\': string_append(out, "\\\\"); break;
            case '\n': string_append(out, "\\n");  break;
            case '\r': string_append(out, "\\r");  break;
            case '\t': string_append(out, "\\t");  break;
            default:
                if ((unsigned char)*s < 32) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", (unsigned char)*s);
                    string_append(out, buf);
                } else {
                    string_append_char(out, *s);
                }
                break;
        }
        s++;
    }
}

string_t* runtime_get_variables_json(runtime_t* rt) {
    string_t* json = string_create();
    string_append_char(json, '[');

    if (!rt) {
        string_append_char(json, ']');
        return json;
    }

    var_collector_t c = { NULL, 0, 0 };
    env_foreach(rt->env, collect_variable, &c);

    for (size_t i = 0; i < c.count; i++) {
        if (i > 0) string_append_char(json, ',');
        string_append(json, "{\"name\":\"");
        string_append(json, c.vars[i].name);
        string_append(json, "\",\"value\":\"");
        escape_json(json, c.vars[i].value);
        string_append(json, "\",\"type\":\"");
        string_append(json, string_cstr(c.vars[i].type));
        string_append(json, "\"}");
        string_destroy(c.vars[i].value);
        string_destroy(c.vars[i].type);
    }
    free(c.vars);

    string_append_char(json, ']');
    return json;
}
