#include "pseudo/check.h"
#include "pseudo/parser.h"
#include "pseudo/formatter.h"
#include "pseudo/string.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

#define TEST(name) static void test_##name(void)
#define RUN_TEST(name) do { \
    printf("Running test_%s...", #name); \
    test_##name(); \
    printf(" PASSED\n"); \
} while(0)

// ─── Test helpers ─────────────────────────────────────────────────────────────

static check_result_t* run_check(const char* source) {
    string_t* src = string_create_from(source);
    string_t* formatted = format_source(src);
    string_destroy(src);

    parser_t* parser = parser_create();
    parser_parse(parser, formatted);
    string_destroy(formatted);

    check_result_t* result = check_analyze(parser);
    parser_destroy(parser);
    return result;
}

static bool has_warning(const check_result_t* r, const char* code) {
    for (size_t i = 0; i < r->count; i++)
        if (strcmp(r->items[i].code, code) == 0) return true;
    return false;
}

static void assert_has(check_result_t* r, const char* code) {
    if (!has_warning(r, code)) {
        printf("\n  Expected warning %s but none found (got %zu warnings)\n",
               code, r->count);
        for (size_t i = 0; i < r->count; i++)
            printf("    %s: %s\n", r->items[i].code, string_cstr(r->items[i].message));
        fflush(stdout);
        check_result_free(r);
        assert(0);
    }
    check_result_free(r);
}

static void assert_none(check_result_t* r) {
    if (r->count != 0) {
        printf("\n  Expected no warnings but got %zu:\n", r->count);
        for (size_t i = 0; i < r->count; i++)
            printf("    %s (line %u): %s\n",
                   r->items[i].code, r->items[i].line,
                   string_cstr(r->items[i].message));
        check_result_free(r);
        assert(0);
    }
    check_result_free(r);
}

// ─── W001: Division / modulo by zero literal ──────────────────────────────────

TEST(w001_division_by_zero) {
    assert_has(run_check("x <- a / 0"), "W001");
}

TEST(w001_modulo_by_zero) {
    assert_has(run_check("x <- a % 0"), "W001");
}

TEST(w001_division_by_var_clean) {
    // Division by a non-zero variable: no warning
    check_result_t* r = run_check("x <- a / b");
    assert(!has_warning(r, "W001"));
    check_result_free(r);
}

TEST(w001_division_by_nonzero_clean) {
    check_result_t* r = run_check("x <- a / 2");
    assert(!has_warning(r, "W001"));
    check_result_free(r);
}

// ─── W002: Self-assignment ─────────────────────────────────────────────────────

TEST(w002_self_assign) {
    assert_has(run_check("x <- x"), "W002");
}

TEST(w002_normal_assign_clean) {
    check_result_t* r = run_check("x <- y");
    assert(!has_warning(r, "W002"));
    check_result_free(r);
}

// ─── W003: Constant condition (expression folding) ────────────────────────────

