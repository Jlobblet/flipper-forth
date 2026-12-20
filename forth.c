#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WORD_NAME_MAX 16
#define DICT_SIZE 268435456
#define DSTACK_SIZE 256
#define RSTACK_SIZE 256
#define FSTACK_SIZE 32
#define STRING_PAD_SIZE 1024
#define FILE_PAD_SIZE FOPEN_MAX

const char prelude[] = {
#embed "prelude.f"
};

// Types
// -----

// We use uintptr_t as cell type because it means that we can store both
// pointers and integers in the same size, which is very convenient
typedef uintptr_t cell;

// Forth uses all-zeroes as false and all-ones as true
#define F_FALSE ((cell)0)
#define F_TRUE ((cell)(-1))
// Forth bool - convert a C-like bool to a Forth-like one
#define FBOOL(val) ((val) ? F_TRUE : F_FALSE)
#define INV_FBOOL(val) ((val) ? F_FALSE : F_TRUE)

// Signed cells are needed for some binary operations (subtraction, comparisons)
typedef intptr_t scell;

// code_t is used for storing pointers to code rather than a raw void *
typedef void *code_t;

// Type to use for the floating-point stack and operands
#ifdef DOUBLE_AS_REAL
typedef double real;
#define PRIREAL ".16g"
#else
typedef float real;
#define PRIREAL ".7g"
#endif

// Used by the outer interpreter to decide what to do
typedef enum state {
    INTERPRET = 0,
    COMPILE = 1
} state_t;

cell state = INTERPRET;

// The current base
static cell base = 10;

// A word is an entry in the dictionary that can be executed
typedef struct word {
    // Link to the previous word. For the last word, this will be nullptr.
    struct word *link;
    // Flags are as follows:
    // Offset | Name      | Meaning
    //      0 | Immediate | Run this word as soon as encountered, even in compile mode
    //      1 | Hidden    | Hide this word from find
    //      2 | Inline    | During compilation, inline this word's body to the caller
    uint8_t flags;
    // Length of the name. NB NAME_MAX may be less than UINT8_MAX
    uint8_t length;
    // The name. Not necessarily 0-terminated; use length instead.
    char name[WORD_NAME_MAX];
    // Address of (machine) code to run for code words, or e.g. DOCOL for colon words
    code_t code;
    // Address of code to run if this word has been patched by DOES>
    code_t does_code;
    // If present, addresses for the body of the word
    cell body[];
} word_t;

#define GET_FLAG(name, offset)\
    static cell\
    name(word_t *w) {\
        return FBOOL(0 != (w->flags & 1 << offset));\
    }

#define SET_FLAG(name, offset)\
    static void\
    name(word_t *w) {\
        w->flags |= 1 << offset;\
    }

#define CLEAR_FLAG(name, offset)\
    static void\
    name(word_t *w) {\
        w->flags &= ~(1 << offset);\
    }

#define FLAGS(get_name, set_name, clear_name, offset)\
    GET_FLAG(get_name, offset)\
    SET_FLAG(set_name, offset)\
    CLEAR_FLAG(clear_name, offset)

FLAGS(w_is_immediate, w_set_immediate, w_clear_immediate, 0)
FLAGS(w_is_hidden, w_set_hidden, w_clear_hidden, 1)
FLAGS(w_is_inline, w_set_inline, w_clear_inline, 2)

// Globals and stack operations
// ----------------------------

// The dictionary is initially all zeroed out and grows start-to-end in contiguous memory.
// Here always points to the next free byte to write to. latest points to the most recent word
// added to the dictionary.

alignas(cell) uint8_t dictionary[DICT_SIZE] = {0};
uint8_t *here = dictionary;
word_t *latest = nullptr;

// dstack is the data stack and rstack is the return stack. Similarly to here, their respective
// pointers point to the next free place on the stack to be written to.

cell dstack[DSTACK_SIZE];
cell rstack[RSTACK_SIZE];
real fstack[FSTACK_SIZE];
cell *dsp = dstack;
cell *rsp = rstack;
real *fsp = fstack;


// The string pad is used for storing strings that are currently in use
char string_pad_buf[STRING_PAD_SIZE];
char *string_pad = string_pad_buf;

cell
string_pad_write(char *s, size_t n) {
    // If we would go past the end of the string pad, reset to the beginning
    if (string_pad + n > string_pad_buf + STRING_PAD_SIZE)
        string_pad = string_pad_buf;

    const cell r = (cell)string_pad;
    memcpy(string_pad, s, n);
    string_pad += n;
    return r;
}

void
string_pad_reserve(size_t n) {
    // If the current position + n exceeds the pad, reset
    if (string_pad + n > string_pad_buf + STRING_PAD_SIZE)
        string_pad = string_pad_buf;
}

// The file pad is used for storing open file handles

typedef enum fam {
    FAM_READ = 1,
    FAM_WRITE = 2,
    FAM_BIN = 4,
} fam_t;

