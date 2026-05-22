#include "pseudo/check.h"
#include "pseudo/hashmap.h"
#include "pseudo/string.h"
#include "pseudo/parser_errors.h"
#include <tree_sitter/api.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <math.h>

// ─── Dynamic statement list ───────────────────────────────────────────────────

typedef struct {
    TSNode*  nodes;
    uint32_t count, cap;
} stmt_list_t;

static void sl_push(stmt_list_t* l, TSNode n) {
    if (l->count >= l->cap) {
        l->cap = l->cap ? l->cap * 2 : 8;
        l->nodes = realloc(l->nodes, l->cap * sizeof(TSNode));
    }
    l->nodes[l->count++] = n;
}

static void sl_free(stmt_list_t* l) {
    free(l->nodes);
    l->nodes = NULL;
    l->count = l->cap = 0;
}

// ─── Result management ────────────────────────────────────────────────────────

void check_result_free(check_result_t* result) {
    if (!result) return;
    for (size_t i = 0; i < result->count; i++)
        string_destroy(result->items[i].message);
    free(result->items);
    free(result);
}

static void emit(check_result_t* r, check_severity_t sev, const char* code,
                 uint32_t line, uint32_t col, string_t* msg) {
    if (r->count >= r->cap) {
        r->cap = r->cap ? r->cap * 2 : 8;
        r->items = realloc(r->items, r->cap * sizeof(check_diag_t));
    }
    check_diag_t* d = &r->items[r->count++];
    d->severity = sev;
    d->code = code;
    d->line = line;
    d->column = col;
    d->message = msg;
}

// ─── AST helpers ──────────────────────────────────────────────────────────────

// Unwrap transparent expr wrappers
static TSNode unwrap_expr(TSNode n) {
    while (strcmp(ts_node_type(n), NODE_EXPR) == 0 && ts_node_named_child_count(n) == 1)
        n = ts_node_named_child(n, 0);
    return n;
}

// Returns malloc'd identifier name if expr is a bare identifier, else NULL
static char* single_identifier(TSNode expr_node, parser_t* parser) {
    TSNode n = unwrap_expr(expr_node);
    if (!parser_node_is_type(n, NODE_ATOM)) return NULL;
    if (ts_node_named_child_count(n) != 1) return NULL;
    TSNode inner = ts_node_named_child(n, 0);
    if (!parser_node_is_type(inner, NODE_IDENTIFIER)) return NULL;
    string_t* s = parser_node_text(parser, inner);
    if (!s) return NULL;
    char* result = strdup(string_cstr(s));
    string_destroy(s);
    return result;
}

// True if the expr reduces to the literal "0"
static bool is_zero_literal(TSNode expr_node, parser_t* parser) {
    TSNode n = unwrap_expr(expr_node);
    if (!parser_node_is_type(n, NODE_ATOM)) return false;
    if (ts_node_named_child_count(n) != 1) return false;
    TSNode inner = ts_node_named_child(n, 0);
    if (!parser_node_is_type(inner, NODE_NUMBER)) return false;
    string_t* s = parser_node_text(parser, inner);
    bool zero = s && string_equals(s, "0");
    string_destroy(s);
    return zero;
}

// DFS: true if any identifier in node matches name
static bool uses_identifier(TSNode n, parser_t* parser, const char* name) {
    if (ts_node_is_null(n)) return false;
    if (parser_node_is_type(n, NODE_IDENTIFIER)) {
        string_t* s = parser_node_text(parser, n);
        bool match = s && string_equals(s, name);
        string_destroy(s);
        return match;
    }
    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        if (uses_identifier(ts_node_child(n, i), parser, name)) return true;
    return false;
}

// ─── Constant expression evaluator ───────────────────────────────────────────

typedef enum { CVAL_UNKNOWN = 0, CVAL_NUMBER, CVAL_BOOL } cval_type_t;
typedef struct { cval_type_t type; double num; bool bval; } cval_t;

static cval_t cnum(double v)  { return (cval_t){ CVAL_NUMBER, v, false }; }
static cval_t cbool_v(bool b) { return (cval_t){ CVAL_BOOL, 0.0, b }; }
static const cval_t CUNKNOWN_V = { CVAL_UNKNOWN, 0.0, false };

// ─── Constant propagation environment ────────────────────────────────────────

#define CONST_ENV_MAX 64

typedef struct { char name[64]; cval_t val; } const_entry_t;
typedef struct { const_entry_t entries[CONST_ENV_MAX]; int count; } const_env_t;

static cval_t env_lookup(const const_env_t* env, const char* name) {
    for (int i = 0; i < env->count; i++)
        if (strcmp(env->entries[i].name, name) == 0) return env->entries[i].val;
    return CUNKNOWN_V;
}

static void env_set(const_env_t* env, const char* name, cval_t val) {
    for (int i = 0; i < env->count; i++) {
        if (strcmp(env->entries[i].name, name) == 0) { env->entries[i].val = val; return; }
    }
    if (env->count < CONST_ENV_MAX) {
        strncpy(env->entries[env->count].name, name, 63);
        env->entries[env->count].name[63] = '\0';
        env->entries[env->count++].val = val;
    }
}

static void env_invalidate(const_env_t* env, const char* name) {
    for (int i = 0; i < env->count; i++) {
        if (strcmp(env->entries[i].name, name) == 0) {
            env->entries[i] = env->entries[--env->count]; return;
        }
    }
}

