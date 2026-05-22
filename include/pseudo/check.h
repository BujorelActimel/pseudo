#ifndef PSEUDO_CHECK_H
#define PSEUDO_CHECK_H

#include "pseudo/parser.h"
#include "pseudo/string.h"
#include <stdint.h>
#include <stddef.h>

typedef enum { CHECK_ERROR, CHECK_WARNING, CHECK_INFO } check_severity_t;

typedef struct {
    check_severity_t severity;
    const char*  code;      // "W001" etc. — static literal, not owned
    uint32_t     line;      // 1-indexed
    uint32_t     column;    // 1-indexed
    string_t*    message;   // owned
} check_diag_t;

typedef struct {
    check_diag_t* items;
    size_t        count, cap;
} check_result_t;

check_result_t* check_analyze(parser_t* parser);
void            check_result_free(check_result_t* result);

#endif // PSEUDO_CHECK_H
