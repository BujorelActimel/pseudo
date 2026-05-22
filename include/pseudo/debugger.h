#ifndef PSEUDO_DEBUGGER_H
#define PSEUDO_DEBUGGER_H

#include "pseudo/runtime.h"
#include "pseudo/string.h"
#include <stddef.h>

// Get variables JSON string (caller must free with string_destroy)
string_t* runtime_get_variables_json(runtime_t* rt);

#endif // PSEUDO_DEBUGGER_H