static cval_t eval_expr(TSNode n, parser_t* parser, const const_env_t* env) {
    if (ts_node_is_null(n)) return CUNKNOWN_V;
    const char* type = ts_node_type(n);

    // Transparent wrappers
    if (strcmp(type, NODE_EXPR) == 0 || strcmp(type, NODE_ATOM) == 0) {
        uint32_t nc = ts_node_named_child_count(n);
        if (nc == 1) return eval_expr(ts_node_named_child(n, 0), parser, env);
        return CUNKNOWN_V;
    }
    if (strcmp(type, NODE_PAREN) == 0) {
        TSNode inner = parser_child_by_field(n, "inner");
        return ts_node_is_null(inner) ? CUNKNOWN_V : eval_expr(inner, parser, env);
    }
    if (strcmp(type, NODE_FLOOR) == 0) {
        TSNode inner = parser_child_by_field(n, "inner");
        cval_t v = ts_node_is_null(inner) ? CUNKNOWN_V : eval_expr(inner, parser, env);
        if (v.type == CVAL_NUMBER) return cnum(floor(v.num));
        return CUNKNOWN_V;
    }

    // Identifier: look up in propagation environment
    if (strcmp(type, NODE_IDENTIFIER) == 0) {
        if (!env) return CUNKNOWN_V;
        string_t* s = parser_node_text(parser, n);
        if (!s) return CUNKNOWN_V;
        cval_t r = env_lookup(env, string_cstr(s));
        string_destroy(s);
        return r;
    }

    // Number literal
    if (strcmp(type, NODE_NUMBER) == 0) {
        string_t* s = parser_node_text(parser, n);
        if (!s) return CUNKNOWN_V;
        double val = atof(string_cstr(s));
        string_destroy(s);
        return cnum(val);
    }

    // Unary negation
    if (strcmp(type, NODE_NEG_EXPR) == 0) {
        TSNode operand = parser_child_by_field(n, "operand");
        cval_t v = eval_expr(operand, parser, env);
        if (v.type == CVAL_NUMBER) return cnum(-v.num);
        return CUNKNOWN_V;
    }

    // Arithmetic: add_expr, mul_expr
    if (strcmp(type, NODE_ADD_EXPR) == 0 || strcmp(type, NODE_MUL_EXPR) == 0) {
        TSNode left  = parser_child_by_field(n, "left");
        TSNode right = parser_child_by_field(n, "right");
        TSNode op_n  = parser_child_by_field(n, "op");
        cval_t lv = eval_expr(left, parser, env);
        cval_t rv = eval_expr(right, parser, env);
        if (lv.type != CVAL_NUMBER || rv.type != CVAL_NUMBER || ts_node_is_null(op_n))
            return CUNKNOWN_V;
        string_t* op_s = parser_node_text(parser, op_n);
        if (!op_s) return CUNKNOWN_V;
        cval_t result = CUNKNOWN_V;
        if      (string_equals(op_s, "+")) result = cnum(lv.num + rv.num);
        else if (string_equals(op_s, "-")) result = cnum(lv.num - rv.num);
        else if (string_equals(op_s, "*")) result = cnum(lv.num * rv.num);
        else if (string_equals(op_s, "/") && rv.num != 0.0) result = cnum(lv.num / rv.num);
        else if (string_equals(op_s, "%") && rv.num != 0.0)
            result = cnum((double)((long long)lv.num % (long long)rv.num));
        string_destroy(op_s);
        return result;
    }

    // Comparison → bool
    if (strcmp(type, NODE_COMPARE_EXPR) == 0) {
        TSNode left  = parser_child_by_field(n, "left");
        TSNode right = parser_child_by_field(n, "right");
        TSNode op_n  = parser_child_by_field(n, "op");
        if (ts_node_is_null(op_n)) return CUNKNOWN_V;
        string_t* op_s = parser_node_text(parser, op_n);
        if (!op_s) return CUNKNOWN_V;

        cval_t lv = eval_expr(left, parser, env);
        cval_t rv = eval_expr(right, parser, env);

        // Both sides are constant numbers
        if (lv.type == CVAL_NUMBER && rv.type == CVAL_NUMBER) {
            bool res = false;
            if      (string_equals(op_s, "="))  res = lv.num == rv.num;
            else if (string_equals(op_s, "!=")) res = lv.num != rv.num;
            else if (string_equals(op_s, "<"))  res = lv.num <  rv.num;
            else if (string_equals(op_s, "<=")) res = lv.num <= rv.num;
            else if (string_equals(op_s, ">"))  res = lv.num >  rv.num;
            else if (string_equals(op_s, ">=")) res = lv.num >= rv.num;
            string_destroy(op_s);
            return cbool_v(res);
        }

        // Same source text on both sides (e.g. x = x, a+b <= a+b)
        string_t* lt = parser_node_text(parser, left);
        string_t* rt = parser_node_text(parser, right);
        cval_t result = CUNKNOWN_V;
        if (lt && rt && string_equals_string(lt, rt)) {
            bool res = false, known = true;
            if      (string_equals(op_s, "=")  || string_equals(op_s, "<=") || string_equals(op_s, ">=")) res = true;
            else if (string_equals(op_s, "!=") || string_equals(op_s, "<")  || string_equals(op_s, ">"))  res = false;
            else known = false;
            if (known) result = cbool_v(res);
        }
        string_destroy(lt); string_destroy(rt); string_destroy(op_s);
        return result;
    }

    // NOT
    if (strcmp(type, NODE_NOT_EXPR) == 0) {
        TSNode operand = parser_child_by_field(n, "operand");
        cval_t v = eval_expr(operand, parser, env);
        if (v.type == CVAL_BOOL) return cbool_v(!v.bval);
        return CUNKNOWN_V;
    }

    // AND — short-circuit + complementary (x SI NOT x → false)
    if (strcmp(type, NODE_AND_EXPR) == 0) {
        TSNode left  = parser_child_by_field(n, "left");
        TSNode right = parser_child_by_field(n, "right");
        cval_t lv = eval_expr(left, parser, env);
        cval_t rv = eval_expr(right, parser, env);
        if (lv.type == CVAL_BOOL && !lv.bval) return cbool_v(false);
        if (rv.type == CVAL_BOOL && !rv.bval) return cbool_v(false);
        if (lv.type == CVAL_BOOL && lv.bval && rv.type == CVAL_BOOL && rv.bval) return cbool_v(true);
        for (int pass = 0; pass < 2; pass++) {
            TSNode a = unwrap_expr(pass == 0 ? right : left);
            TSNode b = pass == 0 ? left  : right;
            if (!parser_node_is_type(a, NODE_NOT_EXPR)) continue;
            TSNode ao = parser_child_by_field(a, "operand");
            string_t* at = parser_node_text(parser, ao);
            string_t* bt = parser_node_text(parser, b);
            bool match = at && bt && string_equals_string(at, bt);
            string_destroy(at); string_destroy(bt);
            if (match) return cbool_v(false);
        }
        return CUNKNOWN_V;
    }

    // OR — short-circuit + complementary (x SAU NOT x → true)
    if (strcmp(type, NODE_OR_EXPR) == 0) {
        TSNode left  = parser_child_by_field(n, "left");
        TSNode right = parser_child_by_field(n, "right");
        cval_t lv = eval_expr(left, parser, env);
        cval_t rv = eval_expr(right, parser, env);
        if (lv.type == CVAL_BOOL && lv.bval)  return cbool_v(true);
        if (rv.type == CVAL_BOOL && rv.bval)  return cbool_v(true);
        if (lv.type == CVAL_BOOL && !lv.bval && rv.type == CVAL_BOOL && !rv.bval) return cbool_v(false);
        for (int pass = 0; pass < 2; pass++) {
            TSNode a = unwrap_expr(pass == 0 ? right : left);
            TSNode b = pass == 0 ? left  : right;
            if (!parser_node_is_type(a, NODE_NOT_EXPR)) continue;
            TSNode ao = parser_child_by_field(a, "operand");
            string_t* at = parser_node_text(parser, ao);
            string_t* bt = parser_node_text(parser, b);
            bool match = at && bt && string_equals_string(at, bt);
            string_destroy(at); string_destroy(bt);
            if (match) return cbool_v(true);
        }
        return CUNKNOWN_V;
    }

    return CUNKNOWN_V;
}