#define N_FAMS (1 + (FAM_READ | FAM_WRITE | FAM_BIN))
static const char *
open_fams[N_FAMS] = {
    [FAM_READ] = "r",
    [FAM_WRITE] = "r+",
    [FAM_READ | FAM_WRITE] = "r+",
    [FAM_READ | FAM_BIN] = "rb",
    [FAM_WRITE | FAM_BIN] = "r+b",
    [FAM_READ | FAM_WRITE | FAM_BIN] = "r+b",
};

static const char *
create_fams[N_FAMS] = {
    [FAM_WRITE] = "w",
    [FAM_READ | FAM_WRITE] = "w+",
    [FAM_WRITE | FAM_BIN] = "wb",
    [FAM_READ | FAM_WRITE | FAM_BIN] = "w+b",
};

typedef enum file_owner {
    FO_FREE = 0,
    FO_USER = 1,
    FO_INPUT = 2,
    FO_PINNED = 3,
} file_owner_t;

typedef struct file {
    FILE *file;
    cell generation;
    file_owner_t owner;
} file_t;

file_t file_pad[FILE_PAD_SIZE];

// File pad indexes alone would not be aware of when the file
// they refer to has been closed. For this reason, we package
// them into handles, which contain the generation number and
// the index, so that the reader can check that the file to
// be used is still valid.
//
// The handle consists of an index (lower byte) and generation
// number (all higher bits).
typedef cell file_pad_handle;
#define FILE_PAD_HANDLE_LSHIFT_BITS (8)
#define FILE_PAD_HANDLE_GENERATION_BITS (sizeof(file_pad_handle) * CHAR_BIT - FILE_PAD_HANDLE_LSHIFT_BITS)
#define FILE_PAD_GENERATION_MAX ((cell)1 << FILE_PAD_HANDLE_GENERATION_BITS)
#define FILE_PAD_HANDLE_LOWER_MASK (((cell)1 << FILE_PAD_HANDLE_LSHIFT_BITS) - 1)
#define FILE_PAD_NO_HANDLE (0)
static_assert(FILE_PAD_SIZE <= FILE_PAD_HANDLE_LOWER_MASK, "FILE_PAD_SIZE is too large");

static file_pad_handle
stdin_handle;

static int
errno_io_fallback(int eno) {
    if (eno == 0) return EIO;
    return eno;
}

static file_pad_handle
file_pad_index_to_handle(size_t k) {
    assert(k < FILE_PAD_SIZE);
    return (file_pad[k].generation << FILE_PAD_HANDLE_LSHIFT_BITS)
        | (k & FILE_PAD_HANDLE_LOWER_MASK);
}

static file_t *
file_pad_get(file_pad_handle handle) {
    size_t k = handle & FILE_PAD_HANDLE_LOWER_MASK;
    if (k >= FILE_PAD_SIZE) return nullptr;

    cell generation = handle >> FILE_PAD_HANDLE_LSHIFT_BITS;
    if (file_pad[k].generation != generation) return nullptr;

    if (file_pad[k].owner == FO_FREE) return nullptr;

    return &file_pad[k];
}

static size_t
file_pad_free_slot() {
    for (size_t i = 0; i < FILE_PAD_SIZE; i++) {
        if (file_pad[i].owner == FO_FREE) return i;
    }
    return FILE_PAD_SIZE;
}

static cell
file_pad_open(const char * restrict fn, const char * restrict mode, file_owner_t owner, file_pad_handle *handle) {
    size_t k = file_pad_free_slot();
    *handle = FILE_PAD_NO_HANDLE;
    if (k == FILE_PAD_SIZE) return EMFILE;

    errno = 0;
    FILE *file = fopen(fn, mode);
    if (file == nullptr) return errno_io_fallback(errno);

    file_t *slot = &file_pad[k];
    slot->owner = owner;
    slot->file = file;

    *handle = file_pad_index_to_handle(k);
    return 0;
}

static cell
forth_open_file(const char *addr, cell u, cell fam, file_owner_t owner, file_pad_handle *handle) {
    *handle = FILE_PAD_NO_HANDLE;
    if (u >= FILENAME_MAX) return ENAMETOOLONG;
    if (fam >= N_FAMS) return EINVAL;

    const char *mode = open_fams[fam];
    if (mode == nullptr) return EINVAL;

    char filename[FILENAME_MAX];
    memcpy(filename, addr, u);
    filename[u] = '\0';
    return file_pad_open(filename, mode, owner, handle);
}

static cell
file_pad_close(const file_pad_handle handle, file_owner_t accepted_owner) {
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;
    if (slot->owner != accepted_owner) return EPERM;

    errno = 0;
    cell ior = fclose(slot->file) ? errno_io_fallback(errno) : 0;

    slot->file = nullptr;
    slot->generation++;
    if (slot->generation == FILE_PAD_GENERATION_MAX) slot->generation = 1;
    slot->owner = FO_FREE;
    return ior;
}

static cell
file_pad_read_file(char *dest, cell count, file_pad_handle handle, cell *n_read) {
    *n_read = 0;
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;

    clearerr(slot->file);
    errno = 0;
    *n_read = fread(dest, 1, count, slot->file);
    if (ferror(slot->file)) return errno_io_fallback(errno);
    return 0;
}