TEST(w003_equal_self) {
    assert_has(run_check(
        "daca x = x atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_notequal_self) {
    assert_has(run_check(
        "daca x != x atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_different_vars_clean) {
    check_result_t* r = run_check(
        "daca x = y atunci\n"
        "scrie 1\n"
        "sf");
    assert(!has_warning(r, "W003"));
    check_result_free(r);
}

TEST(w003_numeric_always_true) {
    assert_has(run_check(
        "daca 3 > 2 atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_numeric_always_false) {
    assert_has(run_check(
        "daca 1 > 2 atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_arithmetic_fold) {
    assert_has(run_check(
        "daca 2 + 3 = 5 atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_while_infinite) {
    assert_has(run_check(
        "cat timp 1 = 1 executa\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_while_never) {
    assert_has(run_check(
        "cat timp 1 > 2 executa\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_complement_and) {
    // x SI NOT x → always false
    assert_has(run_check(
        "daca x SI NOT x atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

TEST(w003_complement_or) {
    // x SAU NOT x → always true
    assert_has(run_check(
        "daca x SAU NOT x atunci\n"
        "scrie 1\n"
        "sf"), "W003");
}

// ─── W008: Dead code ──────────────────────────────────────────────────────────

TEST(w008_dead_then_branch) {
    assert_has(run_check(
        "daca 1 > 2 atunci\n"
        "scrie 1\n"
        "sf"), "W008");
}

TEST(w008_dead_else_branch) {
    assert_has(run_check(
        "daca 1 < 2 atunci\n"
        "scrie 1\n"
        "altfel\n"
        "scrie 2\n"
        "sf"), "W008");
}

TEST(w008_dead_while_body) {
    assert_has(run_check(
        "cat timp 1 > 2 executa\n"
        "scrie 1\n"
        "sf"), "W008");
}

TEST(w008_dead_after_infinite_loop) {
    assert_has(run_check(
        "cat timp 1 = 1 executa\n"
        "scrie 1\n"
        "sf\n"
        "scrie 2"), "W008");
}

TEST(w008_live_branch_clean) {
    check_result_t* r = run_check(
        "daca x > 0 atunci\n"
        "scrie x\n"
        "sf");
    assert(!has_warning(r, "W008"));
    check_result_free(r);
}

// ─── W011: Boolean simplification ─────────────────────────────────────────────

TEST(w011_x_si_x) {
    assert_has(run_check(
        "daca x SI x atunci\n"
        "scrie 1\n"
        "sf"), "W011");
}

TEST(w011_x_sau_x) {
    assert_has(run_check(
        "daca x SAU x atunci\n"
        "scrie 1\n"
        "sf"), "W011");
}

TEST(w011_not_not_x) {
    assert_has(run_check(
        "daca NOT NOT x atunci\n"
        "scrie 1\n"
        "sf"), "W011");
}

TEST(w011_different_clean) {
    check_result_t* r = run_check(
        "daca x SI y atunci\n"
        "scrie 1\n"
        "sf");
    assert(!has_warning(r, "W011"));
    check_result_free(r);
}

// ─── W004: Empty block body ────────────────────────────────────────────────────

TEST(w004_empty_if) {
    assert_has(run_check(
        "daca x > 0 atunci\n"
        "sf"), "W004");
}

TEST(w004_empty_for) {
    assert_has(run_check(
        "pentru i <- 1, 10 executa\n"
        "sf"), "W004");
}

TEST(w004_nonempty_if_clean) {
    check_result_t* r = run_check(
        "daca x > 0 atunci\n"
        "scrie x\n"
        "sf");
    assert(!has_warning(r, "W004"));
    check_result_free(r);
}

// ─── W005: Manual swap via temp variable ──────────────────────────────────────

TEST(w005_swap_pattern) {
    assert_has(run_check(
        "t <- a\n"
        "a <- b\n"
        "b <- t"), "W005");
}

TEST(w005_no_swap_different_ops_clean) {
    check_result_t* r = run_check(
        "t <- a\n"
        "a <- b\n"
        "c <- t");  // Third line assigns to c, not b → not a swap
    assert(!has_warning(r, "W005"));
    check_result_free(r);
}

// ─── W006: For loop var modified in body ──────────────────────────────────────

TEST(w006_for_var_modified) {
    assert_has(run_check(
        "pentru i <- 1, 10 executa\n"
        "i <- 5\n"
        "sf"), "W006");
}

TEST(w006_for_body_uses_var_read_only_clean) {
    check_result_t* r = run_check(
        "pentru i <- 1, 10 executa\n"
        "scrie i\n"
        "sf");
    assert(!has_warning(r, "W006"));
    check_result_free(r);
}

// ─── W007: Unused variable ────────────────────────────────────────────────────

TEST(w007_unused_variable) {
    // x is assigned but never used in any expression
    assert_has(run_check(
        "x <- 5\n"
        "scrie 1"), "W007");
}

TEST(w007_used_variable_clean) {
    check_result_t* r = run_check(
        "x <- 5\n"
        "scrie x");
    assert(!has_warning(r, "W007"));
    check_result_free(r);
}

// ─── W009: Read immediately overwritten ───────────────────────────────────────

TEST(w009_read_overwritten) {
    assert_has(run_check(
        "citeste x\n"
        "x <- 5"), "W009");
}

TEST(w009_read_used_then_reassigned_clean) {
    check_result_t* r = run_check(
        "citeste x\n"
        "x <- x + 1");  // x is used in the RHS → not immediately wasted
    assert(!has_warning(r, "W009"));
    check_result_free(r);
}

// ─── W010: Shadowed for-loop variable ─────────────────────────────────────────

TEST(w010_nested_for_same_var) {
    assert_has(run_check(
        "pentru i <- 1, 10 executa\n"
        "    pentru i <- 1, 5 executa\n"
        "        scrie i\n"
        "    sf\n"
        "sf"), "W010");
}

TEST(w010_nested_for_different_vars_clean) {
    check_result_t* r = run_check(
        "pentru i <- 1, 10 executa\n"
        "    pentru j <- 1, 5 executa\n"
        "        scrie j\n"
        "    sf\n"
        "sf");
    assert(!has_warning(r, "W010"));
    check_result_free(r);
}

// ─── W003: Constant propagation ───────────────────────────────────────────────

TEST(w003_const_prop_assign_then_if) {
    // x <- 1; daca x = 1 atunci → condition always true via propagation
    assert_has(run_check(
        "x <- 1\n"
        "daca x = 1 atunci\n"
        "scrie x\n"
        "sf"), "W003");
}

TEST(w003_const_prop_reassigned_false) {
    // x <- 1; x <- 2; daca x = 1 → always false
    assert_has(run_check(
        "x <- 1\n"
        "x <- 2\n"
        "daca x = 1 atunci\n"
        "scrie x\n"
        "sf"), "W003");
}

TEST(w003_const_prop_read_invalidates_clean) {
    // citeste x invalidates env → no warning
    check_result_t* r = run_check(
        "citeste x\n"
        "daca x = 1 atunci\n"
        "scrie x\n"
        "sf");
    assert(!has_warning(r, "W003"));
    check_result_free(r);
}

TEST(w003_const_prop_arithmetic_chain) {
    // x <- 5; y <- x + 3; daca y = 8 → always true
    assert_has(run_check(
        "x <- 5\n"
        "y <- x + 3\n"
        "daca y = 8 atunci\n"
        "scrie y\n"
        "sf"), "W003");
}

// ─── Main ─────────────────────────────────────────────────────────────────────

int main(void) {
    printf("Running check tests...\n\n");

    RUN_TEST(w001_division_by_zero);
    RUN_TEST(w001_modulo_by_zero);
    RUN_TEST(w001_division_by_var_clean);
    RUN_TEST(w001_division_by_nonzero_clean);

    RUN_TEST(w002_self_assign);
    RUN_TEST(w002_normal_assign_clean);

    RUN_TEST(w003_equal_self);
    RUN_TEST(w003_notequal_self);
    RUN_TEST(w003_different_vars_clean);
    RUN_TEST(w003_numeric_always_true);
    RUN_TEST(w003_numeric_always_false);
    RUN_TEST(w003_arithmetic_fold);
    RUN_TEST(w003_while_infinite);
    RUN_TEST(w003_while_never);
    RUN_TEST(w003_complement_and);
    RUN_TEST(w003_complement_or);

    RUN_TEST(w008_dead_then_branch);
    RUN_TEST(w008_dead_else_branch);
    RUN_TEST(w008_dead_while_body);
    RUN_TEST(w008_dead_after_infinite_loop);
    RUN_TEST(w008_live_branch_clean);

    RUN_TEST(w011_x_si_x);
    RUN_TEST(w011_x_sau_x);
    RUN_TEST(w011_not_not_x);
    RUN_TEST(w011_different_clean);

    RUN_TEST(w004_empty_if);
    RUN_TEST(w004_empty_for);
    RUN_TEST(w004_nonempty_if_clean);

    RUN_TEST(w005_swap_pattern);
    RUN_TEST(w005_no_swap_different_ops_clean);

    RUN_TEST(w006_for_var_modified);
    RUN_TEST(w006_for_body_uses_var_read_only_clean);

    RUN_TEST(w007_unused_variable);
    RUN_TEST(w007_used_variable_clean);

    RUN_TEST(w009_read_overwritten);
    RUN_TEST(w009_read_used_then_reassigned_clean);

    RUN_TEST(w010_nested_for_same_var);
    RUN_TEST(w010_nested_for_different_vars_clean);

    RUN_TEST(w003_const_prop_assign_then_if);
    RUN_TEST(w003_const_prop_reassigned_false);
    RUN_TEST(w003_const_prop_read_invalidates_clean);
    RUN_TEST(w003_const_prop_arithmetic_chain);

    printf("\nAll check tests passed!\n");
    return 0;
}