// ─── Statement collection ─────────────────────────────────────────────────────

// Collect body stmts from a block node (program/if/for/while/do_while/repeat).
// Each child `stmt` is unwrapped; `multi_stmt` children are flattened.
static void collect_stmts(TSNode block, stmt_list_t* list) {
    uint32_t nc = ts_node_child_count(block);
    for (uint32_t i = 0; i < nc; i++) {
        TSNode child = ts_node_child(block, i);
        if (!ts_node_is_named(child)) continue;
        if (!parser_node_is_type(child, NODE_STMT)) continue;
        // stmt wrapper → single named child
        if (ts_node_named_child_count(child) != 1) continue;
        TSNode inner = ts_node_named_child(child, 0);
        if (parser_node_is_type(inner, NODE_MULTI_STMT)) {
            uint32_t mnc = ts_node_named_child_count(inner);
            for (uint32_t j = 0; j < mnc; j++)
                sl_push(list, ts_node_named_child(inner, j));
        } else {
            sl_push(list, inner);
        }
    }
}

// ─── W001–W004: Per-node checks ───────────────────────────────────────────────

static void check_node(TSNode n, parser_t* parser, check_result_t* result) {
    const char* type = ts_node_type(n);

    // W001: Division or modulo by zero literal
    if (strcmp(type, NODE_MUL_EXPR) == 0) {
        TSNode op_node = parser_child_by_field(n, "op");
        TSNode right   = parser_child_by_field(n, "right");
        if (!ts_node_is_null(op_node) && !ts_node_is_null(right)) {
            string_t* op_s = parser_node_text(parser, op_node);
            if (op_s && (string_equals(op_s, "/") || string_equals(op_s, "%"))) {
                if (is_zero_literal(right, parser)) {
                    string_t* msg = string_create_from("Impartire la zero: operatorul '");
                    string_append_string(msg, op_s);
                    string_append(msg, "' cu operandul drept 0");
                    TSPoint p = ts_node_start_point(n);
                    emit(result, CHECK_WARNING, "W001", p.row + 1, p.column + 1, msg);
                }
            }
            string_destroy(op_s);
        }
    }

    // W002: Self-assignment  x <- x
    if (strcmp(type, NODE_ASSIGN) == 0) {
        TSNode name_n = parser_child_by_field(n, "name");
        TSNode val_n  = parser_child_by_field(n, "value");
        if (!ts_node_is_null(name_n) && !ts_node_is_null(val_n)) {
            string_t* lhs   = parser_node_text(parser, name_n);
            char*     rhs_id = single_identifier(val_n, parser);
            if (lhs && rhs_id && string_equals(lhs, rhs_id)) {
                string_t* msg = string_create_from("Auto-atribuire: '");
                string_append(msg, rhs_id);
                string_append(msg, " <- ");
                string_append(msg, rhs_id);
                string_append(msg, "' nu are efect");
                TSPoint p = ts_node_start_point(n);
                emit(result, CHECK_WARNING, "W002", p.row + 1, p.column + 1, msg);
            }
            string_destroy(lhs);
            free(rhs_id);
        }
    }

    // W004: Empty block body
    if (strcmp(type, NODE_IF)      == 0 || strcmp(type, NODE_FOR)     == 0 ||
        strcmp(type, NODE_WHILE)   == 0 || strcmp(type, NODE_DO_WHILE)== 0 ||
        strcmp(type, NODE_REPEAT)  == 0) {
        uint32_t nc = ts_node_child_count(n);
        uint32_t stmt_count = 0;
        for (uint32_t i = 0; i < nc; i++)
            if (parser_node_is_type(ts_node_child(n, i), NODE_STMT)) stmt_count++;
        if (stmt_count == 0) {
            const char* kw =
                strcmp(type, NODE_IF)      == 0 ? "daca"              :
                strcmp(type, NODE_FOR)     == 0 ? "pentru"            :
                strcmp(type, NODE_WHILE)   == 0 ? "cat timp"          :
                strcmp(type, NODE_DO_WHILE)== 0 ? "executa..cat timp" :
                                                   "repeta";
            string_t* msg = string_create_from("Bloc gol: '");
            string_append(msg, kw);
            string_append(msg, "' fara nicio instructiune");
            TSPoint p = ts_node_start_point(n);
            emit(result, CHECK_WARNING, "W004", p.row + 1, p.column + 1, msg);
        }
    }
}