static cell
file_pad_read_line(char *dest, cell count, file_pad_handle handle, cell *success_flag, size_t *n_read) {
    *n_read = 0;
    *success_flag = F_FALSE;
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;

    clearerr(slot->file);
    bool saw_newline = false;
    while (*n_read < count) {
        errno = 0;
        int i = getc(slot->file);
        if (i == EOF) {
            // getc returns EOF for errors as well as end of file
            if (ferror(slot->file)) return errno_io_fallback(errno);
            // EOF is only a failure if nothing was read
            if (*n_read == 0) return 0;
            break;
        }
        if (i == '\n') {
            saw_newline = true;
            break;
        }
        dest[(*n_read)++] = (char)i;
    }
    if (saw_newline && *n_read > 0 && dest[*n_read - 1] == '\r')
        (*n_read)--;
    *success_flag = F_TRUE;
    return 0;
}

static cell
file_pad_file_size(file_pad_handle handle, cell *len) {
    *len = 0;
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;

    errno = 0;
    long curr = ftell(slot->file);
    if (curr == -1)
        return errno_io_fallback(errno);

    // From this point onwards, we jump to failed on failure

    int eno;
    errno = 0;
    if (0 != fseek(slot->file, 0, SEEK_END)) {
        eno = errno_io_fallback(errno);
        goto failed;
    }

    errno = 0;
    long size = ftell(slot->file);
    if (size == -1) {
        eno = errno_io_fallback(errno);
        goto failed;
    }

    errno = 0;
    if (0 != fseek(slot->file, curr, SEEK_SET)) {
        eno = errno_io_fallback(errno);
        goto failed;
    }

    // Only write to len when everything has succeeded
    *len = (cell)size;
    return 0;
failed:
    fseek(slot->file, curr, SEEK_SET);
    return eno;
}

static cell
file_pad_file_position(file_pad_handle handle, cell *pos) {
    *pos = 0;
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;

    errno = 0;
    long curr = ftell(slot->file);
    if (curr == -1) return errno_io_fallback(errno);

    *pos = (cell)curr;
    return 0;
}

static cell
file_pad_file_reposition(file_pad_handle handle, cell pos) {
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;
    if (slot->owner == FO_PINNED) return EPERM;
    if (slot->owner == FO_INPUT) return EINVAL;
    if (pos > LONG_MAX) return EINVAL;

    errno = 0;
    if (0 != fseek(slot->file, pos, SEEK_SET))
        return errno_io_fallback(errno);

    return 0;
}

static void
init_file_pad() {
    for (size_t i = 0; i < FILE_PAD_SIZE; i++) {
        file_pad[i].file = nullptr;
        file_pad[i].generation = 1;
        file_pad[i].owner = FO_FREE;
    }
    file_pad[0].file = stdin;
    file_pad[0].owner = FO_PINNED;
    file_pad[1].file = stdout;
    file_pad[1].owner = FO_PINNED;
    file_pad[2].file = stderr;
    file_pad[2].owner = FO_PINNED;

    stdin_handle = file_pad_index_to_handle(0);
}

#ifdef BOUNDSCHECK
#define PUSH(name, p, stack, stack_type, size)\
    void\
    name(stack_type d) {\
        if (p - stack >= size) abort();\
        *p++ = d;\
    }

#define POP(name, p, stack, stack_type)\
    stack_type\
    name(void) {\
        p--;\
        if (p < stack) abort();\
        return *p;\
    }
#else
#define PUSH(name, p, stack, stack_type, size)\
    void\
        name(stack_type d) {\
        *p++ = d;\
    }

    #define POP(name, p, stack, stack_type)\
    stack_type\
    name(void) {\
        p--;\
        return *p;\
    }
#endif

#define STACK_OPS(push_name, pop_name, p, stack, stack_type, size)\
    PUSH(push_name, p, stack, stack_type, size)\
    POP(pop_name, p, stack, stack_type)

STACK_OPS(dpush, dpop, dsp, dstack, cell, DSTACK_SIZE)
STACK_OPS(rpush, rpop, rsp, rstack, cell, RSTACK_SIZE)
STACK_OPS(fpush, fpop, fsp, fstack, real, FSTACK_SIZE)

// I/O
// ---

typedef struct input_source {
    const char *data;  // characters to parse
    size_t pos;  // current parse position within data
    size_t len;  // total length of data
    file_pad_handle fileid;  // source of the input; FILE_PAD_NO_HANDLE for strings
    cell owned;  // if true, free(data) when popped
    size_t buf_size;
    cell line;
    struct input_source *next;
    char buf[];  // flexible array
} input_source_t;

// The input buffer stores each line before it is tokenised; input_pos is the current
// pointer into it.

input_source_t *input_top = nullptr;
#define INPUT_SOURCE_FILE_BUF_SIZE (1024)

cell
push_string_input(const char *s, size_t len) {
    input_source_t *src = malloc(sizeof *src);
    if (src == nullptr) return ENOMEM;
    *src = (input_source_t){
        .data = s,
        .pos = 0,
        .len = len,
        .fileid = FILE_PAD_NO_HANDLE,
        .owned = F_FALSE,
        .line = 0,
        .next = input_top,
    };
    input_top = src;
    return 0;
}

