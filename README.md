# Pseudo++ - Romanian Pseudocode Interpreter

A high-performance interpreter for Romanian educational pseudocode, written in C with tree-sitter parsing.

## Requirements

### Build Dependencies
- **GCC** 13+ (with C23 support) or Clang 16+
- **tree-sitter** library (`libtree-sitter`)
- **Make**

### WASM Build (optional)
- **Emscripten** SDK (for WebAssembly builds)

### Installing Dependencies

**Arch Linux:**
```bash
sudo pacman -S gcc make tree-sitter
# For WASM: install emscripten from AUR
```

**Ubuntu/Debian:**
```bash
sudo apt install gcc make libtree-sitter-dev
# For WASM: follow https://emscripten.org/docs/getting_started/downloads.html
```

## Building

```bash
# Debug build (with AddressSanitizer)
make

# Release build (optimized)
make release

# WASM build (requires Emscripten)
make wasm

# Run tests
make test

# Run integration tests
bash ./scripts/run_integration_tests.sh

# Clean build artifacts
make clean
```

## Usage

### Command Line
```bash
# Run a pseudocode file
./build/release/pseudo run program.pseudo

# Format (normalize symbols)
./build/release/pseudo format program.pseudo

# Static analysis (linter)
./build/release/pseudo check program.pseudo

# Parse and show syntax tree
./build/release/pseudo parse program.pseudo

# Transpile to C / C++ / Pascal
./build/release/pseudo transpile c program.pseudo
./build/release/pseudo transpile cpp program.pseudo
./build/release/pseudo transpile pascal program.pseudo

# Convert a loop to an equivalent form
# line: 0-indexed line of the loop keyword
# target: for | while | do_while | repeat
./build/release/pseudo equivalence program.pseudo 3 while
```

### Web Editor
```bash
# Build WASM first
make wasm

# Serve web directory
python -m http.server --directory web

# Open in browser
# http://localhost:8000
```

## Language Features

### Variables and Assignment
```
x <- 10
nume <- "Ana"
```

### Arithmetic Operations
```
suma <- a + b
diferenta <- a - b
produs <- a * b
cat <- a / b
rest <- a % b
```

### Mathematical Functions
```
rad <- √16          # Square root
intreg <- [3.14]    # Floor function
```

### Input/Output
```
scrie "Mesaj"       # Output
scrie a, b, c       # Multiple values
citeste x           # Read single value
citeste a, b        # Read multiple values
```

### Conditionals
```
daca conditie atunci
    # statements
altfel
    # statements
sf
```

### Loops
```
# For loop
pentru i <- 1, 10 executa
    scrie i
sf

# For loop with step
pentru i <- 10, 1, -1 executa
    scrie i
sf

# While loop
cat timp conditie executa
    # statements
sf

# Repeat-until loop
repeta
    # statements
pana cand conditie

# Do-while loop
executa
    # statements
cat timp conditie
```

### Logical Operators
```
daca a > 0 si b > 0 atunci    # AND
daca a > 0 sau b > 0 atunci   # OR
daca not conditie atunci      # NOT
```

### Swap Operation
```
a <-> b    # Swap values of a and b
```

## Static Analysis

The `check` command performs semantic analysis and reports:

| Code | Description |
|------|-------------|
| E001 | Syntax error |
| W001 | Division or modulo by zero |
| W002 | Self-assignment (`x <- x`) |
| W003 | Condition that is always true or always false |
| W004 | Empty block |
| W005 | Manual swap via temp variable (use `a <-> b` instead) |
| W006 | For-loop variable modified inside the loop body |
| W007 | Variable assigned but never read |
| W008 | Variable used before assignment |
| W009 | `citeste x` immediately overwritten without use |
| W010 | Nested for-loops sharing the same variable |

Exit code 0 = no issues, 1 = warnings or errors found.