static bool is_infinite_loop(TSNode n, parser_t* parser);  // forward declaration
static void check_constant_condition_with_val(TSNode n, cval_t cv, parser_t* parser,
                                               check_result_t* result);  // forward declaration

// ─── W005 & W009: Consecutive statement analysis ──────────────────────────────

static void check_block_stmts(const stmt_list_t* stmts, parser_t* parser,
                               check_result_t* result) {
    if (stmts->count == 0) return;

    // W005: Swap via temp variable  T<-A ; A<-B ; B<-T  →  A <-> B
    for (uint32_t i = 0; i + 2 < stmts->count; i++) {
        TSNode s0 = stmts->nodes[i];
        TSNode s1 = stmts->nodes[i + 1];
        TSNode s2 = stmts->nodes[i + 2];
        if (!parser_node_is_type(s0, NODE_ASSIGN)) continue;
        if (!parser_node_is_type(s1, NODE_ASSIGN)) continue;
        if (!parser_node_is_type(s2, NODE_ASSIGN)) continue;

        // s0: T <- A  (T and A must be distinct identifiers)
        TSNode n0 = parser_child_by_field(s0, "name");
        TSNode v0 = parser_child_by_field(s0, "value");
        if (ts_node_is_null(n0) || ts_node_is_null(v0)) continue;
        string_t* T = parser_node_text(parser, n0);
        char*     A = single_identifier(v0, parser);
        if (!T || !A || string_equals(T, A)) { string_destroy(T); free(A); continue; }

        // s1: A <- B  (LHS must equal A; B must differ from T and A)
        TSNode n1 = parser_child_by_field(s1, "name");
        TSNode v1 = parser_child_by_field(s1, "value");
        if (ts_node_is_null(n1) || ts_node_is_null(v1)) {
            string_destroy(T); free(A); continue;
        }
        string_t* A1 = parser_node_text(parser, n1);
        char*     B  = single_identifier(v1, parser);
        if (!A1 || !B || !string_equals(A1, A) ||
            strcmp(B, string_cstr(T)) == 0 || strcmp(B, A) == 0) {
            string_destroy(T); free(A); string_destroy(A1); free(B); continue;
        }

        // s2: B <- T  (LHS must equal B; RHS must be T)
        TSNode n2 = parser_child_by_field(s2, "name");
        TSNode v2 = parser_child_by_field(s2, "value");
        if (ts_node_is_null(n2) || ts_node_is_null(v2)) {
            string_destroy(T); free(A); string_destroy(A1); free(B); continue;
        }
        string_t* B1 = parser_node_text(parser, n2);
        char*     T1 = single_identifier(v2, parser);
        if (!B1 || !T1 || !string_equals(B1, B) || !string_equals(T, T1)) {
            string_destroy(T); free(A); string_destroy(A1); free(B);
            string_destroy(B1); free(T1); continue;
        }

        string_t* msg = string_create_from("Interschimbare manuala: folositi '");
        string_append(msg, A);
        string_append(msg, " <-> ");
        string_append(msg, B);
        string_append(msg, "'");
        TSPoint p = ts_node_start_point(s0);
        emit(result, CHECK_WARNING, "W005", p.row + 1, p.column + 1, msg);

        string_destroy(T); free(A); string_destroy(A1); free(B);
        string_destroy(B1); free(T1);
        i += 2;  // skip the consumed triplet
    }

    // W009: citeste x immediately overwritten without reading x first
    for (uint32_t i = 0; i + 1 < stmts->count; i++) {
        TSNode s0 = stmts->nodes[i];
        TSNode s1 = stmts->nodes[i + 1];
        if (!parser_node_is_type(s0, NODE_READ))   continue;
        if (!parser_node_is_type(s1, NODE_ASSIGN)) continue;

        TSNode names = parser_child_by_field(s0, "names");
        if (ts_node_is_null(names)) continue;
        // Only the single-variable case for precision
        if (ts_node_named_child_count(names) != 1) continue;

        TSNode var_id = ts_node_named_child(names, 0);
        string_t* var_s = parser_node_text(parser, var_id);
        if (!var_s) continue;

        TSNode lhs_n = parser_child_by_field(s1, "name");
        TSNode rhs_n = parser_child_by_field(s1, "value");
        if (ts_node_is_null(lhs_n) || ts_node_is_null(rhs_n)) {
            string_destroy(var_s); continue;
        }
        string_t* lhs_s = parser_node_text(parser, lhs_n);
        if (!lhs_s || !string_equals(lhs_s, string_cstr(var_s))) {
            string_destroy(var_s); string_destroy(lhs_s); continue;
        }
        // x must NOT appear in the RHS expression
        if (!uses_identifier(rhs_n, parser, string_cstr(var_s))) {
            string_t* msg = string_create_from("Valoarea citita pentru '");
            string_append(msg, string_cstr(var_s));
            string_append(msg, "' este suprascris imediat fara a fi folosita");
            TSPoint p = ts_node_start_point(s0);
            emit(result, CHECK_WARNING, "W009", p.row + 1, p.column + 1, msg);
        }
        string_destroy(var_s);
        string_destroy(lhs_s);
    }

    // W008: dead code after an infinite loop
    for (uint32_t i = 0; i + 1 < stmts->count; i++) {
        if (is_infinite_loop(stmts->nodes[i], parser)) {
            TSPoint p = ts_node_start_point(stmts->nodes[i + 1]);
            string_t* msg = string_create_from(
                "Cod mort: instructiune inaccesibila dupa o bucla infinita");
            emit(result, CHECK_WARNING, "W008", p.row + 1, p.column + 1, msg);
            break;
        }
    }

    // Sequential constant propagation — catches "x <- 1; daca x = 1 atunci" patterns
    {
        const_env_t cenv = {0};
        for (uint32_t i = 0; i < stmts->count; i++) {
            TSNode s = stmts->nodes[i];
            const char* stype = ts_node_type(s);

            if (strcmp(stype, NODE_ASSIGN) == 0) {
                TSNode name_n = parser_child_by_field(s, "name");
                TSNode val_n  = parser_child_by_field(s, "value");
                if (!ts_node_is_null(name_n) && !ts_node_is_null(val_n)) {
                    string_t* ns = parser_node_text(parser, name_n);
                    if (ns) {
                        cval_t v = eval_expr(val_n, parser, &cenv);
                        if (v.type != CVAL_UNKNOWN) env_set(&cenv, string_cstr(ns), v);
                        else env_invalidate(&cenv, string_cstr(ns));
                        string_destroy(ns);
                    }
                }
            } else if (strcmp(stype, NODE_READ) == 0) {
                TSNode names = parser_child_by_field(s, "names");
                if (!ts_node_is_null(names)) {
                    uint32_t nc = ts_node_named_child_count(names);
                    for (uint32_t j = 0; j < nc; j++) {
                        string_t* ns = parser_node_text(parser,
                                            ts_node_named_child(names, j));
                        if (ns) { env_invalidate(&cenv, string_cstr(ns)); string_destroy(ns); }
                    }
                }
            } else if (strcmp(stype, NODE_IF)      == 0 ||
                       strcmp(stype, NODE_WHILE)   == 0 ||
                       strcmp(stype, NODE_DO_WHILE)== 0 ||
                       strcmp(stype, NODE_REPEAT)  == 0) {
                TSNode cond = parser_child_by_field(s, "condition");
                if (!ts_node_is_null(cond)) {
                    // Only emit if env-unaware eval gave UNKNOWN (avoid duplicate W003)
                    cval_t cv_plain = eval_expr(cond, parser, NULL);
                    if (cv_plain.type == CVAL_UNKNOWN) {
                        cval_t cv_env = eval_expr(cond, parser, &cenv);
                        if (cv_env.type == CVAL_BOOL)
                            check_constant_condition_with_val(s, cv_env, parser, result);
                    }
                }
                cenv.count = 0;  // conservative: clear after branching
            } else {
                // swap or nested for: invalidate everything touched
                cenv.count = 0;
            }
        }
    }
}