cell
push_stdin_input() {
    input_source_t *src = malloc(sizeof *src + INPUT_SOURCE_FILE_BUF_SIZE);
    if (src == nullptr) return ENOMEM;

    *src = (input_source_t){
        .pos = 0,
        .len = 0,
        .fileid = stdin_handle,
        .owned = F_FALSE,
        .buf_size = INPUT_SOURCE_FILE_BUF_SIZE,
        .line = 0,
        .next = input_top,
    };
    src->data = src->buf;
    input_top = src;
    return 0;
}

cell
push_file_input(file_pad_handle handle) {
    file_t *slot = file_pad_get(handle);
    if (slot == nullptr) return EBADF;
    if (slot->owner != FO_USER) return EPERM;

    input_source_t *src = malloc(sizeof *src + INPUT_SOURCE_FILE_BUF_SIZE);
    if (src == nullptr) return ENOMEM;
    slot->owner = FO_INPUT;

    *src = (input_source_t){
        .pos = 0,
        .len = 0,
        .fileid = handle,
        .owned = F_FALSE,
        .buf_size = INPUT_SOURCE_FILE_BUF_SIZE,
        .line = 0,
        .next = input_top,
    };
    src->data = src->buf;
    input_top = src;
    return 0;
}

static cell
include_named(const char *addr, cell u) {
    file_pad_handle h;
    cell ior = forth_open_file(addr, u, FAM_READ, FO_USER, &h);
    if (ior != 0) return ior;
    ior = push_file_input(h);
    if (ior != 0) file_pad_close(h, FO_USER);
    return ior;
}

static void
reset_input_sources() {
    input_source_t *curr = input_top;
    while (curr->next != nullptr) {
        if (curr->fileid == FILE_PAD_NO_HANDLE) {
            if (curr->owned == F_TRUE) free((void *)curr->data);
        } else if (curr->fileid && curr->fileid != stdin_handle) {
            file_pad_close(curr->fileid, FO_INPUT);
        } else {
            fprintf(stderr, "Unexpected input source\n");
            abort();
        }
        input_top = curr->next;
        free(curr);
        curr = input_top;
    }

    // Throw away the rest of stdin
    input_top->pos = input_top->len;
}

cell
refill() {
    while (input_top != nullptr) {
        // Return if there is still input remaining
        if (input_top->pos < input_top->len) return F_TRUE;

        // Now decide what to do based on input type
        // String: pop and free
        // File: read next line until EOF, then pop and close
        // Stdin: go back to the terminal
        input_source_t *curr = input_top;
        if (curr->fileid == FILE_PAD_NO_HANDLE) {
            input_top = curr->next;
            if (curr->owned == F_TRUE) free((void *)curr->data);
            free(curr);
            continue;
        }

        if (curr->fileid && curr->fileid != stdin_handle) {
            cell success;
            cell ior = file_pad_read_line(curr->buf, curr->buf_size, curr->fileid, &success, &curr->len);
            if (!success) {
                if (ior != 0) fprintf(stderr, "Reading fileid %"PRIdPTR":%"PRIdPTR": error %"PRIdPTR" (%s)\n", curr->fileid, curr->line, ior, strerror((int)ior));
                input_top = curr->next;
                ior = file_pad_close(curr->fileid, FO_INPUT);
                if (ior != 0) fprintf(stderr, "Closing fileid %"PRIdPTR":%"PRIdPTR": error %"PRIdPTR" (%s)\n", curr->fileid, curr->line, ior, strerror((int)ior));
                free(curr);
                continue;
            }
            curr->pos = 0;
            curr->line++;
            continue;
        }

        if (curr->fileid == stdin_handle) {
            printf("ff> ");
            fflush(stdout);
        }
        cell success, n;
        cell ior = file_pad_read_line(curr->buf, curr->buf_size, curr->fileid, &success, &n);
        if (success) {
            curr->pos = 0;
            curr->len = n;
            curr->line++;
            continue;
        }

        if (ior != 0) fprintf(stderr, "Error reading input from stdin: error %"PRIdPTR" (%s)\n", ior, strerror((int)ior));

        // If the bottom source is empty, no more input
        if (curr->next == nullptr) return F_FALSE;
        input_top = curr->next;
        ior = file_pad_close(curr->fileid, FO_INPUT);
        if (ior != 0) fprintf(stderr, "Closing fileid %"PRIdPTR":%"PRIdPTR": error %"PRIdPTR" (%s)\n", curr->fileid, curr->line, ior, strerror((int)ior));
        free(curr);
    }
    // This should hopefully never happen as stdin is at the bottom of the stack
    printf("input_top was exhausted\n");
    abort();
}

cell
key(void) {
    if (!input_top) return F_FALSE;
    while (input_top->pos >= input_top->len) if (refill() == F_FALSE) return F_FALSE;
    return (cell)input_top->data[input_top->pos++];
}