// ─── Infinite-loop predicate (used by W003 and W008) ─────────────────────────

static bool is_infinite_loop(TSNode n, parser_t* parser) {
    const char* type = ts_node_type(n);
    TSNode cond = parser_child_by_field(n, "condition");
    if (ts_node_is_null(cond)) return false;
    cval_t cv = eval_expr(cond, parser, NULL);
    if (cv.type != CVAL_BOOL) return false;
    // while / do-while: infinite when condition always true
    if (strcmp(type, NODE_WHILE) == 0 || strcmp(type, NODE_DO_WHILE) == 0)
        return cv.bval;
    // repeat-until: infinite when exit condition always false
    if (strcmp(type, NODE_REPEAT) == 0)
        return !cv.bval;
    return false;
}

// ─── W006: For loop control variable modified in body ─────────────────────────

static bool body_assigns_var(TSNode n, parser_t* parser, const char* var) {
    if (ts_node_is_null(n)) return false;
    if (parser_node_is_type(n, NODE_ASSIGN)) {
        TSNode name = parser_child_by_field(n, "name");
        if (!ts_node_is_null(name)) {
            string_t* s = parser_node_text(parser, name);
            bool match = s && string_equals(s, var);
            string_destroy(s);
            if (match) return true;
        }
    }
    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        if (body_assigns_var(ts_node_child(n, i), parser, var)) return true;
    return false;
}

static void check_for_loop(TSNode for_node, parser_t* parser, check_result_t* result) {
    TSNode var_node = parser_child_by_field(for_node, "var");
    if (ts_node_is_null(var_node)) return;
    string_t* var_s = parser_node_text(parser, var_node);
    if (!var_s) return;
    const char* var = string_cstr(var_s);

    uint32_t nc = ts_node_child_count(for_node);
    for (uint32_t i = 0; i < nc; i++) {
        TSNode child = ts_node_child(for_node, i);
        if (!ts_node_is_named(child) || !parser_node_is_type(child, NODE_STMT)) continue;
        if (body_assigns_var(child, parser, var)) {
            string_t* msg = string_create_from("Variabila de control '");
            string_append(msg, var);
            string_append(msg, "' este modificata in corpul buclei 'pentru'");
            TSPoint p = ts_node_start_point(for_node);
            emit(result, CHECK_WARNING, "W006", p.row + 1, p.column + 1, msg);
            break;
        }
    }
    string_destroy(var_s);
}

// ─── W007 / W008: Two-pass global variable usage analysis ─────────────────────

// Store name → "line:col" (first occurrence) in hashmap
static void record_loc(hashmap_t* map, const char* name, uint32_t line, uint32_t col) {
    string_t* key = string_create_from(name);
    if (!hashmap_has(map, key)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u:%u", line, col);
        string_t* val = string_create_from(buf);
        hashmap_set(map, key, val);
        string_destroy(val);
    }
    string_destroy(key);
}

// DFS: record all identifier appearances in a subtree as "read usages"
static void collect_reads(TSNode n, parser_t* parser, hashmap_t* uses) {
    if (ts_node_is_null(n)) return;
    if (parser_node_is_type(n, NODE_IDENTIFIER)) {
        string_t* s = parser_node_text(parser, n);
        if (s) {
            TSPoint p = ts_node_start_point(n);
            record_loc(uses, string_cstr(s), p.row + 1, p.column + 1);
            string_destroy(s);
        }
        return;
    }
    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        collect_reads(ts_node_child(n, i), parser, uses);
}

static void collect_defs_uses(TSNode n, parser_t* parser,
                               hashmap_t* defs, hashmap_t* uses) {
    if (ts_node_is_null(n)) return;
    const char* type = ts_node_type(n);

    if (strcmp(type, NODE_ASSIGN) == 0) {
        TSNode name = parser_child_by_field(n, "name");
        TSNode val  = parser_child_by_field(n, "value");
        if (!ts_node_is_null(name)) {
            string_t* s = parser_node_text(parser, name);
            if (s) {
                TSPoint p = ts_node_start_point(name);
                record_loc(defs, string_cstr(s), p.row + 1, p.column + 1);
                string_destroy(s);
            }
        }
        if (!ts_node_is_null(val)) collect_reads(val, parser, uses);
        return;
    }

    if (strcmp(type, NODE_READ) == 0) {
        TSNode names = parser_child_by_field(n, "names");
        if (!ts_node_is_null(names)) {
            uint32_t nc = ts_node_named_child_count(names);
            for (uint32_t i = 0; i < nc; i++) {
                TSNode id = ts_node_named_child(names, i);
                string_t* s = parser_node_text(parser, id);
                if (s) {
                    TSPoint p = ts_node_start_point(id);
                    record_loc(defs, string_cstr(s), p.row + 1, p.column + 1);
                    string_destroy(s);
                }
            }
        }
        return;
    }

    if (strcmp(type, NODE_WRITE) == 0) {
        TSNode vals = parser_child_by_field(n, "values");
        if (!ts_node_is_null(vals)) collect_reads(vals, parser, uses);
        return;
    }

    if (strcmp(type, NODE_SWAP) == 0) {
        TSNode left  = parser_child_by_field(n, "left");
        TSNode right = parser_child_by_field(n, "right");
        // Swap both reads and defines both identifiers
        for (int k = 0; k < 2; k++) {
            TSNode id = (k == 0) ? left : right;
            if (!ts_node_is_null(id)) {
                string_t* s = parser_node_text(parser, id);
                if (s) {
                    TSPoint p = ts_node_start_point(id);
                    record_loc(defs, string_cstr(s), p.row + 1, p.column + 1);
                    record_loc(uses, string_cstr(s), p.row + 1, p.column + 1);
                    string_destroy(s);
                }
            }
        }
        return;
    }

    if (strcmp(type, NODE_FOR) == 0) {
        TSNode var   = parser_child_by_field(n, "var");
        TSNode start = parser_child_by_field(n, "start");
        TSNode end   = parser_child_by_field(n, "end");
        TSNode step  = parser_child_by_field(n, "step");
        if (!ts_node_is_null(var)) {
            string_t* s = parser_node_text(parser, var);
            if (s) {
                TSPoint p = ts_node_start_point(var);
                record_loc(defs, string_cstr(s), p.row + 1, p.column + 1);
                string_destroy(s);
            }
        }
        if (!ts_node_is_null(start)) collect_reads(start, parser, uses);
        if (!ts_node_is_null(end))   collect_reads(end,   parser, uses);
        if (!ts_node_is_null(step))  collect_reads(step,  parser, uses);
        // Recurse into body stmts
        uint32_t nc = ts_node_child_count(n);
        for (uint32_t i = 0; i < nc; i++) {
            TSNode child = ts_node_child(n, i);
            if (ts_node_is_named(child) && parser_node_is_type(child, NODE_STMT))
                collect_defs_uses(child, parser, defs, uses);
        }
        return;
    }

    if (strcmp(type, NODE_IF)      == 0 || strcmp(type, NODE_WHILE)   == 0 ||
        strcmp(type, NODE_DO_WHILE)== 0 || strcmp(type, NODE_REPEAT)  == 0) {
        TSNode cond = parser_child_by_field(n, "condition");
        if (!ts_node_is_null(cond)) collect_reads(cond, parser, uses);
        uint32_t nc = ts_node_child_count(n);
        for (uint32_t i = 0; i < nc; i++) {
            TSNode child = ts_node_child(n, i);
            if (ts_node_is_named(child) && parser_node_is_type(child, NODE_STMT))
                collect_defs_uses(child, parser, defs, uses);
        }
        return;
    }

    // Default: recurse into all children
    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        collect_defs_uses(ts_node_child(n, i), parser, defs, uses);
}

typedef struct {
    check_result_t* result;
    hashmap_t*      other;
    const char*     code;
    const char*     msg_prefix;
    const char*     msg_suffix;
} usage_cb_ctx_t;

static void emit_if_missing(const string_t* key, const string_t* value, void* ud) {
    usage_cb_ctx_t* ctx = (usage_cb_ctx_t*)ud;
    if (hashmap_has(ctx->other, key)) return;
    const char* loc = string_cstr(value);
    uint32_t line = 0, col = 0;
    sscanf(loc, "%u:%u", &line, &col);
    string_t* msg = string_create_from(ctx->msg_prefix);
    string_append(msg, string_cstr(key));
    string_append(msg, ctx->msg_suffix);
    emit(ctx->result, CHECK_WARNING, ctx->code, line, col, msg);
}

static void check_usage(TSNode root, parser_t* parser, check_result_t* result) {
    hashmap_t* defs = hashmap_create(16);
    hashmap_t* uses = hashmap_create(16);

    collect_defs_uses(root, parser, defs, uses);

    // W007: defined/assigned but never used in any expression
    usage_cb_ctx_t ctx7 = {
        result, uses, "W007",
        "Variabila '", "' este definita dar niciodata folosita"
    };
    hashmap_foreach(defs, emit_if_missing, &ctx7);

    hashmap_destroy(defs);
    hashmap_destroy(uses);
}

// ─── W010: Nested for with shadowed loop variable ─────────────────────────────

#define MAX_FOR_DEPTH 32