cell
parse_token(char **out_start, uint8_t *out_len) {
    if (!input_top) return F_FALSE;
    const char *data = input_top->data;
    size_t pos = input_top->pos;
    size_t len = input_top->len;
 
    // Skip leading whitespace
    while (pos < len && isspace((unsigned char)data[pos])) pos++;
    if (pos >= len) {
        input_top->pos = pos;
        return F_FALSE;
    }
 
    size_t start = pos;
    while (pos < len && !isspace((unsigned char)data[pos])) pos++;
 
    size_t tok_len = pos - start;
    if (tok_len > 255) tok_len = 255;
 
    *out_start = (char *)(data + start);
    *out_len = (uint8_t)tok_len;
    input_top->pos = pos;
    return F_TRUE;
}

cell
parse_number(const char *s, uint8_t len, scell *out) {
    char buf[32];
    if (len >= sizeof(buf)) return F_FALSE;
    memcpy(buf, s, len);
    buf[len] = '\0';
    char *end;
    errno = 0;
    long n = strtol(buf, &end, 0);
    if (errno) return F_FALSE;
    if (*end != '\0') return F_FALSE;
    *out = (scell)n;
    return F_TRUE;
}

cell
parse_real(const char *s, uint8_t len, real *out) {
    char buf[32];
    if (len >= sizeof(buf)) return F_FALSE;
    memcpy(buf, s, len);
    buf[len] = '\0';
    char *end;
    errno = 0;
#ifdef DOUBLE_AS_REAL
    double r = strtod(buf, &end);
#else
    float r = strtof(buf, &end);
#endif
    if (errno) return F_FALSE;
    if (end == buf || *end != '\0') return F_FALSE;
    *out = (real)r;
    return F_TRUE;
}

// Char to int value in a given base
static int
digit_value(char c, cell base) {
    cell d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
    else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
    else return -1;
    return d < base ? (int)d : -1;
}

// Accumulate digits into *acc until reaching a nondigit in this base, then stop
// Overflow wraps
static void
to_number(cell *acc, cell *addr, cell *len, cell base) {
    while (*len > 0) {
        int d = digit_value(*(const char *)*addr, base);
        if (d < 0) break;
        *acc = *acc * base + (cell)d;
        (*addr)++;
        (*len)--;
    }
}

cell
word(char **tok, uint8_t *tok_len, const char *error) {
    while (!parse_token(tok, tok_len)) {
        if (!refill()) {
            if (error) {
                fprintf(stderr, "%s", error);
                fflush(stderr);
            }
            return F_FALSE;
        }
    }
    return F_TRUE;
}

// The Forth word PARSE
void
parse(char delim, cell *addr, cell *length) {
    if (!input_top) {
        *addr = 0;
        *length = 0;
        return;
    }

    const char *data = input_top->data;
    size_t pos = input_top->pos;
    size_t len = input_top->len;
    size_t start = pos;
    while (pos < len && data[pos] != delim) pos++;
    *length = pos - start;
    // Advance past the delimiter if found
    if (pos < len) pos++;
    input_top->pos = pos;
    *addr = (cell)data + start;
}

// C helpers, no VM interactions
// -----------------------------

// Align here to cell (= pointer) size again
void
align(void) {
    while ((uintptr_t)here % sizeof(cell)) here++;
}

word_t *
create_header(const char *name, uint8_t name_length, code_t code) {
    align();
    word_t w = {
        .link = latest,
        .flags = 0,
        .length = name_length,
        .name = {0},
        .code = code,
        .does_code = nullptr,
    };
    memcpy(w.name, name, name_length);
    latest = (word_t *)here;
    memcpy(here, &w, sizeof(word_t));
    here += offsetof(word_t, body);
    return latest;
}

// Store cell-sized data into the dictionary and advance
void
comma(cell value) {
    align();
    *(cell *)here = value;
    here += sizeof(cell);
}

void
allot(cell n) {
    here += n;
}

// Store real-sized data into the dictionary and advance
void
fcomma(real value) {
    align();
    *(real *)here = value;
    here += sizeof(real);
}

cell
name_matches(const char *n1, const char *n2, uint8_t len) {
    for (int i = 0; i < len; i++) {
        if (n1[i] != n2[i]) return F_FALSE;
    }
    return F_TRUE;
}

word_t *
find(const char *name, uint8_t len) {
    word_t *current = latest;
    while (current != nullptr) {
        if (!w_is_hidden(current)
            && current->length == len
            && name_matches(name, current->name, len))
            return current;
        current = current->link;
    }
    return nullptr;
}

// Run the REPL
// ------------