static void check_nested_for(TSNode n, parser_t* parser, check_result_t* result,
                              char* for_vars[], int* depth) {
    if (ts_node_is_null(n)) return;

    if (parser_node_is_type(n, NODE_FOR)) {
        TSNode var_node = parser_child_by_field(n, "var");
        char* var_name  = NULL;
        if (!ts_node_is_null(var_node)) {
            string_t* s = parser_node_text(parser, var_node);
            if (s) { var_name = strdup(string_cstr(s)); string_destroy(s); }
        }

        if (var_name) {
            for (int d = 0; d < *depth; d++) {
                if (for_vars[d] && strcmp(for_vars[d], var_name) == 0) {
                    string_t* msg = string_create_from("Variabila de control '");
                    string_append(msg, var_name);
                    string_append(msg,
                        "' umbresте variabila buclei 'pentru' exterioare");
                    TSPoint p = ts_node_start_point(n);
                    emit(result, CHECK_WARNING, "W010", p.row + 1, p.column + 1, msg);
                    break;
                }
            }
            if (*depth < MAX_FOR_DEPTH) for_vars[(*depth)++] = var_name;
        }

        // Recurse into body stmt children only
        uint32_t nc = ts_node_child_count(n);
        for (uint32_t i = 0; i < nc; i++) {
            TSNode child = ts_node_child(n, i);
            if (ts_node_is_named(child))
                check_nested_for(child, parser, result, for_vars, depth);
        }

        if (var_name && *depth > 0) {
            (*depth)--;
            free(var_name);
        }
        return;
    }

    // Recurse into all named children
    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        check_nested_for(ts_node_child(n, i), parser, result, for_vars, depth);
}

// ─── W003: Constant condition in control flow ─────────────────────────────────

static void emit_dead_first_stmt(TSNode block, bool want_else,
                                 const char* msg_str, check_result_t* result) {
    bool in_else = false;
    uint32_t nc = ts_node_child_count(block);
    for (uint32_t i = 0; i < nc; i++) {
        TSNode child = ts_node_child(block, i);
        if (!ts_node_is_named(child) && strcmp(ts_node_type(child), "altfel") == 0) {
            in_else = true; continue;
        }
        if (!ts_node_is_named(child)) continue;
        if (!parser_node_is_type(child, NODE_STMT)) continue;
        if (in_else != want_else) continue;
        TSPoint p = ts_node_start_point(child);
        emit(result, CHECK_WARNING, "W008", p.row + 1, p.column + 1,
             string_create_from(msg_str));
        return;
    }
}

static void check_constant_condition_with_val(TSNode n, cval_t cv,
                                               parser_t* parser,
                                               check_result_t* result) {
    const char* type = ts_node_type(n);
    TSNode cond = parser_child_by_field(n, "condition");
    if (ts_node_is_null(cond)) return;

    bool val = cv.bval;
    string_t* ct = parser_node_text(parser, cond);
    const char* ctxt = ct ? string_cstr(ct) : "";
    TSPoint cp = ts_node_start_point(cond);

    if (strcmp(type, NODE_IF) == 0) {
        string_t* msg = string_create_from("Conditia este mereu ");
        string_append(msg, val ? "adevarata" : "falsa");
        string_append(msg, ": ");
        string_append(msg, ctxt);
        emit(result, CHECK_WARNING, "W003", cp.row + 1, cp.column + 1, msg);
        if (!val)
            emit_dead_first_stmt(n, false,
                "Cod mort: ramura 'daca' nu se executa niciodata (conditia este mereu falsa)",
                result);
        else
            emit_dead_first_stmt(n, true,
                "Cod mort: ramura 'altfel' nu se executa niciodata (conditia este mereu adevarata)",
                result);

    } else if (strcmp(type, NODE_WHILE) == 0) {
        string_t* msg = string_create_from(
            val ? "Bucla infinita: conditia 'cat timp' este mereu adevarata: "
                : "Conditia buclei este mereu falsa: corpul nu se va executa: ");
        string_append(msg, ctxt);
        emit(result, CHECK_WARNING, "W003", cp.row + 1, cp.column + 1, msg);
        if (!val)
            emit_dead_first_stmt(n, false,
                "Cod mort: corpul buclei 'cat timp' nu se executa niciodata",
                result);

    } else if (strcmp(type, NODE_DO_WHILE) == 0) {
        if (val) {
            string_t* msg = string_create_from(
                "Bucla infinita: conditia 'executa...cat timp' este mereu adevarata: ");
            string_append(msg, ctxt);
            emit(result, CHECK_WARNING, "W003", cp.row + 1, cp.column + 1, msg);
        }

    } else if (strcmp(type, NODE_REPEAT) == 0) {
        if (!val) {
            string_t* msg = string_create_from(
                "Bucla infinita: conditia de iesire 'repeta' este mereu falsa: ");
            string_append(msg, ctxt);
            emit(result, CHECK_WARNING, "W003", cp.row + 1, cp.column + 1, msg);
        }
    }

    string_destroy(ct);
}

static void check_constant_condition(TSNode n, parser_t* parser,
                                      check_result_t* result) {
    TSNode cond = parser_child_by_field(n, "condition");
    if (ts_node_is_null(cond)) return;
    cval_t cv = eval_expr(cond, parser, NULL);
    if (cv.type != CVAL_BOOL) return;
    check_constant_condition_with_val(n, cv, parser, result);
}

// ─── W011: Boolean expression simplification hints ────────────────────────────

static void check_bool_simplification(TSNode n, parser_t* parser,
                                       check_result_t* result) {
    const char* type = ts_node_type(n);

    // x SI x  or  x SAU x
    if (strcmp(type, NODE_AND_EXPR) == 0 || strcmp(type, NODE_OR_EXPR) == 0) {
        // Skip if already evaluates to constant (W003 handles it)
        cval_t cv = eval_expr(n, parser, NULL);
        if (cv.type == CVAL_BOOL) return;

        TSNode left  = parser_child_by_field(n, "left");
        TSNode right = parser_child_by_field(n, "right");
        string_t* lt = parser_node_text(parser, left);
        string_t* rt = parser_node_text(parser, right);
        if (lt && rt && string_equals_string(lt, rt)) {
            bool is_and = strcmp(type, NODE_AND_EXPR) == 0;
            string_t* msg = string_create_from("Expresie redundanta: '");
            string_append(msg, string_cstr(lt));
            string_append(msg, is_and ? " SI " : " SAU ");
            string_append(msg, string_cstr(rt));
            string_append(msg, "' poate fi simplificata in '");
            string_append(msg, string_cstr(lt));
            string_append(msg, "'");
            TSPoint p = ts_node_start_point(n);
            emit(result, CHECK_INFO, "W011", p.row + 1, p.column + 1, msg);
        }
        string_destroy(lt);
        string_destroy(rt);
    }

    // NOT NOT x
    if (strcmp(type, NODE_NOT_EXPR) == 0) {
        TSNode operand = parser_child_by_field(n, "operand");
        TSNode inner   = unwrap_expr(operand);
        if (parser_node_is_type(inner, NODE_NOT_EXPR)) {
            TSNode inner_op   = parser_child_by_field(inner, "operand");
            string_t* op_text = parser_node_text(parser, inner_op);
            string_t* msg = string_create_from("Negatie dubla: 'NOT NOT ");
            if (op_text) string_append(msg, string_cstr(op_text));
            string_append(msg, "' poate fi simplificata in '");
            if (op_text) string_append(msg, string_cstr(op_text));
            string_append(msg, "'");
            TSPoint p = ts_node_start_point(n);
            emit(result, CHECK_INFO, "W011", p.row + 1, p.column + 1, msg);
            string_destroy(op_text);
        }
    }
}

// ─── DFS walk: apply per-node and per-block checks ───────────────────────────

static void check_walk(TSNode n, parser_t* parser, check_result_t* result) {
    if (ts_node_is_null(n)) return;

    const char* type = ts_node_type(n);

    // Per-node checks (W001, W002, W004)
    check_node(n, parser, result);

    // W003: constant condition + W008: dead branches
    if (strcmp(type, NODE_IF)      == 0 || strcmp(type, NODE_WHILE)   == 0 ||
        strcmp(type, NODE_DO_WHILE)== 0 || strcmp(type, NODE_REPEAT)  == 0)
        check_constant_condition(n, parser, result);

    // W011: boolean simplification hints
    if (strcmp(type, NODE_AND_EXPR) == 0 || strcmp(type, NODE_OR_EXPR) == 0 ||
        strcmp(type, NODE_NOT_EXPR) == 0)
        check_bool_simplification(n, parser, result);

    // Per-block: W005, W008 (dead after loop), W009
    bool is_block = strcmp(type, NODE_PROGRAM) == 0 ||
                    strcmp(type, NODE_IF)       == 0 ||
                    strcmp(type, NODE_FOR)      == 0 ||
                    strcmp(type, NODE_WHILE)    == 0 ||
                    strcmp(type, NODE_DO_WHILE) == 0 ||
                    strcmp(type, NODE_REPEAT)   == 0;
    if (is_block) {
        stmt_list_t stmts = {0};
        collect_stmts(n, &stmts);
        check_block_stmts(&stmts, parser, result);
        sl_free(&stmts);
    }

    // W006: for loop var modified in body
    if (strcmp(type, NODE_FOR) == 0)
        check_for_loop(n, parser, result);

    // Recurse
    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        check_walk(ts_node_child(n, i), parser, result);
}

// ─── E001: Syntax errors ──────────────────────────────────────────────────────

static void collect_syntax_errors(TSNode n, const char* source,
                                   check_result_t* result) {
    if (ts_node_is_null(n)) return;

    if (ts_node_is_missing(n)) {
        TSPoint p = ts_node_start_point(n);
        string_t* msg = string_create_from("Lipseste: ");
        string_append(msg, translate_node_type(ts_node_type(n)));
        emit(result, CHECK_ERROR, "E001", p.row + 1, p.column + 1, msg);
        return;
    }

    if (strcmp(ts_node_type(n), "ERROR") == 0) {
        error_info_t info = {0};
        find_first_error(n, source, &info);
        TSPoint p = info.found ? info.point : ts_node_start_point(n);

        string_t* fake_source = string_create_from(source);
        string_t* msg = info.found
            ? build_error_message(fake_source, &info)
            : string_create_from("Eroare de sintaxa: verificati structura blocurilor");
        string_destroy(fake_source);

        // build_error_message includes context lines — strip them to just the summary
        const char* raw = string_cstr(msg);
        const char* nl = strchr(raw, '\n');
        string_t* short_msg = nl
            ? string_create_from_buf(raw, (size_t)(nl - raw))
            : string_create_from(raw);
        string_destroy(msg);

        emit(result, CHECK_ERROR, "E001", p.row + 1, p.column + 1, short_msg);

        // Recurse to catch MISSING nodes inside the error
        uint32_t nc = ts_node_child_count(n);
        for (uint32_t i = 0; i < nc; i++)
            collect_syntax_errors(ts_node_child(n, i), source, result);
        return;
    }

    uint32_t nc = ts_node_child_count(n);
    for (uint32_t i = 0; i < nc; i++)
        collect_syntax_errors(ts_node_child(n, i), source, result);
}

// ─── Public API ───────────────────────────────────────────────────────────────

check_result_t* check_analyze(parser_t* parser) {
    check_result_t* result = calloc(1, sizeof(check_result_t));
    if (!result) return NULL;

    TSNode root = parser_root(parser);
    if (ts_node_is_null(root)) return result;

    // E001: syntax errors — if any exist, skip semantic checks to avoid noise
    const string_t* src = parser_source(parser);
    if (src) {
        collect_syntax_errors(root, string_cstr(src), result);
        if (result->count > 0) return result;
    }

    // W001-W006, W009: DFS walk
    check_walk(root, parser, result);

    // W007: two-pass global usage analysis (defined but never used)
    check_usage(root, parser, result);

    // W010: nested for with shadowed loop variable
    char* for_vars[MAX_FOR_DEPTH] = {0};
    int depth = 0;
    check_nested_for(root, parser, result, for_vars, &depth);

    return result;
}