void
run(void) {
#ifdef VERBOSE
    fprintf(stderr, "sizeof(word_t)=%zu offsetof(body)=%zu sizeof(cell)=%zu\n",
        sizeof(word_t), offsetof(word_t, body), sizeof(cell));
#endif

    cell *IP;
    cell *W;
    cell a, b, aa, bb, *p, *q;
    scell sa, sb;
    real fa, fb;
    char c, *tok;
    uint8_t tok_len, *ptr;
    word_t *w, *ww;
    FILE *file;

    init_file_pad();

    // Interpreter
    word_t *w_halt = create_header("HALT", 4, &&do_halt);
    w_set_hidden(w_halt);
    create_header("EXECUTE", 7, &&do_execute);
    create_header("STATE", 5, &&do_state);
    create_header("DP", 2, &&do_dp);
    create_header("HERE", 4, &&do_here);
    create_header("LATEST", 6, &&do_latest);
    create_header("BYE", 3, &&do_bye);
    create_header("US", 2, &&do_us);

    // Stacks
    create_header("DSP0", 4, &&do_dsp0);
    create_header("DSP!", 4, &&do_dsp_store);
    create_header("RSP0", 4, &&do_rsp0);
    create_header("RSP!", 4, &&do_rsp_store);
    create_header("FSP0", 4, &&do_fsp0);
    create_header("FSP!", 4, &&do_fsp_store);

    // Stack manipulation
    create_header(".", 1, &&do_dot);
    create_header(".X", 2, &&do_dot_x);
    create_header(".S", 2, &&do_print_stack);
    create_header("R.", 2, &&do_r_dot);
    create_header("R.X", 3, &&do_r_dot_x);
    create_header("R.S", 3, &&do_print_rstack);
    create_header("R.SX", 4, &&do_print_rstack_x);
    create_header("F.", 2, &&do_fdot);
    create_header("F.S", 3, &&do_print_fstack);
    create_header("DUP", 3, &&do_dup);
    create_header("DROP", 4, &&do_drop);
    create_header("SWAP", 4, &&do_swap);
    create_header("OVER", 4, &&do_over);
    create_header("?DUP", 4, &&do_qdup);
    create_header("2DUP", 4, &&do_2dup);
    create_header("2DROP", 5, &&do_2drop);
    create_header("2SWAP", 5, &&do_2swap);
    create_header("3DROP", 5, &&do_3drop);
    create_header("ROT", 3, &&do_rot);
    create_header("-ROT", 4, &&do_minus_rot);
    create_header("NIP", 3, &&do_nip);
    create_header("TUCK", 4, &&do_tuck);
    create_header(">R", 2, &&do_to_rstack);
    create_header("R>", 2, &&do_from_rstack);
    create_header("R@", 2, &&do_fetch_rstack);
    create_header("S>F", 3, &&do_to_fstack);
    create_header("F>S", 3, &&do_from_fstack);
    create_header("DEPTH", 5, &&do_depth);

    // Arithmetic
    create_header("+", 1, &&do_plus);
    create_header("-", 1, &&do_minus);
    create_header("*", 1, &&do_mul);
    create_header("/", 1, &&do_div);
    create_header("U+", 2, &&do_uplus);
    create_header("U-", 2, &&do_uminus);
    create_header("U*", 2, &&do_umul);
    create_header("U/", 2, &&do_udiv);
    create_header("POW", 3, &&do_pow);
    create_header("MOD", 3, &&do_mod);
    create_header("/MOD", 4, &&do_div_mod);
    create_header("MODPOW", 6, &&do_modpow);
    create_header("<", 1, &&do_lt);
    create_header("<=", 2, &&do_lte);
    create_header(">", 1, &&do_gt);
    create_header(">=", 2, &&do_gte);
    create_header("=", 1, &&do_eq);
    create_header("<>", 2, &&do_neq);
    create_header("U<", 2, &&do_ult);
    create_header("U<=", 3, &&do_ulte);
    create_header("U>", 2, &&do_ugt);
    create_header("U>=", 3, &&do_ugte);
    create_header("1+", 2, &&do_1p);
    create_header("1-", 2, &&do_1m);
    create_header("2+", 2, &&do_2p);
    create_header("2-", 2, &&do_2m);
    create_header("0=", 2, &&do_0eq);
    create_header("0<>", 3, &&do_0neq);
    create_header("0<", 2, &&do_is_neg);
    create_header("0>", 2, &&do_is_pos);
    create_header("2*", 2, &&do_mul2);
    create_header("2/", 2, &&do_div2);
    create_header("NEGATE", 6, &&do_negate);

    // Floating-point arithmetic
    create_header("F+", 2, &&do_fplus);
    create_header("F-", 2, &&do_fminus);
    create_header("F*", 2, &&do_fmul);
    create_header("F/", 2, &&do_fdiv);
    create_header("F<", 2, &&do_flt);
    create_header("F<=", 3, &&do_flte);
    create_header("F>", 2, &&do_fgt);
    create_header("F>=", 3, &&do_fgte);
    create_header("F=", 2, &&do_feq);
    create_header("F<>", 3, &&do_fneq);
    create_header("FPOW", 4, &&do_fpow);

    // Floating-point constants
    create_header("1/PI", 4, &&do_1_pi);
    create_header("2/PI", 4, &&do_2_pi);
    create_header("2/SQRTPI", 8, &&do_2_sqrtpi);
    create_header("E", 1, &&do_e);
    create_header("PI", 2, &&do_pi);
    create_header("LN2", 3, &&do_ln2);
    create_header("LN10", 4, &&do_ln10);
    create_header("LOG2E", 5, &&do_log2e);
    create_header("LOG10E", 6, &&do_log10e);
    create_header("PI/2", 4, &&do_pi_2);
    create_header("PI/4", 4, &&do_pi_4);
    create_header("1/SQRT2", 7, &&do_sqrt1_2);
    create_header("SQRT2", 5, &&do_sqrt2);

    // Bitwise combinators
    create_header("AND", 3, &&do_and);
    create_header("OR", 2, &&do_or);
    create_header("XOR", 3, &&do_xor);
    create_header("INVERT", 6, &&do_invert);
    create_header("LSHIFT", 6, &&do_lshift);
    create_header("RSHIFT", 6, &&do_rshift);
    create_header("POPCNT", 6, &&do_popcnt);

    // Strings and memory
    word_t *w_s_quo = create_header("S\"", 2, &&do_s_quo);
    w_set_immediate(w_s_quo);
    word_t *w_s_quo_runtime = create_header("(S\")", 4, &&do_s_quo_runtime);
    w_set_hidden(w_s_quo_runtime);
    word_t *w_hash_quo = create_header("#\"", 2, &&do_hash_quo);
    w_set_immediate(w_hash_quo);
    create_header("EMIT", 4, &&do_emit);
    create_header("TYPE", 4, &&do_type);
    create_header("FILL", 4, &&do_fill);
    create_header("MOVE", 4, &&do_move);

    // Word defining
    word_t *w_docol = create_header("DOCOL", 5, &&do_docol);
    w_set_hidden(w_docol);
    word_t *w_exit = create_header("EXIT", 4, &&do_exit);
    word_t *w_lit = create_header("LIT", 3, &&do_lit);
    w_set_hidden(w_lit);
    create_header("LIT-COMPILE", 11, &&do_lit_compile);
    word_t *w_flit = create_header("FLIT", 4, &&do_flit);
    w_set_hidden(w_flit);
    create_header("FLIT-COMPILE", 12, &&do_flit_compile);
    create_header("CHAR", 4, &&do_char);
    create_header("'", 1, &&do_tick);
    word_t *w_tick_immediate = create_header("[']", 3, &&do_tick_immediate);
    w_set_immediate(w_tick_immediate);
    create_header(":", 1, &&do_colon);
    create_header(":NONAME", 7, &&do_colon_noname);
    word_t *w_semico = create_header(";", 1, &&do_semico);
    w_set_immediate(w_semico);
    create_header("CREATE", 6, &&do_create);
    word_t *w_does = create_header("DOES>", 5, &&do_does);
    w_set_immediate(w_does);
    word_t *w_does_runtime = create_header("(DOES>)", 7, &&do_does_runtime);
    w_set_hidden(w_does_runtime);
    word_t *w_postpone = create_header("POSTPONE", 8, &&do_postpone);
    w_set_immediate(w_postpone);
    create_header("IMMEDIATE", 9, &&do_immediate);
    create_header("INLINE", 6, &&do_inline);
    create_header("IMMEDIATE?", 10, &&do_is_immediate);
    create_header("INLINE?", 7, &&do_is_inline);
    create_header("(HIDE)", 6, &&do_set_hidden);
    create_header("HIDE", 4, &&do_hide);
    create_header("FIND", 4, &&do_find);
    create_header("SEE", 3, &&do_see);
    create_header("WORDS", 5, &&do_words);

    // Memory
    create_header("ALIGN", 5, &&do_align);
    word_t *w_comma = create_header(",", 1, &&do_comma);
    create_header("CELL", 4, &&do_cell);
    create_header("ALLOT", 5, &&do_allot);
    create_header("@", 1, &&do_fetch);
    create_header("!", 1, &&do_store);
    create_header("C,", 2, &&do_char_comma);
    create_header("C@", 2, &&do_char_fetch);
    create_header("C!", 2, &&do_char_store);
    create_header("F,", 2, &&do_f_comma);
    create_header("F@", 2, &&do_f_fetch);
    create_header("F!", 2, &&do_f_store);

    // Control flow
    word_t *w_branch = create_header("BRANCH", 6, &&do_branch);
    w_set_hidden(w_branch);
    word_t *w_0branch = create_header("0BRANCH", 7, &&do_0branch);
    w_set_hidden(w_0branch);
    word_t *w_if = create_header("IF", 2, &&do_if);
    w_set_immediate(w_if);
    word_t *w_then = create_header("THEN", 4, &&do_then);
    w_set_immediate(w_then);
    word_t *w_else = create_header("ELSE", 4, &&do_else);
    w_set_immediate(w_else);
    word_t *w_begin = create_header("BEGIN", 5, &&do_begin);
    w_set_immediate(w_begin);
    word_t *w_again = create_header("AGAIN", 5, &&do_again);
    w_set_immediate(w_again);
    word_t *w_until = create_header("UNTIL", 5, &&do_until);
    w_set_immediate(w_until);
    word_t *w_while = create_header("WHILE", 5, &&do_while);
    w_set_immediate(w_while);
    word_t *w_repeat = create_header("REPEAT", 6, &&do_repeat);
    w_set_immediate(w_repeat);
    // TODO: consider replacing these with tokeniser and recogniser stacks?
    word_t *w_do_runtime = create_header("(DO)", 4, &&do_do_runtime);
    word_t *w_qdo_runtime = create_header("(?DO)", 5, &&do_qdo_runtime);
    word_t *w_loop_runtime = create_header("(LOOP)", 6, &&do_loop_runtime);
    word_t *w_do = create_header("DO", 2, &&do_do);
    w_set_immediate(w_do);
    word_t *w_qdo = create_header("?DO", 3, &&do_qdo);
    w_set_immediate(w_qdo);
    word_t *w_loop = create_header("LOOP", 4, &&do_loop);
    w_set_immediate(w_loop);
    word_t *w_plus_loop_runtime = create_header("(+LOOP)", 7, &&do_plus_loop_runtime);
    word_t *w_plus_loop = create_header("+LOOP", 5, &&do_plus_loop);
    w_set_immediate(w_plus_loop);
    create_header("I", 1, &&do_i);
    create_header("J", 1, &&do_j);
    create_header("K", 1, &&do_k);
    create_header("UNLOOP", 6, &&do_unloop);

    // Parsing
    create_header("BASE", 4, &&do_base);
    create_header("REFILL", 6, &&do_refill);
    create_header("KEY", 3, &&do_key);
    create_header("PARSE-NAME", 10, &&do_parse_name);
    create_header("PARSE", 5, &&do_parse);
    create_header(">NUMBER", 7, &&do_to_number);
    create_header("NUMBER?", 7, &&do_parse_number);
    create_header("REAL?", 5, &&do_parse_real);

    // Files
    create_header("R/O", 3, &&do_fam_ro);
    create_header("W/O", 3, &&do_fam_wo);
    create_header("R/W", 3, &&do_fam_rw);
    create_header("FAM_BIN", 7, &&do_fam_bin);
    create_header("STDIN", 5, &&do_stdin);
    create_header("STDOUT", 6, &&do_stdout);
    create_header("STDERR", 6, &&do_stderr);
    create_header(".IOR", 4, &&do_dot_ior);
    create_header("OPEN-FILE", 9, &&do_open_file);
    create_header("CLOSE-FILE", 10, &&do_close_file);
    create_header("READ-FILE", 9, &&do_read_file);
    create_header("READ-LINE", 9, &&do_read_line);
    create_header("FILE-SIZE", 9, &&do_file_size);
    create_header("FILE-POSITION", 13, &&do_file_position);
    create_header("FILE-REPOSITION", 15, &&do_file_reposition);
    create_header("(RESET-INPUT)", 13, &&do_reset_input);
    create_header("(INCLUDE-FILE)", 14, &&do_include_file);
    create_header("(INCLUDED)", 10, &&do_included);

    static cell exec_buf[2];
    exec_buf[1] = (cell)w_halt;

    #define NEXT() do { \
        W = (cell *)*IP++; \
        goto *((word_t *)W)->code; \
    } while(0)

    if (0 != push_stdin_input()) abort();
    if (0 != push_string_input(prelude, sizeof(prelude))) abort();
    goto xt_interpret; // kick off

    #include "primitives.inc"

    xt_interpret: {
        while (!parse_token(&tok, &tok_len)) {
            if (!refill()) return;
        }

        w = find(tok, tok_len);
        if (w) {
            // if we're compiling a regular word, add it to the current definition
            if (state == COMPILE && !w_is_immediate(w)) {
                if (w_is_inline(w) && w->code == &&do_docol) {
                    p = q = (cell *)w->body;
                    // Walk the body until we find exit
                    while (*p != (cell)w_exit) {
                        w = (word_t *)*p++;
                        // skip literals, branches, and 0branches
                        if (w == w_lit || w == w_branch || w == w_0branch || w == w_loop_runtime || w == w_plus_loop_runtime || w == w_qdo_runtime) p++;
                        // skip strings
                        else if (w == w_s_quo_runtime) {
                            a = *p++;
                            ptr = (uint8_t *)p + a;
                            PTR_ALIGN();
                            p = (cell *)ptr;
                        }
                    }
                    align();
                    a = (uint8_t *)p - (uint8_t *)q;
                    memcpy(here, q, a);
                    here += a;
                } else
                    comma((cell)w);
                goto xt_interpret;
            }
            // execute it
            exec_buf[0] = (cell)w;
            IP = exec_buf;
            NEXT();
        }

        // No word found, so try a number
        if (parse_number(tok, tok_len, &sa)) {
            if (state == COMPILE) {
                comma((cell)w_lit);
                comma((cell)sa);
            } else {
                dpush(sa);
            }
            goto xt_interpret;
        }

        if (parse_real(tok, tok_len, &fa)) {
            if (state == COMPILE) {
                comma((cell)w_flit);
                fcomma(fa);
            } else {
                fpush(fa);
            }
            goto xt_interpret;
        }

        // Unknown
        printf("? %.*s\n", tok_len, tok);
        goto xt_interpret;
    }
}

int
main(int argc, char *argv[]) {
    run();
    return EXIT_SUCCESS;
}
