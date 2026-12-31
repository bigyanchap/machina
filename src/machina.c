/*
 * Machina
 *
 * A programming language written in full numbers, for AI agents and
 * machines, not for humans to write by hand.
 *
 * This file is the reference implementation: lexer, parser, static
 * checker, stack virtual machine, and command line tool in one C file.
 * No dependencies beyond the C standard library and POSIX clock,
 * plus dlopen on macOS so the interpreter can open a window
 * through AppKit without linking it at build time. The Linux
 * window speaks X11 over a Unix socket, no X library; the
 * Windows window links user32 and gdi32.
 *
 * Commands:
 *   machina check   <file>           verify seal, types, effects
 *   machina run     <file.machina>   check, then run
 *   machina explain [--raw] <file>   plain summary and pseudocode
 *   machina seal    <file.machina>   write the SHA-256 integrity seal
 *   machina pack    <in.machina> <out.machbin>   packed distribution form
 *   machina version
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#ifdef __APPLE__
#include <dlfcn.h>
#endif
#ifdef __linux__
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

/* ------------------------------------------------------------------ */
/* Language constants. These numbers are the language. See docs.       */
/* ------------------------------------------------------------------ */

#define MACHINA_FORMAT   1001ULL
#define MACHINA_VERSION  3ULL
#define FUNC_BEGIN       2001ULL
#define FUNC_END         2999ULL
#define SHAPE_BEGIN      3001ULL
#define MAX_SHAPES       240
#define MAX_FIELDS       64
#define RECORD_TYPE_BASE 16   /* internal type code: 16 + shape index */
#define RECORD_TYPE_TOKEN 100 /* source type token: 100 + shape id */

enum {
    T_VOID = 0, T_INT = 1, T_FLOAT = 2, T_BOOL = 3, T_STRING = 4,
    T_ARRAY = 5, T_BUILDER = 6, T_FILE = 7, T_MAP = 8, T_FARRAY = 9,
    T_FRAMEBUFFER = 10, T_WINDOW = 11
};

enum {
    E_CONSOLE = 1, E_INPUT = 2, E_CLOCK = 4, E_RANDOM = 8,
    E_FILE = 16, E_GRAPHICS = 32, E_NETWORK = 64, E_AUDIO = 128
};
#define EFFECTS_KNOWN 255ULL

enum {
    OP_PUSH_INT = 101, OP_PUSH_FLOAT = 102, OP_PUSH_BOOL = 103,
    OP_PUSH_STRING = 104, OP_POP = 105, OP_DUP = 106, OP_SWAP = 107,
    OP_CLONE = 108,
    OP_ADD = 201, OP_SUB = 202, OP_MUL = 203, OP_DIV = 204,
    OP_MOD = 205, OP_NEG = 206,
    OP_EQ = 301, OP_NE = 302, OP_LT = 303, OP_LE = 304,
    OP_GT = 305, OP_GE = 306, OP_AND = 307, OP_OR = 308, OP_NOT = 309,
    OP_LOAD = 401, OP_STORE = 402, OP_DROP_LOCAL = 404,
    OP_JMP = 501, OP_JMP_IF_FALSE = 502, OP_CALL = 503,
    OP_RETURN = 504, OP_HALT = 505,
    OP_ARRAY_NEW = 601, OP_ARRAY_GET = 602, OP_ARRAY_SET = 603,
    OP_ARRAY_LEN = 604, OP_STRING_LEN = 605, OP_STRING_GET = 606,
    OP_PRINT_INT = 701, OP_PRINT_FLOAT = 702, OP_PRINT_BOOL = 703,
    OP_PRINT_STRING = 704, OP_PRINT_NEWLINE = 705,
    OP_CLOCK_MS = 706, OP_RANDOM_INT = 707,
    OP_READ_LINE = 708, OP_READ_INT = 709,
    OP_FILE_OPEN = 710, OP_FILE_READ_LINE = 711,
    OP_FILE_WRITE_STRING = 712, OP_FILE_CLOSE = 713,
    OP_STRING_CONCAT = 607, OP_STRING_PUSH = 608, OP_INT_TO_STRING = 609,
    OP_BUILDER_NEW = 610, OP_BUILDER_PUSH_STRING = 611,
    OP_BUILDER_PUSH_INT = 612, OP_BUILDER_PUSH_CP = 613,
    OP_BUILDER_FINISH = 614,
    OP_ARRAY_PUSH = 615, OP_ARRAY_POP = 616, OP_ARRAY_SORT = 617,
    OP_RECORD_NEW = 620, OP_RECORD_GET = 621, OP_RECORD_SET = 622,
    OP_RECORD_SPLIT = 623,
    OP_MAP_NEW = 630, OP_MAP_PUT = 631, OP_MAP_GET = 632,
    OP_MAP_REMOVE = 633, OP_MAP_LEN = 634,
    OP_FARRAY_NEW = 640, OP_FARRAY_GET = 641, OP_FARRAY_SET = 642,
    OP_FARRAY_LEN = 643, OP_FARRAY_PUSH = 644, OP_FARRAY_POP = 645,
    OP_INT_TO_FLOAT = 801, OP_FLOAT_TO_INT = 802,
    OP_ASSERT = 810, OP_REQUIRE = 811, OP_ENSURE = 812,
    OP_REFINE_RANGE = 813, OP_CHECK_RANGE = 814,
    OP_GFX_NEW = 901, OP_GFX_CLEAR = 902, OP_GFX_SET = 903,
    OP_GFX_RECT = 904, OP_GFX_LINE = 905, OP_GFX_DISC = 906,
    OP_GFX_GET = 907, OP_GFX_WIDTH = 908, OP_GFX_HEIGHT = 909,
    OP_GFX_SAVE_PPM = 910, OP_GFX_BLIT = 911,
    OP_GFX_WINDOW_OPEN = 912, OP_GFX_PRESENT = 913,
    OP_GFX_POLL_KEY = 914, OP_GFX_WINDOW_CLOSE = 915,
    OP_GFX_SLEEP_MS = 916
};

#define MAX_PARAMS        16
#define MAX_SLOTS         256
#define MAX_FUNCTIONS     1024
#define MAX_INSTRUCTIONS  100000
#define MAX_STACK         1024
#define MAX_CALL_DEPTH    256
#define MAX_ARRAY_LEN     10000000LL
#define MAX_FRAMEBUFFER_DIM 4096LL
#define MAX_FRAMEBUFFER_PIXELS 16777216LL
#define DEFAULT_MAX_STEPS 100000000ULL
#define DEFAULT_MAX_ALLOCS 10000000ULL
#define MAX_FILE_BYTES    (64ULL * 1024 * 1024)
#define MAX_TOKENS        2000000ULL
#define HEADER_TOKENS     9
/* Effects a run grants by default: console, clock, random. Anything
   stronger (file, graphics, network, audio) needs an explicit
   --allow-effects grant from the person running the program. */
#define DEFAULT_ALLOWED_EFFECTS (E_CONSOLE | E_CLOCK | E_RANDOM)

static char g_error[512];

static int fail(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_error, sizeof(g_error), fmt, ap);
    va_end(ap);
    return -1;
}

/* Checked allocation. A null dereference on memory exhaustion is a
   security bug; a clean refusal is not. Sizes reaching these helpers
   are already bounded by the language limits above. */
static void *xmalloc(size_t size) {
    void *p = malloc(size ? size : 1);
    if (!p) { fprintf(stderr, "machina: out of memory\n"); exit(1); }
    return p;
}
static void *xcalloc(size_t count, size_t size) {
    void *p = calloc(count ? count : 1, size ? size : 1);
    if (!p) { fprintf(stderr, "machina: out of memory\n"); exit(1); }
    return p;
}
static void *xrealloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size ? size : 1);
    if (!p) { fprintf(stderr, "machina: out of memory\n"); exit(1); }
    return p;
}

/* Exact float printing, iteration 20. PRINT_FLOAT output is the
   %.15g form, defined here once so the interpreter and every
   native backend print byte-identical text. No floating point
   arithmetic is used: the value is decomposed into sign,
   mantissa m, and binary exponent e, then the exact decimal
   expansion is built with integer arithmetic only.
     e >= 0: value = (m * 2^e), an integer.
     e <  0: value = (m * 5^-e) * 10^e.
   The integer is held in base 1000000000 limbs, little-endian,
   at most 86 of them (the smallest subnormal needs 767 decimal
   digits), multiplied in chunks of 2^30 or 5^13 so each product
   fits in 64 bits. The exact digit string is
   rounded to 15 significant digits, ties to even, which is what
   the C library %.15g does on this platform, verified with exact
   halfway values such as 32769/32768 and 32771/32768. Then %g
   chooses scientific form when the decimal exponent is below -4
   or at least 15, strips trailing zeros, and writes the exponent
   with a sign and at least two digits. Zero keeps its sign, and
   infinities and NaNs print inf, -inf, nan, -nan. The native
   helpers mirror this function step for step. Returns length. */
static int format_float_g15(double v, char *out) {
    uint64_t bits;
    memcpy(&bits, &v, 8);
    int sign = (int)(bits >> 63);
    int exp_field = (int)((bits >> 52) & 0x7ff);
    uint64_t frac = bits & ((1ULL << 52) - 1);
    int pos = 0;
    if (sign) out[pos++] = '-';
    if (exp_field == 0x7ff) {
        const char *word = frac ? "nan" : "inf";
        memcpy(out + pos, word, 3);
        pos += 3;
        out[pos] = '\0';
        return pos;
    }
    if (exp_field == 0 && frac == 0) {
        out[pos++] = '0';
        out[pos] = '\0';
        return pos;
    }
    uint64_t m;
    int e2;
    if (exp_field == 0) {
        m = frac;
        e2 = -1074;
    } else {
        m = frac | (1ULL << 52);
        e2 = exp_field - 1023 - 52;
    }
    /* Exact integer N in base 1000000000 limbs, little-endian. */
    uint32_t limb[96];
    int nl = 0;
    uint64_t t = m;
    while (t > 0) {
        limb[nl++] = (uint32_t)(t % 1000000000ULL);
        t /= 1000000000ULL;
    }
    int dec_exp;
    int steps;
    uint32_t chunk;
    uint32_t rest = 1;
    if (e2 >= 0) {
        dec_exp = 0;
        steps = e2 / 30;
        chunk = 1u << 30;
        rest = 1u << (e2 % 30);
    } else {
        int k = -e2;
        dec_exp = e2;
        steps = k / 13;
        chunk = 1220703125u; /* 5^13 */
        for (int i = 0; i < k % 13; i++) rest *= 5u;
    }
    for (int i = 0; i <= steps; i++) {
        uint32_t factor = i < steps ? chunk : rest;
        if (factor == 1) continue;
        uint64_t carry = 0;
        for (int j = 0; j < nl; j++) {
            uint64_t cur = (uint64_t)limb[j] * factor + carry;
            limb[j] = (uint32_t)(cur % 1000000000ULL);
            carry = cur / 1000000000ULL;
        }
        while (carry) {
            limb[nl++] = (uint32_t)(carry % 1000000000ULL);
            carry /= 1000000000ULL;
        }
    }
    /* Significant digits most-significant first: s[0] is the
       leading digit, value = s[0].s[1]... * 10^exp10. */
    uint8_t s[800];
    int nd = 0;
    {
        uint32_t top = limb[nl - 1];
        uint8_t rev[10];
        int rn = 0;
        while (top > 0) {
            rev[rn++] = (uint8_t)(top % 10);
            top /= 10;
        }
        while (rn > 0) s[nd++] = rev[--rn];
        for (int j = nl - 2; j >= 0; j--) {
            uint32_t div = 100000000u;
            while (div > 0) {
                s[nd++] = (uint8_t)((limb[j] / div) % 10);
                div /= 10;
            }
        }
    }
    int exp10 = nd - 1 + dec_exp;
    int kept = nd < 15 ? nd : 15;
    if (nd > 15) {
        int round_digit = s[15];
        bool sticky = false;
        for (int i = 16; i < nd; i++) {
            if (s[i]) sticky = true;
        }
        bool up = round_digit > 5 ||
                  (round_digit == 5 && (sticky || (s[14] & 1)));
        if (up) {
            int i = 14;
            while (i >= 0 && s[i] == 9) {
                s[i] = 0;
                i--;
            }
            if (i < 0) {
                s[0] = 1;
                exp10++;
            } else {
                s[i]++;
            }
        }
    }
    while (kept > 1 && s[kept - 1] == 0) kept--;
    if (exp10 < -4 || exp10 >= 15) {
        out[pos++] = (char)('0' + s[0]);
        if (kept > 1) {
            out[pos++] = '.';
            for (int i = 1; i < kept; i++) {
                out[pos++] = (char)('0' + s[i]);
            }
        }
        out[pos++] = 'e';
        int ex = exp10;
        if (ex < 0) {
            out[pos++] = '-';
            ex = -ex;
        } else {
            out[pos++] = '+';
        }
        if (ex >= 100) out[pos++] = (char)('0' + ex / 100);
        out[pos++] = (char)('0' + (ex / 10) % 10);
        out[pos++] = (char)('0' + ex % 10);
    } else if (exp10 >= 0) {
        int int_digits = exp10 + 1;
        for (int i = 0; i < int_digits; i++) {
            out[pos++] = (char)('0' + (i < kept ? s[i] : 0));
        }
        if (kept > int_digits) {
            out[pos++] = '.';
            for (int i = int_digits; i < kept; i++) {
                out[pos++] = (char)('0' + s[i]);
            }
        }
    } else {
        out[pos++] = '0';
        out[pos++] = '.';
        for (int i = 0; i < -exp10 - 1; i++) out[pos++] = '0';
        for (int i = 0; i < kept; i++) {
            out[pos++] = (char)('0' + s[i]);
        }
    }
    out[pos] = '\0';
    return pos;
}

static const char *type_name(int t) {
    switch (t) {
        case T_VOID: return "void";
        case T_INT: return "int";
        case T_FLOAT: return "float";
        case T_BOOL: return "bool";
        case T_STRING: return "string";
        case T_ARRAY: return "array";
        case T_BUILDER: return "builder";
        case T_FILE: return "file";
        case T_MAP: return "map";
        case T_FARRAY: return "float array";
        case T_FRAMEBUFFER: return "framebuffer";
        case T_WINDOW: return "window";
        default: return t >= RECORD_TYPE_BASE ? "record" : "unknown";
    }
}

/* Owned types hold heap memory and have exactly one owner at a time.
   Copy types are cheap scalars and copy freely. */
static bool is_owned(int t) {
    return t == T_STRING || t == T_ARRAY || t == T_BUILDER ||
           t == T_FILE || t == T_MAP || t == T_FARRAY ||
           t == T_FRAMEBUFFER || t == T_WINDOW ||
           t >= RECORD_TYPE_BASE;
}

/* Linear types must be consumed exactly once: a file handle or a
   window is closed, moved, stored, or returned, never copied or
   discarded. */
static bool is_linear(int t) { return t == T_FILE || t == T_WINDOW; }

static const char *opcode_name(uint64_t op) {
    switch (op) {
        case OP_PUSH_INT: return "PUSH_INT";
        case OP_PUSH_FLOAT: return "PUSH_FLOAT";
        case OP_PUSH_BOOL: return "PUSH_BOOL";
        case OP_PUSH_STRING: return "PUSH_STRING";
        case OP_POP: return "POP";
        case OP_DUP: return "DUP";
        case OP_SWAP: return "SWAP";
        case OP_CLONE: return "CLONE";
        case OP_ADD: return "ADD";
        case OP_SUB: return "SUB";
        case OP_MUL: return "MUL";
        case OP_DIV: return "DIV";
        case OP_MOD: return "MOD";
        case OP_NEG: return "NEG";
        case OP_EQ: return "EQ";
        case OP_NE: return "NE";
        case OP_LT: return "LT";
        case OP_LE: return "LE";
        case OP_GT: return "GT";
        case OP_GE: return "GE";
        case OP_AND: return "AND";
        case OP_OR: return "OR";
        case OP_NOT: return "NOT";
        case OP_LOAD: return "LOAD";
        case OP_STORE: return "STORE";
        case OP_DROP_LOCAL: return "DROP_LOCAL";
        case OP_JMP: return "JMP";
        case OP_JMP_IF_FALSE: return "JMP_IF_FALSE";
        case OP_CALL: return "CALL";
        case OP_RETURN: return "RETURN";
        case OP_HALT: return "HALT";
        case OP_ARRAY_NEW: return "ARRAY_NEW";
        case OP_ARRAY_GET: return "ARRAY_GET";
        case OP_ARRAY_SET: return "ARRAY_SET";
        case OP_ARRAY_LEN: return "ARRAY_LEN";
        case OP_STRING_LEN: return "STRING_LEN";
        case OP_STRING_GET: return "STRING_GET";
        case OP_PRINT_INT: return "PRINT_INT";
        case OP_PRINT_FLOAT: return "PRINT_FLOAT";
        case OP_PRINT_BOOL: return "PRINT_BOOL";
        case OP_PRINT_STRING: return "PRINT_STRING";
        case OP_PRINT_NEWLINE: return "PRINT_NEWLINE";
        case OP_CLOCK_MS: return "CLOCK_MS";
        case OP_RANDOM_INT: return "RANDOM_INT";
        case OP_READ_LINE: return "READ_LINE";
        case OP_READ_INT: return "READ_INT";
        case OP_FILE_OPEN: return "FILE_OPEN";
        case OP_FILE_READ_LINE: return "FILE_READ_LINE";
        case OP_FILE_WRITE_STRING: return "FILE_WRITE_STRING";
        case OP_FILE_CLOSE: return "FILE_CLOSE";
        case OP_INT_TO_FLOAT: return "INT_TO_FLOAT";
        case OP_STRING_CONCAT: return "STRING_CONCAT";
        case OP_STRING_PUSH: return "STRING_PUSH";
        case OP_INT_TO_STRING: return "INT_TO_STRING";
        case OP_BUILDER_NEW: return "BUILDER_NEW";
        case OP_BUILDER_PUSH_STRING: return "BUILDER_PUSH_STRING";
        case OP_BUILDER_PUSH_INT: return "BUILDER_PUSH_INT";
        case OP_BUILDER_PUSH_CP: return "BUILDER_PUSH_CP";
        case OP_BUILDER_FINISH: return "BUILDER_FINISH";
        case OP_RECORD_NEW: return "RECORD_NEW";
        case OP_RECORD_GET: return "RECORD_GET";
        case OP_RECORD_SET: return "RECORD_SET";
        case OP_RECORD_SPLIT: return "RECORD_SPLIT";
        case OP_ARRAY_PUSH: return "ARRAY_PUSH";
        case OP_ARRAY_POP: return "ARRAY_POP";
        case OP_ARRAY_SORT: return "ARRAY_SORT";
        case OP_MAP_NEW: return "MAP_NEW";
        case OP_MAP_PUT: return "MAP_PUT";
        case OP_MAP_GET: return "MAP_GET";
        case OP_MAP_REMOVE: return "MAP_REMOVE";
        case OP_MAP_LEN: return "MAP_LEN";
        case OP_FARRAY_NEW: return "FARRAY_NEW";
        case OP_FARRAY_GET: return "FARRAY_GET";
        case OP_FARRAY_SET: return "FARRAY_SET";
        case OP_FARRAY_LEN: return "FARRAY_LEN";
        case OP_FARRAY_PUSH: return "FARRAY_PUSH";
        case OP_FARRAY_POP: return "FARRAY_POP";
        case OP_FLOAT_TO_INT: return "FLOAT_TO_INT";
        case OP_ASSERT: return "ASSERT";
        case OP_REQUIRE: return "REQUIRE";
        case OP_ENSURE: return "ENSURE";
        case OP_REFINE_RANGE: return "REFINE_RANGE";
        case OP_CHECK_RANGE: return "CHECK_RANGE";
        case OP_GFX_NEW: return "GFX_NEW";
        case OP_GFX_CLEAR: return "GFX_CLEAR";
        case OP_GFX_SET: return "GFX_SET";
        case OP_GFX_RECT: return "GFX_RECT";
        case OP_GFX_LINE: return "GFX_LINE";
        case OP_GFX_DISC: return "GFX_DISC";
        case OP_GFX_GET: return "GFX_GET";
        case OP_GFX_WIDTH: return "GFX_WIDTH";
        case OP_GFX_HEIGHT: return "GFX_HEIGHT";
        case OP_GFX_SAVE_PPM: return "GFX_SAVE_PPM";
        case OP_GFX_BLIT: return "GFX_BLIT";
        case OP_GFX_WINDOW_OPEN: return "GFX_WINDOW_OPEN";
        case OP_GFX_PRESENT: return "GFX_PRESENT";
        case OP_GFX_POLL_KEY: return "GFX_POLL_KEY";
        case OP_GFX_WINDOW_CLOSE: return "GFX_WINDOW_CLOSE";
        case OP_GFX_SLEEP_MS: return "GFX_SLEEP_MS";
        default: return "UNKNOWN";
    }
}

/* Fixed operand count, or -1 for PUSH_STRING (variable), -2 unknown. */
static int operand_count(uint64_t op) {
    switch (op) {
        case OP_PUSH_INT: return 2;
        case OP_REFINE_RANGE: case OP_CHECK_RANGE: return 4;
        case OP_PUSH_FLOAT: return 3;
        case OP_PUSH_BOOL: return 1;
        case OP_PUSH_STRING: return -1;
        case OP_LOAD: case OP_STORE: case OP_DROP_LOCAL:
        case OP_JMP: case OP_JMP_IF_FALSE:
        case OP_RECORD_NEW: case OP_RECORD_GET: case OP_RECORD_SET:
            return 1;
        case OP_CALL: return 2;
        case OP_POP: case OP_DUP: case OP_SWAP: case OP_CLONE:
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV:
        case OP_MOD: case OP_NEG:
        case OP_EQ: case OP_NE: case OP_LT: case OP_LE:
        case OP_GT: case OP_GE: case OP_AND: case OP_OR: case OP_NOT:
        case OP_RETURN: case OP_HALT:
        case OP_ARRAY_NEW: case OP_ARRAY_GET: case OP_ARRAY_SET:
        case OP_ARRAY_LEN: case OP_STRING_LEN: case OP_STRING_GET:
        case OP_STRING_CONCAT: case OP_STRING_PUSH: case OP_INT_TO_STRING:
        case OP_BUILDER_NEW: case OP_BUILDER_PUSH_STRING:
        case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
        case OP_BUILDER_FINISH: case OP_RECORD_SPLIT:
        case OP_READ_LINE: case OP_READ_INT: case OP_FILE_OPEN:
        case OP_FILE_READ_LINE: case OP_FILE_WRITE_STRING:
        case OP_FILE_CLOSE:
        case OP_ARRAY_PUSH: case OP_ARRAY_POP: case OP_ARRAY_SORT:
        case OP_MAP_NEW: case OP_MAP_PUT: case OP_MAP_GET:
        case OP_MAP_REMOVE: case OP_MAP_LEN:
        case OP_FARRAY_NEW: case OP_FARRAY_GET: case OP_FARRAY_SET:
        case OP_FARRAY_LEN: case OP_FARRAY_PUSH: case OP_FARRAY_POP:
        case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE:
        case OP_PRINT_INT: case OP_PRINT_FLOAT: case OP_PRINT_BOOL:
        case OP_PRINT_STRING: case OP_PRINT_NEWLINE:
        case OP_CLOCK_MS: case OP_RANDOM_INT:
        case OP_INT_TO_FLOAT: case OP_FLOAT_TO_INT:
        case OP_GFX_NEW: case OP_GFX_CLEAR: case OP_GFX_SET:
        case OP_GFX_RECT: case OP_GFX_LINE: case OP_GFX_DISC:
        case OP_GFX_GET: case OP_GFX_WIDTH: case OP_GFX_HEIGHT:
        case OP_GFX_SAVE_PPM: case OP_GFX_BLIT:
        case OP_GFX_WINDOW_OPEN: case OP_GFX_PRESENT:
        case OP_GFX_POLL_KEY: case OP_GFX_WINDOW_CLOSE:
        case OP_GFX_SLEEP_MS:
            return 0;
        default: return -2;
    }
}

/* Guardrail, from Rangular fix: a wrong number gets the nearest
   valid number named, never a silent guess applied. */
static uint64_t nearest_opcode(uint64_t op) {
    uint64_t best = 0;
    uint64_t best_dist = UINT64_MAX;
    for (uint64_t cand = 100; cand <= 999; cand++) {
        if (operand_count(cand) == -2) continue;
        uint64_t dist = cand > op ? cand - op : op - cand;
        if (dist < best_dist) { best_dist = dist; best = cand; }
    }
    return best;
}

/* ------------------------------------------------------------------ */
/* Source: digits and whitespace only.                                 */
/* ------------------------------------------------------------------ */

typedef struct {
    uint64_t *values;
    size_t *span_start;
    size_t *span_end;
    size_t count;
    size_t cap;
} Tokens;

static char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) { fail("cannot open %s", path); return NULL; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) { fclose(f); fail("cannot size %s", path); return NULL; }
    if ((uint64_t)size > MAX_FILE_BYTES) {
        fclose(f);
        fail("E003: file larger than %" PRIu64 " bytes; refusing",
             MAX_FILE_BYTES);
        return NULL;
    }
    char *buf = xmalloc((size_t)size + 1);
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';
    if (out_len) *out_len = got;
    return buf;
}

static int lex(const char *src, size_t len, Tokens *out) {
    memset(out, 0, sizeof(*out));
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)src[i];
        if (isspace(c)) { i++; continue; }
        if (!isdigit(c)) {
            /* Report the byte value, never the raw byte: untrusted
               input must not inject terminal escapes into logs. */
            return fail("E001: Machina source is numbers only; "
                        "found byte %u at position %zu", c, i);
        }
        size_t start = i;
        uint64_t value = 0;
        while (i < len && isdigit((unsigned char)src[i])) {
            unsigned digit = (unsigned)(src[i] - '0');
            if (value > (UINT64_MAX - digit) / 10) {
                return fail("E002: number too large at byte %zu", start);
            }
            value = value * 10 + digit;
            i++;
        }
        if (out->count == out->cap) {
            size_t ncap = out->cap ? out->cap * 2 : 256;
            out->values = xrealloc(out->values, ncap * sizeof(uint64_t));
            out->span_start = xrealloc(out->span_start, ncap * sizeof(size_t));
            out->span_end = xrealloc(out->span_end, ncap * sizeof(size_t));
            if (!out->values || !out->span_start || !out->span_end) {
                return fail("out of memory");
            }
            out->cap = ncap;
        }
        if (out->count >= MAX_TOKENS) {
            return fail("E004: more than %" PRIu64 " numbers; refusing",
                        MAX_TOKENS);
        }
        out->values[out->count] = value;
        out->span_start[out->count] = start;
        out->span_end[out->count] = i;
        out->count++;
    }
    return 0;
}

static void free_tokens(Tokens *t) {
    free(t->values); free(t->span_start); free(t->span_end);
    memset(t, 0, sizeof(*t));
}

/* Integrity seal: SHA-256 over a canonical encoding of every token
   after the header, stored in the header as four numbers. This makes
   a sealed program tamper-evident: nobody can change a number and
   keep the same seal. It is not a signature; anyone can reseal a
   changed program, so author authenticity needs signing, which is
   roadmap work. Standard SHA-256, verified against test vectors in
   the test suite through seal and tamper cases. */

typedef struct {
    uint32_t state[8];
    uint64_t bit_len;
    unsigned char block[64];
    size_t block_len;
} Sha256;

static const uint32_t SHA256_K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
    0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
    0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
    0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
    0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
    0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(Sha256 *s, const unsigned char *p) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s->state[0], b = s->state[1], c = s->state[2],
             d = s->state[3], e = s->state[4], f = s->state[5],
             g = s->state[6], h = s->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t s1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + SHA256_K[i] + w[i];
        uint32_t s0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    s->state[0] += a; s->state[1] += b; s->state[2] += c; s->state[3] += d;
    s->state[4] += e; s->state[5] += f; s->state[6] += g; s->state[7] += h;
}

static void sha256_init(Sha256 *s) {
    static const uint32_t init[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    memcpy(s->state, init, sizeof(init));
    s->bit_len = 0;
    s->block_len = 0;
}

static void sha256_update(Sha256 *s, const unsigned char *data, size_t len) {
    s->bit_len += (uint64_t)len * 8;
    while (len > 0) {
        size_t take = 64 - s->block_len;
        if (take > len) take = len;
        memcpy(s->block + s->block_len, data, take);
        s->block_len += take;
        data += take;
        len -= take;
        if (s->block_len == 64) {
            sha256_block(s, s->block);
            s->block_len = 0;
        }
    }
}

static void sha256_final(Sha256 *s, unsigned char out[32]) {
    uint64_t bits = s->bit_len;
    unsigned char pad = 0x80;
    sha256_update(s, &pad, 1);
    unsigned char zero = 0;
    while (s->block_len != 56) sha256_update(s, &zero, 1);
    unsigned char lenbuf[8];
    for (int i = 0; i < 8; i++) lenbuf[i] = (unsigned char)(bits >> (56 - i * 8));
    /* Feed length without counting it in bit_len again: update adds to
       bit_len, but bits is already captured, so this is safe. */
    sha256_update(s, lenbuf, 8);
    for (int i = 0; i < 8; i++) {
        out[i * 4] = (unsigned char)(s->state[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(s->state[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(s->state[i] >> 8);
        out[i * 4 + 3] = (unsigned char)s->state[i];
    }
}

/* Digest of the header fields and program body: domain separator,
   token count, then each token as 8 little-endian bytes. The format,
   version, entry, and function count are covered too, so no header
   field can be changed without breaking the seal. Length framing
   means two different token streams cannot encode to the same bytes. */
static void digest_tokens(const Tokens *t, uint64_t out[4]) {
    Sha256 s;
    sha256_init(&s);
    static const char domain[] = "machina-v3-seal";
    sha256_update(&s, (const unsigned char *)domain, sizeof(domain));
    uint64_t count = t->count > HEADER_TOKENS ? t->count - HEADER_TOKENS + 5 : 0;
    unsigned char buf[8];
    for (int b = 0; b < 8; b++) buf[b] = (unsigned char)(count >> (b * 8));
    sha256_update(&s, buf, 8);
    for (size_t i = 0; i < t->count; i++) {
        if (i >= 5 && i < HEADER_TOKENS) continue; /* the seal itself */
        uint64_t v = t->values[i];
        for (int b = 0; b < 8; b++) buf[b] = (unsigned char)(v >> (b * 8));
        sha256_update(&s, buf, 8);
    }
    unsigned char digest[32];
    sha256_final(&s, digest);
    for (int i = 0; i < 4; i++) {
        uint64_t v = 0;
        for (int b = 0; b < 8; b++) v = (v << 8) | digest[i * 8 + b];
        out[i] = v;
    }
}

/* Packed form: the same numbers, varint encoded, for distribution.
   Magic "MCH1", then each token as canonical unsigned LEB128.
   The parser is strict: non-canonical encodings, overlong varints,
   truncated data, and token floods are all rejected. */
static const unsigned char PACKED_MAGIC[4] = { 'M', 'C', 'H', '1' };

static bool is_packed(const char *src, size_t len) {
    return len >= 4 && memcmp(src, PACKED_MAGIC, 4) == 0;
}

static int unpack_tokens(const char *src, size_t len, Tokens *out) {
    memset(out, 0, sizeof(*out));
    size_t i = 4;
    while (i < len) {
        uint64_t value = 0;
        int shift = 0;
        size_t start = i;
        for (;;) {
            if (i >= len) return fail("E005: truncated packed program");
            unsigned char byte = (unsigned char)src[i++];
            if (shift == 63 && byte > 1) {
                return fail("E006: packed number too large");
            }
            value |= (uint64_t)(byte & 0x7f) << shift;
            if (!(byte & 0x80)) break;
            shift += 7;
            if (shift >= 70) return fail("E006: packed number too large");
        }
        /* Canonical form: the encoding must be the shortest one. */
        size_t encoded_len = i - start;
        size_t shortest = 1;
        for (uint64_t v = value; v >= 128; v >>= 7) shortest++;
        if (encoded_len != shortest) {
            return fail("E007: non-canonical packed number");
        }
        if (out->count >= MAX_TOKENS) {
            return fail("E004: more than %" PRIu64 " numbers; refusing",
                        MAX_TOKENS);
        }
        if (out->count == out->cap) {
            size_t ncap = out->cap ? out->cap * 2 : 256;
            out->values = xrealloc(out->values, ncap * sizeof(uint64_t));
            out->span_start = xrealloc(out->span_start, ncap * sizeof(size_t));
            out->span_end = xrealloc(out->span_end, ncap * sizeof(size_t));
            out->cap = ncap;
        }
        out->values[out->count] = value;
        out->span_start[out->count] = start;
        out->span_end[out->count] = i;
        out->count++;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Program representation                                              */
/* ------------------------------------------------------------------ */

typedef struct {
    uint64_t op;
    uint64_t ops[4];
    uint64_t *str;      /* PUSH_STRING codepoints */
    size_t str_len;
    size_t token_pos;   /* index of opcode token, for error messages */
} Instr;

typedef struct {
    uint64_t id;
    int param_count;
    int param_types[MAX_PARAMS];
    int local_count;
    int total_slots;
    int return_type;
    uint64_t effects;
    Instr *instrs;
    size_t instr_count;
    int max_depth;      /* set by the checker; sizes the VM stack */
    int *slot_types;    /* checker-proved type per slot, -1 unknown;
                           native emitters free owned locals by it */
} Function;

/* A record shape: numbered fields with fixed types, declared once.
   Like a struct in a checked language, but field names are numbers
   and the declaration is part of the sealed program. */
typedef struct {
    uint64_t id;
    int field_count;
    int field_types[MAX_FIELDS]; /* internal type codes */
} Shape;

typedef struct {
    uint64_t entry_id;
    uint64_t digest[4];
    Function *funcs;
    size_t func_count;
    Shape *shapes;
    size_t shape_count;
    Function **index;   /* open-addressing map from numeric id */
    size_t index_cap;
} Program;

static Shape *find_shape(Program *p, uint64_t id) {
    for (size_t i = 0; i < p->shape_count; i++) {
        if (p->shapes[i].id == id) return &p->shapes[i];
    }
    return NULL;
}

/* Source type token to internal type code, or -1 if invalid.
   Base types are 0-9; a record shape is 100 + shape id. */
static int resolve_type(Program *p, uint64_t token, bool allow_void) {
    if (token <= T_WINDOW) {
        if (token == T_VOID && !allow_void) return -1;
        return (int)token;
    }
    if (token >= RECORD_TYPE_TOKEN) {
        Shape *shape = find_shape(p, token - RECORD_TYPE_TOKEN);
        if (shape) return RECORD_TYPE_BASE + (int)(shape - p->shapes);
    }
    return -1;
}

/* Internal type code back to source token, for packing. */
static uint64_t type_token(Program *p, int code) {
    if (code >= RECORD_TYPE_BASE) {
        return RECORD_TYPE_TOKEN + p->shapes[code - RECORD_TYPE_BASE].id;
    }
    return (uint64_t)code;
}

/* Function ids are numbers, so lookup is a hash probe, never a scan.
   Performance guidance says replace loop scans with a map; here the
   map is tiny because identity is already numeric. */
static Function *find_function(Program *p, uint64_t id) {
    if (p->index) {
        size_t mask = p->index_cap - 1;
        size_t h = (size_t)(id * 2654435769ULL) & mask;
        while (p->index[h]) {
            if (p->index[h]->id == id) return p->index[h];
            h = (h + 1) & mask;
        }
        return NULL;
    }
    for (size_t i = 0; i < p->func_count; i++) {
        if (p->funcs[i].id == id) return &p->funcs[i];
    }
    return NULL;
}

static void build_function_index(Program *p) {
    size_t cap = 16;
    while (cap < p->func_count * 4) cap *= 2;
    p->index = xcalloc(cap, sizeof(Function *));
    p->index_cap = cap;
    size_t mask = cap - 1;
    for (size_t i = 0; i < p->func_count; i++) {
        size_t h = (size_t)(p->funcs[i].id * 2654435769ULL) & mask;
        while (p->index[h]) h = (h + 1) & mask;
        p->index[h] = &p->funcs[i];
    }
}

typedef struct {
    const Tokens *t;
    size_t pos;
} Parser;

static int next_token(Parser *p, uint64_t *out, const char *what) {
    if (p->pos >= p->t->count) {
        return fail("E010: program ended early; expected %s", what);
    }
    *out = p->t->values[p->pos++];
    return 0;
}

static int parse_program(const Tokens *t, Program *prog) {
    memset(prog, 0, sizeof(*prog));
    Parser p = { t, 0 };
    uint64_t v;

    if (next_token(&p, &v, "format number 1001") != 0) return -1;
    if (v != MACHINA_FORMAT) {
        return fail("E011: program must start with 1001, found %" PRIu64, v);
    }
    if (next_token(&p, &v, "language version") != 0) return -1;
    if (v != MACHINA_VERSION) {
        return fail("E012: unsupported Machina version %" PRIu64
                    "; this tool speaks version %" PRIu64, v,
                    (uint64_t)MACHINA_VERSION);
    }
    if (next_token(&p, &prog->entry_id, "entry function id") != 0) return -1;
    uint64_t func_count;
    if (next_token(&p, &func_count, "function count") != 0) return -1;
    if (func_count == 0 || func_count > MAX_FUNCTIONS) {
        return fail("E013: function count %" PRIu64 " out of range", func_count);
    }
    uint64_t shape_count;
    if (next_token(&p, &shape_count, "shape count") != 0) return -1;
    if (shape_count > MAX_SHAPES) {
        return fail("E028: shape count %" PRIu64 " out of range", shape_count);
    }
    for (int i = 0; i < 4; i++) {
        if (next_token(&p, &prog->digest[i], "seal digest") != 0) return -1;
    }

    prog->shapes = xcalloc(shape_count ? (size_t)shape_count : 1,
                           sizeof(Shape));
    prog->shape_count = (size_t)shape_count;
    for (size_t si = 0; si < prog->shape_count; si++) {
        Shape *shape = &prog->shapes[si];
        if (next_token(&p, &v, "shape begin 3001") != 0) return -1;
        if (v != SHAPE_BEGIN) {
            return fail("E029: expected 3001 to begin a shape, "
                        "found %" PRIu64 " at token %zu", v, p.pos - 1);
        }
        if (next_token(&p, &shape->id, "shape id") != 0) return -1;
        for (size_t k = 0; k < si; k++) {
            if (prog->shapes[k].id == shape->id) {
                return fail("E030: duplicate shape id %" PRIu64, shape->id);
            }
        }
        uint64_t fc;
        if (next_token(&p, &fc, "field count") != 0) return -1;
        if (fc == 0 || fc > MAX_FIELDS) {
            return fail("E031: shape %" PRIu64 " field count out of range",
                        shape->id);
        }
        shape->field_count = (int)fc;
        for (int i = 0; i < shape->field_count; i++) {
            if (next_token(&p, &v, "field type") != 0) return -1;
            shape->field_types[i] = (int)v; /* token, resolved below */
        }
    }
    for (size_t si = 0; si < prog->shape_count; si++) {
        Shape *shape = &prog->shapes[si];
        for (int i = 0; i < shape->field_count; i++) {
            int code = resolve_type(prog,
                                    (uint64_t)shape->field_types[i], false);
            if (code < 0) {
                return fail("E032: bad field type in shape %" PRIu64,
                            shape->id);
            }
            shape->field_types[i] = code;
        }
    }

    prog->funcs = xcalloc((size_t)func_count, sizeof(Function));
    if (!prog->funcs) return fail("out of memory");
    prog->func_count = (size_t)func_count;

    for (size_t fi = 0; fi < prog->func_count; fi++) {
        Function *fn = &prog->funcs[fi];
        if (next_token(&p, &v, "function begin 2001") != 0) return -1;
        if (v != FUNC_BEGIN) {
            return fail("E014: expected 2001 to begin a function, "
                        "found %" PRIu64 " at token %zu", v, p.pos - 1);
        }
        if (next_token(&p, &fn->id, "function id") != 0) return -1;
        for (size_t k = 0; k < fi; k++) {
            if (prog->funcs[k].id == fn->id) {
                return fail("E015: duplicate function id %" PRIu64, fn->id);
            }
        }
        uint64_t pc;
        if (next_token(&p, &pc, "parameter count") != 0) return -1;
        if (pc > MAX_PARAMS) {
            return fail("E016: function %" PRIu64 " has too many parameters",
                        fn->id);
        }
        fn->param_count = (int)pc;
        for (int i = 0; i < fn->param_count; i++) {
            if (next_token(&p, &v, "parameter type") != 0) return -1;
            int code = resolve_type(prog, v, false);
            if (code < 0) {
                return fail("E017: bad parameter type %" PRIu64
                            " in function %" PRIu64, v, fn->id);
            }
            fn->param_types[i] = code;
        }
        uint64_t lc;
        if (next_token(&p, &lc, "local count") != 0) return -1;
        if (lc > MAX_SLOTS || pc + lc > MAX_SLOTS) {
            return fail("E018: function %" PRIu64 " has too many locals",
                        fn->id);
        }
        fn->local_count = (int)lc;
        fn->total_slots = fn->param_count + fn->local_count;
        if (next_token(&p, &v, "return type") != 0) return -1;
        int rcode = resolve_type(prog, v, true);
        if (rcode < 0) {
            return fail("E019: bad return type %" PRIu64, v);
        }
        fn->return_type = rcode;
        if (next_token(&p, &fn->effects, "effect mask") != 0) return -1;
        if (fn->effects & ~EFFECTS_KNOWN) {
            return fail("E020: function %" PRIu64
                        " declares unknown effects %" PRIu64,
                        fn->id, fn->effects);
        }
        uint64_t ic;
        if (next_token(&p, &ic, "instruction count") != 0) return -1;
        if (ic == 0 || ic > MAX_INSTRUCTIONS) {
            return fail("E021: function %" PRIu64
                        " instruction count out of range", fn->id);
        }
        fn->instr_count = (size_t)ic;
        fn->instrs = xcalloc(fn->instr_count, sizeof(Instr));
        if (!fn->instrs) return fail("out of memory");

        for (size_t ii = 0; ii < fn->instr_count; ii++) {
            Instr *in = &fn->instrs[ii];
            in->token_pos = p.pos;
            if (next_token(&p, &in->op, "opcode") != 0) return -1;
            int oc = operand_count(in->op);
            if (oc == -2) {
                uint64_t near = nearest_opcode(in->op);
                return fail("E022: unknown opcode %" PRIu64
                            " in function %" PRIu64 " instruction %zu; "
                            "nearest valid number is %" PRIu64 " (%s)",
                            in->op, fn->id, ii, near,
                            opcode_name(near));
            }
            if (oc == -1) { /* PUSH_STRING */
                uint64_t slen;
                if (next_token(&p, &slen, "string length") != 0) return -1;
                if (slen > 100000) {
                    return fail("E023: string too long in function %"
                                PRIu64, fn->id);
                }
                in->str_len = (size_t)slen;
                in->str = xmalloc((in->str_len ? in->str_len : 1) *
                                 sizeof(uint64_t));
                if (!in->str) return fail("out of memory");
                for (size_t s = 0; s < in->str_len; s++) {
                    if (next_token(&p, &in->str[s], "string codepoint") != 0) {
                        return -1;
                    }
                    uint64_t cp = in->str[s];
                    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
                        return fail("E024: bad string codepoint %" PRIu64, cp);
                    }
                }
            } else {
                for (int o = 0; o < oc; o++) {
                    if (next_token(&p, &in->ops[o], "operand") != 0) return -1;
                }
            }
        }
        if (next_token(&p, &v, "function end 2999") != 0) return -1;
        if (v != FUNC_END) {
            return fail("E025: expected 2999 to end function %" PRIu64
                        ", found %" PRIu64, fn->id, v);
        }
    }
    if (p.pos != t->count) {
        return fail("E026: %" PRIu64 " extra numbers after the last function",
                    (uint64_t)(t->count - p.pos));
    }
    build_function_index(prog);
    if (!find_function(prog, prog->entry_id)) {
        return fail("E027: entry function %" PRIu64 " does not exist",
                    prog->entry_id);
    }
    return 0;
}

static void free_program(Program *p) {
    for (size_t i = 0; i < p->func_count; i++) {
        for (size_t j = 0; j < p->funcs[i].instr_count; j++) {
            free(p->funcs[i].instrs[j].str);
        }
        free(p->funcs[i].instrs);
        free(p->funcs[i].slot_types);
    }
    free(p->funcs);
    free(p->shapes);
    free(p->index);
    memset(p, 0, sizeof(*p));
}

/* ------------------------------------------------------------------ */
/* Checker. Strong checking: types, stack shape, definite            */
/* assignment, declared effects, and call contracts are all verified  */
/* before the program is allowed to run.                               */
/* ------------------------------------------------------------------ */

/* Checker state is packed, because numbers are small: one byte per
   stack entry (a type code) and two bytes per local slot (type code
   plus an assigned/held bit). A state per instruction stays cheap
   even for large functions with many slots. */
typedef struct {
    bool visited;
    int depth;
    int stack_cap;     /* allocated size of stack, grows with depth */
    uint8_t *stack;    /* type codes, sized by actual depth */
    int64_t *consts;   /* known constant per stack entry, if known */
    uint8_t *known;
    uint16_t *locals;  /* total_slots: type | (assigned ? 256 : 0) */
    int64_t *local_consts;
    uint8_t *local_known;
} CheckState;

static int slot_type(const CheckState *s, int i) {
    return s->locals[i] & 255;
}
static bool slot_assigned(const CheckState *s, int i) {
    return (s->locals[i] & 256) != 0;
}
static void slot_set_type(CheckState *s, int i, int t) {
    s->locals[i] = (uint16_t)((s->locals[i] & 256) | (t & 255));
}
static void slot_set_assigned(CheckState *s, int i, bool held) {
    s->locals[i] = held ? (uint16_t)(s->locals[i] | 256)
                        : (uint16_t)(s->locals[i] & ~256);
}

static int g_warnings;

static int check_fail(Function *fn, size_t pc, const char *fmt, ...) {
    char msg[384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    return fail("function %" PRIu64 " instruction %zu (%s): %s",
                fn->id, pc, opcode_name(fn->instrs[pc].op), msg);
}

static void state_init(CheckState *s, Function *fn) {
    s->visited = false;
    s->depth = 0;
    s->stack_cap = 0;
    s->stack = NULL;
    s->consts = NULL;
    s->known = NULL;
    s->locals = xcalloc((size_t)(fn->total_slots ? fn->total_slots : 1),
                        sizeof(uint16_t));
    s->local_consts = xcalloc(
        (size_t)(fn->total_slots ? fn->total_slots : 1), sizeof(int64_t));
    s->local_known = xcalloc(
        (size_t)(fn->total_slots ? fn->total_slots : 1), 1);
}

/* Grow the type stack only as deep as the program actually goes.
   A 50001-instruction program with depth 1 must not allocate a
   1024-deep stack for every instruction. */
static void state_ensure_stack(CheckState *s, int need) {
    if (need <= s->stack_cap) return;
    int cap = s->stack_cap ? s->stack_cap : 4;
    while (cap < need) cap *= 2;
    s->stack = xrealloc(s->stack, (size_t)cap);
    s->consts = xrealloc(s->consts, (size_t)cap * sizeof(int64_t));
    s->known = xrealloc(s->known, (size_t)cap);
    s->stack_cap = cap;
}

static void state_copy(CheckState *dst, const CheckState *src, Function *fn) {
    dst->depth = src->depth;
    state_ensure_stack(dst, src->depth);
    if (src->depth > 0) {
        memcpy(dst->stack, src->stack, (size_t)src->depth);
        memcpy(dst->consts, src->consts,
               (size_t)src->depth * sizeof(int64_t));
        memcpy(dst->known, src->known, (size_t)src->depth);
    }
    memcpy(dst->locals, src->locals,
           (size_t)fn->total_slots * sizeof(uint16_t));
    memcpy(dst->local_consts, src->local_consts,
           (size_t)fn->total_slots * sizeof(int64_t));
    memcpy(dst->local_known, src->local_known,
           (size_t)fn->total_slots);
}

/* Merge src into dst. Returns 1 if dst changed, 0 if same, -1 on error. */
static int state_merge(CheckState *dst, const CheckState *src,
                       Function *fn, size_t pc) {
    if (!dst->visited) {
        state_copy(dst, src, fn);
        dst->visited = true;
        return 1;
    }
    if (dst->depth != src->depth) {
        return check_fail(fn, pc,
            "E101: stack depth disagrees between paths (%d vs %d)",
            dst->depth, src->depth);
    }
    for (int i = 0; i < dst->depth; i++) {
        if (dst->stack[i] != src->stack[i]) {
            return check_fail(fn, pc,
                "E102: stack type disagrees between paths at slot %d "
                "(%s vs %s)", i, type_name(dst->stack[i]),
                type_name(src->stack[i]));
        }
    }
    int changed = 0;
    for (int i = 0; i < dst->depth; i++) {
        bool both = dst->known[i] && src->known[i] &&
                    dst->consts[i] == src->consts[i];
        if (dst->known[i] != both) { dst->known[i] = both; changed = 1; }
    }
    for (int i = 0; i < fn->total_slots; i++) {
        bool both_known = dst->local_known[i] && src->local_known[i] &&
                          dst->local_consts[i] == src->local_consts[i];
        if (dst->local_known[i] != both_known) {
            dst->local_known[i] = both_known;
            changed = 1;
        }
        if (slot_type(dst, i) != T_VOID && slot_type(src, i) != T_VOID &&
            slot_type(dst, i) != slot_type(src, i)) {
            return check_fail(fn, pc,
                "E103: local %d has type %s on one path and %s on another",
                i, type_name(slot_type(dst, i)),
                type_name(slot_type(src, i)));
        }
        if (slot_type(dst, i) == T_VOID && slot_type(src, i) != T_VOID) {
            slot_set_type(dst, i, slot_type(src, i));
            changed = 1;
        }
        int known = slot_type(dst, i) != T_VOID ? slot_type(dst, i)
                                                 : slot_type(src, i);
        if (is_owned(known)) {
            /* Ownership must agree on every path: a slot that holds an
               owned value on one path and is empty on another would
               leak on one path or double-free on the other. */
            if (slot_assigned(dst, i) != slot_assigned(src, i)) {
                return check_fail(fn, pc,
                    "E213: owned local %d is held on one path and "
                    "moved or dropped on another; make both paths agree",
                    i);
            }
        } else {
            bool both = slot_assigned(dst, i) && slot_assigned(src, i);
            if (slot_assigned(dst, i) != both) {
                slot_set_assigned(dst, i, both); changed = 1;
            }
        }
    }
    return changed;
}

#define CPUSH(t) do { \
    if (work.depth >= MAX_STACK) \
        return check_fail(fn, pc, "E110: stack deeper than %d", MAX_STACK); \
    state_ensure_stack(&work, work.depth + 1); \
    work.known[work.depth] = 0; \
    work.stack[work.depth++] = (t); \
    if (work.depth > fn->max_depth) fn->max_depth = work.depth; \
} while (0)

#define CPOP(var) do { \
    if (work.depth <= 0) \
        return check_fail(fn, pc, "E111: stack underflow"); \
    var = work.stack[--work.depth]; \
} while (0)

/* Does this type hold a linear file, directly or inside a record?
   Such a value cannot be copied or discarded either. */
static bool type_holds_linear(Program *prog, int t, bool *seen) {
    if (is_linear(t)) return true;
    if (t < RECORD_TYPE_BASE) return false;
    int idx = t - RECORD_TYPE_BASE;
    if (seen[idx]) return false;
    seen[idx] = true;
    Shape *shape = &prog->shapes[idx];
    for (int i = 0; i < shape->field_count; i++) {
        if (type_holds_linear(prog, shape->field_types[i], seen)) {
            return true;
        }
    }
    return false;
}

static bool holds_linear(Program *prog, int t) {
    bool seen[MAX_SHAPES] = { false };
    return type_holds_linear(prog, t, seen);
}

static int require_effect(Function *fn, size_t pc, uint64_t effect,
                          const char *name) {
    if (!(fn->effects & effect)) {
        return check_fail(fn, pc,
            "E120: uses %s but the function does not declare effect %"
            PRIu64, name, effect);
    }
    return 0;
}

/* At RETURN or HALT every owned local must already be moved out or
   dropped. Anything still held would leak, so it is a check error. */
static int check_no_owned_held(Function *fn, size_t pc, CheckState *work) {
    for (int i = 0; i < fn->total_slots; i++) {
        if (slot_assigned(work, i) && is_owned(slot_type(work, i))) {
            return check_fail(fn, pc,
                "E212: owned local %d (%s) is still held here; move it "
                "out, return it, or DROP_LOCAL (404) it first",
                i, type_name(slot_type(work, i)));
        }
    }
    return 0;
}

static int check_function(Program *prog, Function *fn, bool is_entry) {
    fn->max_depth = 0;
    size_t n = fn->instr_count;
    CheckState *states = xcalloc(n, sizeof(CheckState));
    if (!states) return fail("out of memory");
    for (size_t i = 0; i < n; i++) state_init(&states[i], fn);

    CheckState work;
    state_init(&work, fn);
    for (int i = 0; i < fn->param_count; i++) {
        slot_set_type(&work, i, fn->param_types[i]);
        slot_set_assigned(&work, i, true);
    }
    states[0].visited = true;
    state_copy(&states[0], &work, fn);

    size_t *queue = xmalloc((n * 4 + 16) * sizeof(size_t));
    size_t qcap = n * 4 + 16, qhead = 0, qtail = 0;
    if (!queue) return fail("out of memory");
    queue[qtail++] = 0;
    bool saw_exit = false;
    int rc = -1;

    while (qhead < qtail) {
        size_t pc = queue[qhead++];
        Instr *in = &fn->instrs[pc];
        state_copy(&work, &states[pc], fn);
        size_t succ[2];
        int nsucc = 0;
        bool falls_through = true;
        int a, b, c;
        bool top_known = work.depth >= 1 && work.known[work.depth - 1];
        int64_t top_val = top_known ? work.consts[work.depth - 1] : 0;
        bool second_known = work.depth >= 2 && work.known[work.depth - 2];
        int64_t second_val = second_known
                                 ? work.consts[work.depth - 2] : 0;

        switch (in->op) {
            case OP_PUSH_INT:
                if (in->ops[0] > 1)
                    { check_fail(fn, pc, "E130: sign must be 0 or 1"); goto done; }
                if (in->ops[1] > 9223372036854775807ULL)
                    { check_fail(fn, pc, "E131: integer magnitude too large"); goto done; }
                CPUSH(T_INT);
                work.known[work.depth - 1] = 1;
                work.consts[work.depth - 1] =
                    in->ops[0] ? -(int64_t)in->ops[1]
                               : (int64_t)in->ops[1];
                break;
            case OP_PUSH_FLOAT:
                if (in->ops[0] > 1)
                    { check_fail(fn, pc, "E130: sign must be 0 or 1"); goto done; }
                if (in->ops[2] > 18)
                    { check_fail(fn, pc, "E132: float scale above 18"); goto done; }
                CPUSH(T_FLOAT); break;
            case OP_PUSH_BOOL:
                if (in->ops[0] > 1)
                    { check_fail(fn, pc, "E133: bool must be 0 or 1"); goto done; }
                CPUSH(T_BOOL);
                work.known[work.depth - 1] = 1;
                work.consts[work.depth - 1] = (int64_t)in->ops[0];
                break;
            case OP_PUSH_STRING: CPUSH(T_STRING); break;
            case OP_POP:
                CPOP(a);
                if (holds_linear(prog, a)) {
                    check_fail(fn, pc, "E228: a %s is linear; close "
                        "it explicitly, do not POP it",
                        type_name(a));
                    goto done;
                }
                break;
            case OP_DUP:
                if (work.depth <= 0)
                    { check_fail(fn, pc, "E111: stack underflow"); goto done; }
                a = work.stack[work.depth - 1];
                if (is_owned(a)) {
                    check_fail(fn, pc, "E210: DUP cannot copy an owned "
                        "%s; use CLONE (108) to pay for a copy, or move "
                        "the one owner", type_name(a)); goto done;
                }
                CPUSH(a);
                work.known[work.depth - 1] = top_known;
                work.consts[work.depth - 1] = top_val;
                break;
            case OP_CLONE:
                if (work.depth <= 0)
                    { check_fail(fn, pc, "E111: stack underflow"); goto done; }
                a = work.stack[work.depth - 1];
                if (holds_linear(prog, a)) {
                    check_fail(fn, pc, "E229: a %s is linear and "
                        "cannot be cloned", type_name(a));
                    goto done;
                }
                if (!is_owned(a)) {
                    check_fail(fn, pc, "E211: CLONE is for owned values; "
                        "use DUP (106) for %s", type_name(a));
                    goto done;
                }
                CPUSH(a); break;
            case OP_SWAP:
                if (work.depth < 2)
                    { check_fail(fn, pc, "E111: stack underflow"); goto done; }
                a = work.stack[work.depth - 1];
                work.stack[work.depth - 1] = work.stack[work.depth - 2];
                work.stack[work.depth - 2] = a;
                work.known[work.depth - 1] = second_known;
                work.consts[work.depth - 1] = second_val;
                work.known[work.depth - 2] = top_known;
                work.consts[work.depth - 2] = top_val;
                break;
            case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
                CPOP(b); CPOP(a);
                if (a != b || (a != T_INT && a != T_FLOAT)) {
                    check_fail(fn, pc, "E140: arithmetic needs two ints or "
                        "two floats, got %s and %s",
                        type_name(a), type_name(b)); goto done;
                }
                if (in->op == OP_MOD && a != T_INT) {
                    check_fail(fn, pc, "E141: MOD is int only"); goto done;
                }
                if ((in->op == OP_DIV || in->op == OP_MOD) &&
                    a == T_INT && top_known && top_val == 0) {
                    check_fail(fn, pc, "E251: division by a literal "
                        "zero"); goto done;
                }
                CPUSH(a);
                if (a == T_INT && second_known && top_known) {
                    __int128 r = 0;
                    bool ok = true;
                    switch (in->op) {
                        case OP_ADD: r = (__int128)second_val + top_val; break;
                        case OP_SUB: r = (__int128)second_val - top_val; break;
                        case OP_MUL: r = (__int128)second_val * top_val; break;
                        case OP_DIV:
                            if (top_val == 0) ok = false;
                            else r = second_val / top_val;
                            break;
                        default:
                            if (top_val == 0) ok = false;
                            else r = second_val % top_val;
                            break;
                    }
                    if (ok && r >= INT64_MIN && r <= INT64_MAX) {
                        work.known[work.depth - 1] = 1;
                        work.consts[work.depth - 1] = (int64_t)r;
                    }
                }
                break;
            case OP_NEG:
                CPOP(a);
                if (a != T_INT && a != T_FLOAT) {
                    check_fail(fn, pc, "E140: NEG needs a number"); goto done;
                }
                CPUSH(a); break;
            case OP_EQ: case OP_NE:
                CPOP(b); CPOP(a);
                if (a != b || a == T_ARRAY || a == T_BUILDER || a == T_FILE ||
                    a == T_MAP || a == T_FARRAY || a == T_FRAMEBUFFER ||
                    a == T_WINDOW ||
                    a >= RECORD_TYPE_BASE) {
                    check_fail(fn, pc, "E142: equality needs two values of "
                        "the same non-array type"); goto done;
                }
                CPUSH(T_BOOL);
                if (second_known && top_known) {
                    work.known[work.depth - 1] = 1;
                    work.consts[work.depth - 1] =
                        (second_val == top_val) == (in->op == OP_EQ);
                }
                break;
            case OP_LT: case OP_LE: case OP_GT: case OP_GE:
                CPOP(b); CPOP(a);
                if (a != b || (a != T_INT && a != T_FLOAT)) {
                    check_fail(fn, pc, "E143: comparison needs two ints or "
                        "two floats"); goto done;
                }
                CPUSH(T_BOOL);
                if (a == T_INT && second_known && top_known) {
                    bool r = in->op == OP_LT ? second_val < top_val
                           : in->op == OP_LE ? second_val <= top_val
                           : in->op == OP_GT ? second_val > top_val
                                             : second_val >= top_val;
                    work.known[work.depth - 1] = 1;
                    work.consts[work.depth - 1] = r;
                }
                break;
            case OP_AND: case OP_OR:
                CPOP(b); CPOP(a);
                if (a != T_BOOL || b != T_BOOL) {
                    check_fail(fn, pc, "E144: logic needs two bools");
                    goto done;
                }
                CPUSH(T_BOOL);
                if (second_known && top_known) {
                    work.known[work.depth - 1] = 1;
                    work.consts[work.depth - 1] =
                        in->op == OP_AND ? (second_val && top_val)
                                         : (second_val || top_val);
                }
                break;
            case OP_NOT:
                CPOP(a);
                if (a != T_BOOL) {
                    check_fail(fn, pc, "E144: NOT needs a bool"); goto done;
                }
                CPUSH(T_BOOL);
                if (top_known) {
                    work.known[work.depth - 1] = 1;
                    work.consts[work.depth - 1] = !top_val;
                }
                break;
            case OP_LOAD: {
                uint64_t slot = in->ops[0];
                if (slot >= (uint64_t)fn->total_slots) {
                    check_fail(fn, pc, "E150: local %" PRIu64
                        " does not exist", slot); goto done;
                }
                if (!slot_assigned(&work, (int)slot)) {
                    if (is_owned(slot_type(&work, (int)slot))) {
                        check_fail(fn, pc, "E214: owned local %" PRIu64
                            " was already moved or dropped; store a new "
                            "value or CLONE before moving", slot);
                    } else {
                        check_fail(fn, pc, "E151: local %" PRIu64
                            " may be read before it is written", slot);
                    }
                    goto done;
                }
                a = slot_type(&work, (int)slot);
                /* Loading an owned value moves it: the slot is empty
                   until something is stored again. Copy types stay. */
                if (is_owned(a)) slot_set_assigned(&work, (int)slot, false);
                CPUSH(a);
                work.known[work.depth - 1] = work.local_known[slot];
                work.consts[work.depth - 1] = work.local_consts[slot];
                break;
            }
            case OP_DROP_LOCAL: {
                uint64_t slot = in->ops[0];
                if (slot >= (uint64_t)fn->total_slots) {
                    check_fail(fn, pc, "E150: local %" PRIu64
                        " does not exist", slot); goto done;
                }
                if (!slot_assigned(&work, (int)slot)) {
                    check_fail(fn, pc, "E214: local %" PRIu64
                        " holds nothing to drop", slot); goto done;
                }
                slot_set_assigned(&work, (int)slot, false);
                break;
            }
            case OP_STORE: {
                uint64_t slot = in->ops[0];
                if (slot >= (uint64_t)fn->total_slots) {
                    check_fail(fn, pc, "E150: local %" PRIu64
                        " does not exist", slot); goto done;
                }
                CPOP(a);
                if (slot_type(&work, (int)slot) != T_VOID &&
                    slot_type(&work, (int)slot) != a) {
                    check_fail(fn, pc, "E152: local %" PRIu64 " is %s, "
                        "cannot store %s", slot,
                        type_name(slot_type(&work, (int)slot)), type_name(a));
                    goto done;
                }
                slot_set_type(&work, (int)slot, a);
                slot_set_assigned(&work, (int)slot, true);
                work.local_known[slot] = top_known;
                work.local_consts[slot] = top_val;
                break;
            }
            case OP_JMP:
                if (in->ops[0] >= n) {
                    check_fail(fn, pc, "E160: jump target %" PRIu64
                        " outside the function", in->ops[0]); goto done;
                }
                succ[nsucc++] = (size_t)in->ops[0];
                falls_through = false;
                break;
            case OP_JMP_IF_FALSE:
                if (in->ops[0] >= n) {
                    check_fail(fn, pc, "E160: jump target %" PRIu64
                        " outside the function", in->ops[0]); goto done;
                }
                CPOP(a);
                if (a != T_BOOL) {
                    check_fail(fn, pc, "E161: conditional jump needs a bool");
                    goto done;
                }
                succ[nsucc++] = (size_t)in->ops[0];
                break;
            case OP_CALL: {
                Function *callee = find_function(prog, in->ops[0]);
                if (!callee) {
                    check_fail(fn, pc, "E170: call to unknown function %"
                        PRIu64, in->ops[0]); goto done;
                }
                if (in->ops[1] != (uint64_t)callee->param_count) {
                    check_fail(fn, pc, "E171: function %" PRIu64 " takes %d "
                        "arguments, call gives %" PRIu64,
                        callee->id, callee->param_count, in->ops[1]);
                    goto done;
                }
                if ((callee->effects & ~fn->effects) != 0) {
                    check_fail(fn, pc, "E172: function %" PRIu64 " uses "
                        "effects %" PRIu64 " which the caller does not "
                        "declare", callee->id,
                        callee->effects & ~fn->effects);
                    goto done;
                }
                if (work.depth < callee->param_count) {
                    check_fail(fn, pc, "E111: stack underflow"); goto done;
                }
                for (int i = 0; i < callee->param_count; i++) {
                    int got = work.stack[work.depth - callee->param_count + i];
                    if (got != callee->param_types[i]) {
                        check_fail(fn, pc, "E173: argument %d of function %"
                            PRIu64 " must be %s, got %s", i, callee->id,
                            type_name(callee->param_types[i]),
                            type_name(got));
                        goto done;
                    }
                }
                work.depth -= callee->param_count;
                if (callee->return_type != T_VOID) CPUSH(callee->return_type);
                break;
            }
            case OP_RETURN:
                if (fn->return_type == T_VOID) {
                    if (work.depth != 0) {
                        check_fail(fn, pc, "E180: void function returns "
                            "with %d values left on the stack", work.depth);
                        goto done;
                    }
                } else {
                    if (work.depth != 1 ||
                        work.stack[0] != fn->return_type) {
                        check_fail(fn, pc, "E181: function must return "
                            "exactly one %s", type_name(fn->return_type));
                        goto done;
                    }
                }
                if (check_no_owned_held(fn, pc, &work) != 0) goto done;
                saw_exit = true;
                falls_through = false;
                break;
            case OP_HALT:
                if (!is_entry) {
                    check_fail(fn, pc, "E182: HALT is allowed only in the "
                        "entry function"); goto done;
                }
                if (work.depth != 0) {
                    check_fail(fn, pc, "E183: HALT with values on the stack");
                    goto done;
                }
                if (check_no_owned_held(fn, pc, &work) != 0) goto done;
                saw_exit = true;
                falls_through = false;
                break;
            case OP_ARRAY_NEW:
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E190: array length must be int");
                    goto done;
                }
                CPUSH(T_ARRAY); break;
            case OP_ARRAY_GET:
                CPOP(b); CPOP(a);
                if (a != T_ARRAY || b != T_INT) {
                    check_fail(fn, pc, "E191: ARRAY_GET needs array, int");
                    goto done;
                }
                CPUSH(T_ARRAY); CPUSH(T_INT); break;
            case OP_ARRAY_SET:
                CPOP(c); CPOP(b); CPOP(a);
                if (a != T_ARRAY || b != T_INT || c != T_INT) {
                    check_fail(fn, pc, "E192: ARRAY_SET needs array, int, int");
                    goto done;
                }
                CPUSH(T_ARRAY); break;
            case OP_ARRAY_LEN:
                CPOP(a);
                if (a != T_ARRAY) {
                    check_fail(fn, pc, "E193: ARRAY_LEN needs an array");
                    goto done;
                }
                CPUSH(T_ARRAY); CPUSH(T_INT); break;
            case OP_STRING_LEN:
                CPOP(a);
                if (a != T_STRING) {
                    check_fail(fn, pc, "E194: STRING_LEN needs a string");
                    goto done;
                }
                CPUSH(T_STRING); CPUSH(T_INT); break;
            case OP_STRING_GET:
                CPOP(b); CPOP(a);
                if (a != T_STRING || b != T_INT) {
                    check_fail(fn, pc, "E195: STRING_GET needs string, int");
                    goto done;
                }
                CPUSH(T_STRING); CPUSH(T_INT); break;
            case OP_STRING_CONCAT:
                CPOP(b); CPOP(a);
                if (a != T_STRING || b != T_STRING) {
                    check_fail(fn, pc, "E215: STRING_CONCAT needs two "
                        "strings"); goto done;
                }
                CPUSH(T_STRING); break;
            case OP_STRING_PUSH:
                CPOP(b); CPOP(a);
                if (a != T_STRING || b != T_INT) {
                    check_fail(fn, pc, "E216: STRING_PUSH needs string, "
                        "codepoint int"); goto done;
                }
                CPUSH(T_STRING); break;
            case OP_INT_TO_STRING:
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E217: INT_TO_STRING needs an int");
                    goto done;
                }
                CPUSH(T_STRING); break;
            case OP_BUILDER_NEW:
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E218: BUILDER_NEW needs an int "
                        "capacity"); goto done;
                }
                CPUSH(T_BUILDER); break;
            case OP_BUILDER_PUSH_STRING:
                CPOP(b); CPOP(a);
                if (a != T_BUILDER || b != T_STRING) {
                    check_fail(fn, pc, "E219: BUILDER_PUSH_STRING needs "
                        "builder, string"); goto done;
                }
                CPUSH(T_BUILDER); CPUSH(T_STRING); break;
            case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
                CPOP(b); CPOP(a);
                if (a != T_BUILDER || b != T_INT) {
                    check_fail(fn, pc, "E220: builder push needs builder, "
                        "int"); goto done;
                }
                CPUSH(T_BUILDER); break;
            case OP_BUILDER_FINISH:
                CPOP(a);
                if (a != T_BUILDER) {
                    check_fail(fn, pc, "E221: BUILDER_FINISH needs a "
                        "builder"); goto done;
                }
                CPUSH(T_STRING); break;
            case OP_RECORD_NEW: {
                Shape *shape = find_shape(prog, in->ops[0]);
                if (!shape) {
                    check_fail(fn, pc, "E222: unknown shape %" PRIu64,
                        in->ops[0]); goto done;
                }
                if (work.depth < shape->field_count) {
                    check_fail(fn, pc, "E111: stack underflow"); goto done;
                }
                for (int i = 0; i < shape->field_count; i++) {
                    int got = work.stack[work.depth - shape->field_count + i];
                    if (got != shape->field_types[i]) {
                        check_fail(fn, pc, "E223: field %d of shape %"
                            PRIu64 " must be %s, got %s", i, shape->id,
                            type_name(shape->field_types[i]),
                            type_name(got));
                        goto done;
                    }
                }
                work.depth -= shape->field_count;
                CPUSH(RECORD_TYPE_BASE + (int)(shape - prog->shapes));
                break;
            }
            case OP_RECORD_GET: case OP_RECORD_SET: {
                if (work.depth < 1) {
                    check_fail(fn, pc, "E111: stack underflow"); goto done;
                }
                int rec = in->op == OP_RECORD_GET
                              ? work.stack[work.depth - 1]
                              : (work.depth >= 2
                                     ? work.stack[work.depth - 2] : -1);
                if (rec < RECORD_TYPE_BASE) {
                    check_fail(fn, pc, "E224: record operation needs a "
                        "record"); goto done;
                }
                Shape *shape = &prog->shapes[rec - RECORD_TYPE_BASE];
                if (in->ops[0] >= (uint64_t)shape->field_count) {
                    check_fail(fn, pc, "E225: shape %" PRIu64 " has no "
                        "field %" PRIu64, shape->id, in->ops[0]);
                    goto done;
                }
                int field_type = shape->field_types[in->ops[0]];
                if (in->op == OP_RECORD_GET) {
                    if (is_owned(field_type)) {
                        check_fail(fn, pc, "E226: field %" PRIu64 " is "
                            "owned; RECORD_SPLIT (623) moves it out, "
                            "RECORD_GET only copies copy fields",
                            in->ops[0]);
                        goto done;
                    }
                    CPUSH(field_type);
                } else {
                    if (is_linear(field_type)) {
                        check_fail(fn, pc, "E228: field %" PRIu64 " is "
                            "linear; split the record and close it "
                            "explicitly", in->ops[0]);
                        goto done;
                    }
                    CPOP(a); CPOP(b);
                    if (a != field_type) {
                        check_fail(fn, pc, "E227: field %" PRIu64 " of "
                            "shape %" PRIu64 " must be %s, got %s",
                            in->ops[0], shape->id, type_name(field_type),
                            type_name(a));
                        goto done;
                    }
                    CPUSH(rec);
                }
                break;
            }
            case OP_RECORD_SPLIT: {
                CPOP(a);
                if (a < RECORD_TYPE_BASE) {
                    check_fail(fn, pc, "E224: RECORD_SPLIT needs a record");
                    goto done;
                }
                Shape *shape = &prog->shapes[a - RECORD_TYPE_BASE];
                for (int i = 0; i < shape->field_count; i++) {
                    CPUSH(shape->field_types[i]);
                }
                break;
            }
            case OP_ARRAY_PUSH:
                CPOP(b); CPOP(a);
                if (a != T_ARRAY || b != T_INT) {
                    check_fail(fn, pc, "E234: ARRAY_PUSH needs array, "
                        "int"); goto done;
                }
                CPUSH(T_ARRAY); break;
            case OP_ARRAY_POP:
                if (work.depth < 1 || work.stack[work.depth - 1] != T_ARRAY) {
                    check_fail(fn, pc, "E235: ARRAY_POP needs an array");
                    goto done;
                }
                CPUSH(T_INT); CPUSH(T_BOOL); break;
            case OP_ARRAY_SORT:
                if (work.depth < 1 || work.stack[work.depth - 1] != T_ARRAY) {
                    check_fail(fn, pc, "E236: ARRAY_SORT needs an array");
                    goto done;
                }
                break;
            case OP_MAP_NEW:
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E237: MAP_NEW needs an int "
                        "capacity"); goto done;
                }
                CPUSH(T_MAP); break;
            case OP_MAP_PUT:
                if (work.depth < 3 ||
                    work.stack[work.depth - 3] != T_MAP ||
                    work.stack[work.depth - 2] != T_STRING ||
                    work.stack[work.depth - 1] != T_INT) {
                    check_fail(fn, pc, "E238: MAP_PUT needs map, key "
                        "string, value int"); goto done;
                }
                CPOP(a);
                CPUSH(T_BOOL); break;
            case OP_MAP_GET: case OP_MAP_REMOVE:
                if (work.depth < 2 ||
                    work.stack[work.depth - 2] != T_MAP ||
                    work.stack[work.depth - 1] != T_STRING) {
                    check_fail(fn, pc, "E239: map operation needs map, "
                        "key string"); goto done;
                }
                if (in->op == OP_MAP_GET) CPUSH(T_INT);
                CPUSH(T_BOOL); break;
            case OP_MAP_LEN:
                if (work.depth < 1 || work.stack[work.depth - 1] != T_MAP) {
                    check_fail(fn, pc, "E240: MAP_LEN needs a map");
                    goto done;
                }
                CPUSH(T_INT); break;
            case OP_FARRAY_NEW:
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E241: FARRAY_NEW needs an int "
                        "length"); goto done;
                }
                CPUSH(T_FARRAY); break;
            case OP_FARRAY_GET:
                CPOP(b);
                if (work.depth < 1 ||
                    work.stack[work.depth - 1] != T_FARRAY || b != T_INT) {
                    check_fail(fn, pc, "E242: FARRAY_GET needs float "
                        "array, int"); goto done;
                }
                CPUSH(T_FLOAT); break;
            case OP_FARRAY_SET:
                CPOP(c); CPOP(b);
                if (work.depth < 1 ||
                    work.stack[work.depth - 1] != T_FARRAY ||
                    b != T_INT || c != T_FLOAT) {
                    check_fail(fn, pc, "E243: FARRAY_SET needs float "
                        "array, int, float"); goto done;
                }
                break;
            case OP_FARRAY_LEN:
                if (work.depth < 1 ||
                    work.stack[work.depth - 1] != T_FARRAY) {
                    check_fail(fn, pc, "E244: FARRAY_LEN needs a float "
                        "array"); goto done;
                }
                CPUSH(T_INT); break;
            case OP_FARRAY_PUSH:
                CPOP(b); CPOP(a);
                if (a != T_FARRAY || b != T_FLOAT) {
                    check_fail(fn, pc, "E245: FARRAY_PUSH needs float "
                        "array, float"); goto done;
                }
                CPUSH(T_FARRAY); break;
            case OP_FARRAY_POP:
                if (work.depth < 1 ||
                    work.stack[work.depth - 1] != T_FARRAY) {
                    check_fail(fn, pc, "E246: FARRAY_POP needs a float "
                        "array"); goto done;
                }
                CPUSH(T_FLOAT); CPUSH(T_BOOL); break;

            case OP_GFX_NEW:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                CPOP(b); CPOP(a);
                if (a != T_INT || b != T_INT) {
                    check_fail(fn, pc, "E254: GFX_NEW needs width int, "
                        "height int"); goto done;
                }
                CPUSH(T_FRAMEBUFFER); CPUSH(T_BOOL); break;
            case OP_GFX_CLEAR: case OP_GFX_SET: case OP_GFX_RECT:
            case OP_GFX_LINE: case OP_GFX_DISC: {
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                int nargs = in->op == OP_GFX_CLEAR ? 1 :
                            in->op == OP_GFX_SET ? 3 :
                            in->op == OP_GFX_DISC ? 4 : 5;
                if (work.depth < nargs + 1 ||
                    work.stack[work.depth - nargs - 1] !=
                        T_FRAMEBUFFER) {
                    check_fail(fn, pc, "E255: %s needs a framebuffer "
                        "below %d int argument(s)",
                        opcode_name(in->op), nargs); goto done;
                }
                for (int i = 0; i < nargs; i++) {
                    if (work.stack[work.depth - nargs + i] != T_INT) {
                        check_fail(fn, pc, "E255: %s needs a "
                            "framebuffer below %d int argument(s)",
                            opcode_name(in->op), nargs); goto done;
                    }
                }
                work.depth -= nargs;
                break;
            }
            case OP_GFX_GET:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (work.depth < 3 ||
                    work.stack[work.depth - 3] != T_FRAMEBUFFER ||
                    work.stack[work.depth - 2] != T_INT ||
                    work.stack[work.depth - 1] != T_INT) {
                    check_fail(fn, pc, "E256: GFX_GET needs "
                        "framebuffer, x int, y int"); goto done;
                }
                work.depth -= 2;
                CPUSH(T_INT); break;
            case OP_GFX_WIDTH: case OP_GFX_HEIGHT:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (work.depth < 1 ||
                    work.stack[work.depth - 1] != T_FRAMEBUFFER) {
                    check_fail(fn, pc, "E257: %s needs a framebuffer",
                        opcode_name(in->op)); goto done;
                }
                CPUSH(T_INT); break;
            case OP_GFX_SAVE_PPM:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (require_effect(fn, pc, E_FILE, "files") != 0)
                    goto done;
                if (work.depth < 2 ||
                    work.stack[work.depth - 2] != T_FRAMEBUFFER ||
                    work.stack[work.depth - 1] != T_STRING) {
                    check_fail(fn, pc, "E258: GFX_SAVE_PPM needs "
                        "framebuffer, path string"); goto done;
                }
                CPUSH(T_BOOL); break;
            case OP_GFX_BLIT:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (work.depth < 4 ||
                    work.stack[work.depth - 4] != T_FRAMEBUFFER ||
                    work.stack[work.depth - 3] != T_FRAMEBUFFER ||
                    work.stack[work.depth - 2] != T_INT ||
                    work.stack[work.depth - 1] != T_INT) {
                    check_fail(fn, pc, "E259: GFX_BLIT needs "
                        "destination framebuffer, source framebuffer, "
                        "x int, y int"); goto done;
                }
                work.depth -= 2;
                break;
            case OP_GFX_WINDOW_OPEN:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (work.depth < 3 ||
                    work.stack[work.depth - 3] != T_STRING ||
                    work.stack[work.depth - 2] != T_INT ||
                    work.stack[work.depth - 1] != T_INT) {
                    check_fail(fn, pc, "E260: GFX_WINDOW_OPEN needs "
                        "title string, width int, height int");
                    goto done;
                }
                work.depth -= 2;
                CPUSH(T_WINDOW); CPUSH(T_BOOL); break;
            case OP_GFX_PRESENT:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (work.depth < 2 ||
                    work.stack[work.depth - 2] != T_WINDOW ||
                    work.stack[work.depth - 1] != T_FRAMEBUFFER) {
                    check_fail(fn, pc, "E261: GFX_PRESENT needs "
                        "window, framebuffer"); goto done;
                }
                CPUSH(T_BOOL); break;
            case OP_GFX_POLL_KEY:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                if (work.depth < 1 ||
                    work.stack[work.depth - 1] != T_WINDOW) {
                    check_fail(fn, pc, "E262: GFX_POLL_KEY needs a "
                        "window"); goto done;
                }
                CPUSH(T_INT); CPUSH(T_BOOL); break;
            case OP_GFX_WINDOW_CLOSE:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                CPOP(a);
                if (a != T_WINDOW) {
                    check_fail(fn, pc, "E263: GFX_WINDOW_CLOSE needs "
                        "a window"); goto done;
                }
                CPUSH(T_BOOL); break;
            case OP_GFX_SLEEP_MS:
                if (require_effect(fn, pc, E_GRAPHICS, "graphics") != 0)
                    goto done;
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E264: GFX_SLEEP_MS needs an "
                        "int millisecond count"); goto done;
                }
                break;
            case OP_READ_LINE:
                if (require_effect(fn, pc, E_INPUT, "input") != 0)
                    goto done;
                CPUSH(T_STRING); CPUSH(T_BOOL); break;
            case OP_READ_INT:
                if (require_effect(fn, pc, E_INPUT, "input") != 0)
                    goto done;
                CPUSH(T_INT); CPUSH(T_BOOL); break;
            case OP_FILE_OPEN:
                if (require_effect(fn, pc, E_FILE, "files") != 0)
                    goto done;
                CPOP(b); CPOP(a);
                if (a != T_STRING || b != T_INT) {
                    check_fail(fn, pc, "E230: FILE_OPEN needs path "
                        "string, mode int (0 read, 1 write, 2 append)");
                    goto done;
                }
                CPUSH(T_FILE); CPUSH(T_BOOL); break;
            case OP_FILE_READ_LINE:
                if (require_effect(fn, pc, E_FILE, "files") != 0)
                    goto done;
                if (work.depth < 1 || work.stack[work.depth - 1] != T_FILE) {
                    check_fail(fn, pc, "E231: FILE_READ_LINE needs a "
                        "file"); goto done;
                }
                CPUSH(T_STRING); CPUSH(T_BOOL); break;
            case OP_FILE_WRITE_STRING:
                if (require_effect(fn, pc, E_FILE, "files") != 0)
                    goto done;
                if (work.depth < 2 ||
                    work.stack[work.depth - 2] != T_FILE ||
                    work.stack[work.depth - 1] != T_STRING) {
                    check_fail(fn, pc, "E232: FILE_WRITE_STRING needs "
                        "file, string"); goto done;
                }
                CPUSH(T_BOOL); break;
            case OP_FILE_CLOSE:
                if (require_effect(fn, pc, E_FILE, "files") != 0)
                    goto done;
                CPOP(a);
                if (a != T_FILE) {
                    check_fail(fn, pc, "E233: FILE_CLOSE needs a file");
                    goto done;
                }
                CPUSH(T_BOOL); break;

            case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE:
                CPOP(a);
                if (a != T_BOOL) {
                    check_fail(fn, pc, "E247: contract needs a bool");
                    goto done;
                }
                if (top_known && !top_val) {
                    check_fail(fn, pc, "E252: contract is provably "
                        "false for the known value"); goto done;
                }
                break;
            case OP_REFINE_RANGE: case OP_CHECK_RANGE: {
                if (in->ops[0] > 1 || in->ops[2] > 1 ||
                    in->ops[1] > 9223372036854775807ULL ||
                    in->ops[3] > 9223372036854775807ULL) {
                    check_fail(fn, pc, "E248: bad range operands");
                    goto done;
                }
                int64_t lo = in->ops[0] ? -(int64_t)in->ops[1]
                                        : (int64_t)in->ops[1];
                int64_t hi = in->ops[2] ? -(int64_t)in->ops[3]
                                        : (int64_t)in->ops[3];
                if (lo > hi) {
                    check_fail(fn, pc, "E249: range low above high");
                    goto done;
                }
                if (work.depth < 1 || work.stack[work.depth - 1] != T_INT) {
                    check_fail(fn, pc, "E250: range refinement needs "
                        "an int"); goto done;
                }
                if (top_known && (top_val < lo || top_val > hi) &&
                    in->op == OP_REFINE_RANGE) {
                    check_fail(fn, pc, "E253: known value %" PRId64
                        " is outside the refined range [%" PRId64
                        ", %" PRId64 "]", top_val, lo, hi);
                    goto done;
                }
                if (in->op == OP_CHECK_RANGE) {
                    CPUSH(T_BOOL);
                    if (top_known) {
                        work.known[work.depth - 1] = 1;
                        work.consts[work.depth - 1] =
                            top_val >= lo && top_val <= hi;
                    }
                }
                break;
            }
            case OP_PRINT_INT: case OP_PRINT_FLOAT:
            case OP_PRINT_BOOL: case OP_PRINT_STRING: {
                if (require_effect(fn, pc, E_CONSOLE, "the console") != 0)
                    goto done;
                int want = in->op == OP_PRINT_INT ? T_INT :
                           in->op == OP_PRINT_FLOAT ? T_FLOAT :
                           in->op == OP_PRINT_BOOL ? T_BOOL : T_STRING;
                CPOP(a);
                if (a != want) {
                    check_fail(fn, pc, "E196: print needs %s, got %s",
                        type_name(want), type_name(a)); goto done;
                }
                /* Printing a string borrows it: the owner stays on
                   the stack and must still be moved or dropped. */
                if (in->op == OP_PRINT_STRING) CPUSH(T_STRING);
                break;
            }
            case OP_PRINT_NEWLINE:
                if (require_effect(fn, pc, E_CONSOLE, "the console") != 0)
                    goto done;
                break;
            case OP_CLOCK_MS:
                if (require_effect(fn, pc, E_CLOCK, "the clock") != 0)
                    goto done;
                CPUSH(T_INT); break;
            case OP_RANDOM_INT:
                if (require_effect(fn, pc, E_RANDOM, "randomness") != 0)
                    goto done;
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E197: RANDOM_INT needs an int bound");
                    goto done;
                }
                CPUSH(T_INT); break;
            case OP_INT_TO_FLOAT:
                CPOP(a);
                if (a != T_INT) {
                    check_fail(fn, pc, "E198: INT_TO_FLOAT needs an int");
                    goto done;
                }
                CPUSH(T_FLOAT); break;
            case OP_FLOAT_TO_INT:
                CPOP(a);
                if (a != T_FLOAT) {
                    check_fail(fn, pc, "E198: FLOAT_TO_INT needs a float");
                    goto done;
                }
                CPUSH(T_INT); break;
            default:
                check_fail(fn, pc, "E199: unhandled opcode"); goto done;
        }

        if (falls_through) {
            if (pc + 1 >= n) {
                check_fail(fn, pc, "E184: control falls off the end of "
                    "the function; end with RETURN or HALT");
                goto done;
            }
            succ[nsucc++] = pc + 1;
        }
        for (int s = 0; s < nsucc; s++) {
            int merged = state_merge(&states[succ[s]], &work, fn, succ[s]);
            if (merged < 0) goto done;
            if (merged > 0) {
                if (qtail == qcap) {
                    qcap *= 2;
                    queue = xrealloc(queue, qcap * sizeof(size_t));
                    if (!queue) { fail("out of memory"); goto done; }
                }
                queue[qtail++] = succ[s];
            }
        }
    }

    if (!saw_exit) {
        fail("function %" PRIu64 ": E185: no reachable RETURN or HALT",
             fn->id);
        goto done;
    }
    /* Record the checker-proved type of every slot. Native
       emitters use this to free owned locals and to type LOAD
       results; guessing int for a heap local would leak or
       double-free. A slot never assigned on a reachable path
       stays -1 and is never loaded or dropped there. */
    free(fn->slot_types);
    fn->slot_types = xmalloc((size_t)(fn->total_slots ?
                                      fn->total_slots : 1) *
                             sizeof(int));
    for (int s = 0; s < fn->total_slots; s++) fn->slot_types[s] = -1;
    for (int s = 0; s < fn->param_count; s++) {
        fn->slot_types[s] = fn->param_types[s];
    }
    for (size_t i = 0; i < n; i++) {
        if (!states[i].visited) continue;
        for (int s = 0; s < fn->total_slots; s++) {
            int t = slot_type(&states[i], s);
            if (t != T_VOID) fn->slot_types[s] = t;
        }
    }
    for (size_t i = 0; i < n; i++) {
        if (!states[i].visited) {
            g_warnings++;
            fprintf(stderr, "warning: function %" PRIu64
                    " instruction %zu (%s) is unreachable\n",
                    fn->id, i, opcode_name(fn->instrs[i].op));
        }
    }
    rc = 0;

done:
    for (size_t i = 0; i < n; i++) {
        free(states[i].stack); free(states[i].consts);
        free(states[i].known); free(states[i].locals);
        free(states[i].local_consts); free(states[i].local_known);
    }
    free(states);
    free(work.stack); free(work.consts); free(work.known);
    free(work.locals); free(work.local_consts); free(work.local_known);
    free(queue);
    return rc;
}

static int check_program(Program *prog, const Tokens *tokens) {
    uint64_t actual[4];
    digest_tokens(tokens, actual);
    if (memcmp(actual, prog->digest, sizeof(actual)) != 0) {
        return fail("E100: seal mismatch; the program was changed "
                    "after sealing, or never sealed. Run: machina seal "
                    "<file>");
    }
    Function *entry = find_function(prog, prog->entry_id);
    if (entry->param_count != 0) {
        return fail("E186: entry function must take no parameters");
    }
    if (entry->return_type != T_VOID && entry->return_type != T_INT) {
        return fail("E187: entry function must return void or int");
    }
    g_warnings = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        if (check_function(prog, &prog->funcs[i],
                           prog->funcs[i].id == prog->entry_id) != 0) {
            return -1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Virtual machine. Tagged values under compile-time ownership: no   */
/* garbage collector, no reference counting. The checker proves      */
/* every owned string and array has exactly one owner, so the VM     */
/* frees a value exactly when its owner drops it.                    */
/* ------------------------------------------------------------------ */

/* Header and payload in one allocation, like small values elsewhere:
   one malloc, one free, no separate buffer to chase. */
typedef struct {
    size_t byte_len;
    size_t cp_len;
    char bytes[]; /* UTF-8, NUL terminated */
} MString;

typedef struct {
    int64_t len;
    int64_t cap;
    int64_t data[];
} MArray;

typedef struct {
    int64_t len;
    int64_t cap;
    double data[];
} MFArray;

/* String-keyed map to int values: open addressing, power-of-two
   capacity, tombstones on remove, grows at 70 percent load. Keys
   are owned copies. The hash is keyed with a per-process seed, so
   untrusted keys cannot be precomputed to collide. */
typedef struct {
    MString *key;       /* NULL empty, (MString *)1 tombstone */
    int64_t value;
} MapEntry;

typedef struct {
    size_t count;
    size_t cap;
    MapEntry *entries;
} MMap;

/* Growable string builder: capacity is reused across pushes, so
   building a long string is one allocation, not one per piece.
   Header layout lets BUILDER_FINISH turn it into a string in place. */
typedef struct {
    size_t byte_len;
    size_t cp_len;
    size_t cap;
    char bytes[];
} MBuilder;

typedef struct MRecord MRecord;

/* A linear file handle. One owner, consumed exactly once by
   FILE_CLOSE; the checker forbids copying or discarding it. */
typedef struct {
    FILE *f;            /* NULL when open failed or already closed */
} MFile;

/* A software framebuffer: packed red, green, blue bytes, row
   major, top row first. Width or height zero is the dummy a
   refused GFX_NEW returns; drawing on it does nothing and
   saving it fails, so a refused size can never corrupt memory. */
typedef struct {
    int64_t width;
    int64_t height;
    unsigned char pixels[];
} MFramebuffer;

/* A linear window handle. One owner, consumed exactly once by
   GFX_WINDOW_CLOSE or a drop; the checker forbids copying or
   discarding it. A dummy window is what a refused open returns:
   present and poll fail on it, close succeeds. Pixels are red,
   green, blue, skipped byte, the layout the macOS drawing code
   hands to CoreGraphics. Platform pointers are opaque here. */
typedef struct {
    bool dummy;
    bool closed;
    int64_t width;
    int64_t height;
    unsigned char *pixels;
    int64_t keys[64];
    int key_head;
    int key_tail;
    void *ns_window;
    void *ns_view;
    /* Linux X11 state. x_fd is -1 when there is no connection.
       The image buffer holds one converted frame in server
       pixel format; the event buffer holds partial messages. */
    int x_fd;
    uint32_t x_window, x_gc, x_root, x_visual;
    uint32_t x_depth, x_bpp, x_scanline_pad;
    uint32_t x_red_mask, x_green_mask, x_blue_mask;
    uint32_t x_rid_base, x_rid_mask, x_next_id;
    uint32_t x_wm_protocols, x_wm_delete, x_max_request;
    uint32_t x_min_keycode, x_max_keycode, x_keysyms_per;
    uint32_t *x_keysyms;
    int64_t x_cur_width, x_cur_height;
    unsigned char *platform_image;
    size_t platform_image_cap;
    unsigned char *x_events;
    size_t x_events_len, x_events_cap;
    uint32_t x_sequence;
    /* Windows state, opaque handles. */
    void *win_hwnd;
} MWindow;

typedef struct {
    int type;
    union {
        int64_t i;
        double f;
        bool b;
        MString *s;
        MArray *a;
        MBuilder *bd;
        MRecord *r;
        MFile *file;
        MMap *map;
        MFArray *fa;
        MFramebuffer *fb;
        MWindow *win;
    } v;
} Value;

struct MRecord {
    Shape *shape;
    int depth;          /* nesting depth, capped at construction */
    Value fields[];
};

static Value value_int(int64_t i) { Value x = { T_INT, { .i = i } }; return x; }
static Value value_float(double f) { Value x = { T_FLOAT, { .f = f } }; return x; }
static Value value_bool(bool b) { Value x = { T_BOOL, { .b = b } }; return x; }
static Value value_void(void) { Value x = { T_VOID, { .i = 0 } }; return x; }

static void window_destroy(MWindow *win);

/* Free an owned value. The checker guarantees this runs exactly
   once per allocation: no leaks, no double free, no counting. */
static void value_drop(Value x) {
    if (x.type == T_STRING) free(x.v.s);
    else if (x.type == T_ARRAY) free(x.v.a);
    else if (x.type == T_BUILDER) free(x.v.bd);
    else if (x.type == T_FILE) {
        if (x.v.file->f) fclose(x.v.file->f);
        free(x.v.file);
    }
    else if (x.type == T_FARRAY) free(x.v.fa);
    else if (x.type == T_FRAMEBUFFER) free(x.v.fb);
    else if (x.type == T_WINDOW) window_destroy(x.v.win);
    else if (x.type == T_MAP) {
        for (size_t i = 0; i < x.v.map->cap; i++) {
            MString *key = x.v.map->entries[i].key;
            if (key && key != (MString *)1) free(key);
        }
        free(x.v.map->entries);
        free(x.v.map);
    }
    else if (x.type >= RECORD_TYPE_BASE) {
        for (int i = 0; i < x.v.r->shape->field_count; i++) {
            value_drop(x.v.r->fields[i]);
        }
        free(x.v.r);
    }
}

/* Deep copy for CLONE (108): the only way to get a second owner,
   and the cost is explicit in the program. */
static Value value_clone(Value x) {
    /* Linear files and windows never reach clone; the checker
       forbids it. A dummy keeps this total anyway. */
    if (x.type == T_WINDOW) {
        MWindow *win = xcalloc(1, sizeof(MWindow));
        win->dummy = true;
        win->closed = true;
        win->x_fd = -1;
        Value y = { T_WINDOW, { .win = win } };
        return y;
    }
    if (x.type == T_FILE) {
        MFile *mf = xmalloc(sizeof(MFile));
        mf->f = NULL;
        Value y = { T_FILE, { .file = mf } };
        return y;
    }
    if (x.type == T_STRING) {
        MString *s = xmalloc(sizeof(MString) + x.v.s->byte_len + 1);
        s->byte_len = x.v.s->byte_len;
        s->cp_len = x.v.s->cp_len;
        memcpy(s->bytes, x.v.s->bytes, s->byte_len + 1);
        Value y = { T_STRING, { .s = s } };
        return y;
    }
    if (x.type == T_ARRAY) {
        MArray *arr = xmalloc(sizeof(MArray) +
                              (size_t)x.v.a->len * sizeof(int64_t));
        arr->len = x.v.a->len;
        arr->cap = x.v.a->len;
        memcpy(arr->data, x.v.a->data, (size_t)arr->len * sizeof(int64_t));
        Value y = { T_ARRAY, { .a = arr } };
        return y;
    }
    if (x.type == T_FARRAY) {
        MFArray *arr = xmalloc(sizeof(MFArray) +
                               (size_t)x.v.fa->len * sizeof(double));
        arr->len = x.v.fa->len;
        arr->cap = x.v.fa->len;
        memcpy(arr->data, x.v.fa->data,
               (size_t)arr->len * sizeof(double));
        Value y = { T_FARRAY, { .fa = arr } };
        return y;
    }
    if (x.type == T_MAP) {
        MMap *map = xmalloc(sizeof(MMap));
        map->count = x.v.map->count;
        map->cap = x.v.map->cap;
        map->entries = xcalloc(map->cap, sizeof(MapEntry));
        for (size_t i = 0; i < map->cap; i++) {
            MString *key = x.v.map->entries[i].key;
            if (key && key != (MString *)1) {
                MString *copy = xmalloc(sizeof(MString) +
                                        key->byte_len + 1);
                *copy = *key;
                memcpy(copy->bytes, key->bytes, key->byte_len + 1);
                map->entries[i].key = copy;
                map->entries[i].value = x.v.map->entries[i].value;
            }
        }
        Value y = { T_MAP, { .map = map } };
        return y;
    }
    if (x.type == T_BUILDER) {
        MBuilder *bd = xmalloc(sizeof(MBuilder) + x.v.bd->byte_len + 1);
        bd->byte_len = x.v.bd->byte_len;
        bd->cp_len = x.v.bd->cp_len;
        bd->cap = x.v.bd->byte_len;
        memcpy(bd->bytes, x.v.bd->bytes, bd->byte_len + 1);
        Value y = { T_BUILDER, { .bd = bd } };
        return y;
    }
    if (x.type == T_FRAMEBUFFER) {
        size_t bytes = (size_t)x.v.fb->width *
                       (size_t)x.v.fb->height * 3;
        MFramebuffer *fb = xmalloc(sizeof(MFramebuffer) + bytes);
        fb->width = x.v.fb->width;
        fb->height = x.v.fb->height;
        memcpy(fb->pixels, x.v.fb->pixels, bytes);
        Value y = { T_FRAMEBUFFER, { .fb = fb } };
        return y;
    }
    /* Record: deep copy, field by field. */
    MRecord *rec = xmalloc(sizeof(MRecord) +
        (size_t)x.v.r->shape->field_count * sizeof(Value));
    rec->shape = x.v.r->shape;
    rec->depth = x.v.r->depth;
    for (int i = 0; i < rec->shape->field_count; i++) {
        Value f = x.v.r->fields[i];
        rec->fields[i] = is_owned(f.type) ? value_clone(f) : f;
    }
    Value y = { x.type, { .r = rec } };
    return y;
}

static int encode_utf8(uint64_t cp, char *out) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static Value value_string(const uint64_t *cps, size_t len) {
    size_t byte_len = 0;
    for (size_t i = 0; i < len; i++) {
        uint64_t cp = cps[i];
        byte_len += cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    }
    MString *s = xmalloc(sizeof(MString) + byte_len + 1);
    size_t pos = 0;
    for (size_t i = 0; i < len; i++) {
        pos += (size_t)encode_utf8(cps[i], s->bytes + pos);
    }
    s->bytes[pos] = '\0';
    s->byte_len = pos;
    s->cp_len = len;
    Value x = { T_STRING, { .s = s } };
    return x;
}

static int64_t string_codepoint_at(MString *s, int64_t index) {
    size_t pos = 0;
    int64_t seen = 0;
    while (pos < s->byte_len) {
        unsigned char c = (unsigned char)s->bytes[pos];
        int width = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (seen == index) {
            uint64_t cp = width == 1 ? c :
                          width == 2 ? (c & 0x1F) :
                          width == 3 ? (c & 0x0F) : (c & 0x07);
            for (int k = 1; k < width; k++) {
                cp = (cp << 6) | ((unsigned char)s->bytes[pos + (size_t)k] & 0x3F);
            }
            return (int64_t)cp;
        }
        pos += (size_t)width;
        seen++;
    }
    return -1;
}

typedef struct {
    Function *fn;
    size_t pc;
    Value *locals;
    Value *stack;
    int depth;
} Frame;

static uint64_t g_random_state = 88172645463325252ULL;

static uint64_t next_random(void) {
    uint64_t x = g_random_state;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    g_random_state = x;
    return x;
}

static int64_t clock_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#define VPUSH(x) do { frame->stack[frame->depth++] = (x); } while (0)
#define VPOP() (frame->stack[--frame->depth])

static MBuilder *builder_reserve(MBuilder *bd, size_t extra) {
    if (bd->byte_len + extra <= bd->cap) return bd;
    size_t cap = bd->cap ? bd->cap : 16;
    while (cap < bd->byte_len + extra) cap *= 2;
    bd = xrealloc(bd, sizeof(MBuilder) + cap + 1);
    bd->cap = cap;
    return bd;
}

/* Directory file effects are confined to. The grant is narrow:
   --allow-effects 16 alone reaches only this subtree, never the
   whole filesystem. Default is the current directory. */
static const char *g_target = "macos-arm64";
static bool g_target_set = false;
static const char *g_allow_dir = ".";

/* Read one line, strip the newline, sanitize invalid UTF-8 bytes to
   the replacement character. Input is untrusted: cap the line, never
   echo raw bytes into errors. Returns NULL at end of input. */
static MString *read_line_from(FILE *f) {
    size_t cap = 256, len = 0;
    char *buf = xmalloc(cap);
    int ch;
    bool any = false;
    while ((ch = fgetc(f)) != EOF) {
        any = true;
        if (ch == '\n') break;
        if (len + 1 >= cap) {
            if (cap >= 1024 * 1024) break; /* line cap: discard rest */
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        buf[len++] = (char)ch;
    }
    if (!any) { free(buf); return NULL; }
    if (len > 0 && buf[len - 1] == '\r') len--;
    /* Sanitize into a fresh string, counting codepoints. */
    MString *str = xmalloc(sizeof(MString) + len * 3 + 1);
    size_t out = 0, cps = 0, i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)buf[i];
        size_t need = 0;
        uint32_t cp = 0;
        if (c < 0x80) { need = 1; cp = c; }
        else if ((c & 0xE0) == 0xC0) { need = 2; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { need = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { need = 4; cp = c & 0x07; }
        bool valid = need > 0 && i + need <= len;
        if (valid && need > 1) {
            for (size_t k = 1; k < need; k++) {
                unsigned char cc = (unsigned char)buf[i + k];
                if ((cc & 0xC0) != 0x80) { valid = false; break; }
                cp = (cp << 6) | (cc & 0x3F);
            }
            uint32_t min_cp = need == 2 ? 0x80 : need == 3 ? 0x800 : 0x10000;
            if (cp < min_cp || cp > 0x10FFFF ||
                (cp >= 0xD800 && cp <= 0xDFFF)) valid = false;
        }
        if (valid) {
            memcpy(str->bytes + out, buf + i, need);
            out += need;
            i += need;
        } else {
            memcpy(str->bytes + out, "\xEF\xBF\xBD", 3);
            out += 3;
            i += 1;
        }
        cps++;
    }
    free(buf);
    str->byte_len = out;
    str->cp_len = cps;
    str->bytes[out] = '\0';
    return str;
}

static bool path_has_dotdot(const char *path) {
    const char *p = path;
    while (*p) {
        if ((p == path || p[-1] == '/') && p[0] == '.' && p[1] == '.' &&
            (p[2] == '/' || p[2] == '\0')) return true;
        p++;
    }
    return false;
}

static bool under_root(const char *root_real, const char *real) {
    size_t n = strlen(root_real);
    return strncmp(real, root_real, n) == 0 &&
           (real[n] == '/' || real[n] == '\0');
}

/* Open a file confined under g_allow_dir. Absolute paths, parent
   components, embedded NULs, and symlink escapes are refused.
   Returns NULL on any refusal or open failure. */
static FILE *confined_open(const MString *path, int64_t mode) {
    if (path->byte_len == 0 || path->bytes[0] == '/' ||
        memchr(path->bytes, '\0', path->byte_len) ||
        path_has_dotdot(path->bytes)) return NULL;
    char root_real[PATH_MAX];
    if (!realpath(g_allow_dir, root_real)) return NULL;
    char joined[PATH_MAX];
    if (snprintf(joined, sizeof(joined), "%s/%s", root_real,
                 path->bytes) >= (int)sizeof(joined)) return NULL;
    /* The parent directory must resolve inside the root. */
    char parent[PATH_MAX];
    snprintf(parent, sizeof(parent), "%s", joined);
    char *slash = strrchr(parent, '/');
    if (slash) *slash = '\0';
    char parent_real[PATH_MAX];
    if (!realpath(parent, parent_real) ||
        !under_root(root_real, parent_real)) return NULL;
    /* An existing file must resolve inside the root too. */
    char file_real[PATH_MAX];
    if (realpath(joined, file_real) &&
        !under_root(root_real, file_real)) return NULL;
    const char *m = mode == 0 ? "rb" : mode == 1 ? "wb" : "ab";
    return fopen(joined, m);
}

static uint64_t map_hash_seed(void) {
    static uint64_t seed = 0;
    if (!seed) {
        seed = (uint64_t)time(NULL) * 1000000007ULL ^
               ((uint64_t)getpid() << 32) ^ (uint64_t)(uintptr_t)&seed;
        seed ^= seed >> 33; seed *= 0xff51afd7ed558ccdULL;
        seed ^= seed >> 33;
        if (!seed) seed = 1;
    }
    return seed;
}

static uint64_t map_hash(const MString *key) {
    uint64_t h = 1469598103934665603ULL ^ map_hash_seed();
    for (size_t i = 0; i < key->byte_len; i++) {
        h ^= (unsigned char)key->bytes[i];
        h *= 1099511628211ULL;
    }
    h ^= h >> 33; h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h;
}

static bool key_equal(const MString *a, const MString *b) {
    return a->byte_len == b->byte_len &&
           memcmp(a->bytes, b->bytes, a->byte_len) == 0;
}

/* Slot for key, or the first reusable slot if absent. */
static size_t map_slot(MMap *map, const MString *key, bool *found) {
    size_t mask = map->cap - 1;
    size_t i = (size_t)map_hash(key) & mask;
    size_t reusable = SIZE_MAX;
    for (;;) {
        MString *k = map->entries[i].key;
        if (!k) {
            *found = false;
            return reusable != SIZE_MAX ? reusable : i;
        }
        if (k == (MString *)1) {
            if (reusable == SIZE_MAX) reusable = i;
        } else if (key_equal(k, key)) {
            *found = true;
            return i;
        }
        i = (i + 1) & mask;
    }
}

static void map_grow(MMap *map) {
    size_t ncap = map->cap * 2;
    MapEntry *entries = xcalloc(ncap, sizeof(MapEntry));
    MapEntry *old = map->entries;
    size_t ocap = map->cap;
    map->entries = entries;
    map->cap = ncap;
    for (size_t i = 0; i < ocap; i++) {
        MString *key = old[i].key;
        if (key && key != (MString *)1) {
            bool found;
            size_t slot = map_slot(map, key, &found);
            map->entries[slot].key = key;
            map->entries[slot].value = old[i].value;
        }
    }
    free(old);
}

static int compare_int64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

/* Allocation budget and stats, after budget and profile mechanisms:
   a run can be capped on heap allocations, and --stats reports what
   it actually allocated. Counting is two integer adds per alloc. */
static uint64_t g_max_allocs = DEFAULT_MAX_ALLOCS;
static uint64_t g_allocs = 0;
static uint64_t g_alloc_bytes = 0;
static uint64_t g_steps = 0;

static bool count_alloc(uint64_t bytes) {
    g_allocs++;
    g_alloc_bytes += bytes;
    return g_allocs <= g_max_allocs;
}


/* Graphics: a software framebuffer a racing game can render
   into. No window yet; frames are saved as PPM through the same
   file confinement as every other file write. Drawing clips
   always: hostile coordinates are clamped to a fixed window
   first, then clipped to the framebuffer, so no coordinate a
   program supplies can write outside the pixel allocation or
   make a line or disc loop without bound. Colors are packed
   0xRRGGBB ints, masked to 24 bits. */
#define GFX_COORD_MIN (-8192LL)
#define GFX_COORD_MAX 12288LL
static int64_t gfx_clamp_coord(int64_t v) {
    return v < GFX_COORD_MIN ? GFX_COORD_MIN
         : v > GFX_COORD_MAX ? GFX_COORD_MAX : v;
}
static void gfx_put(MFramebuffer *fb, int64_t x, int64_t y,
                    int64_t color) {
    if (x < 0 || y < 0 || x >= fb->width || y >= fb->height) return;
    unsigned char *px = fb->pixels +
        ((size_t)y * (size_t)fb->width + (size_t)x) * 3;
    uint32_t c = (uint32_t)color & 0xFFFFFFu;
    px[0] = (unsigned char)(c >> 16);
    px[1] = (unsigned char)(c >> 8);
    px[2] = (unsigned char)c;
}
static void gfx_fill_rect(MFramebuffer *fb, int64_t x, int64_t y,
                          int64_t w, int64_t h, int64_t color) {
    if (w <= 0 || h <= 0) return;
    x = gfx_clamp_coord(x); y = gfx_clamp_coord(y);
    w = w > 24576 ? 24576 : w;
    h = h > 24576 ? 24576 : h;
    int64_t x0 = x < 0 ? 0 : x;
    int64_t y0 = y < 0 ? 0 : y;
    int64_t x1 = x + w > fb->width ? fb->width : x + w;
    int64_t y1 = y + h > fb->height ? fb->height : y + h;
    for (int64_t yy = y0; yy < y1; yy++)
        for (int64_t xx = x0; xx < x1; xx++)
            gfx_put(fb, xx, yy, color);
}
static void gfx_line(MFramebuffer *fb, int64_t x0, int64_t y0,
                     int64_t x1, int64_t y1, int64_t color) {
    x0 = gfx_clamp_coord(x0); y0 = gfx_clamp_coord(y0);
    x1 = gfx_clamp_coord(x1); y1 = gfx_clamp_coord(y1);
    int64_t dx = x1 >= x0 ? x1 - x0 : x0 - x1;
    int64_t sx = x0 < x1 ? 1 : -1;
    int64_t dy = y1 >= y0 ? y0 - y1 : y1 - y0;
    int64_t sy = y0 < y1 ? 1 : -1;
    int64_t err = dx + dy;
    for (;;) {
        gfx_put(fb, x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int64_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void gfx_disc(MFramebuffer *fb, int64_t cx, int64_t cy,
                     int64_t r, int64_t color) {
    if (r < 0) return;
    cx = gfx_clamp_coord(cx); cy = gfx_clamp_coord(cy);
    if (r > 8192) r = 8192;
    int64_t x0 = cx - r < 0 ? 0 : cx - r;
    int64_t y0 = cy - r < 0 ? 0 : cy - r;
    int64_t x1 = cx + r >= fb->width ? fb->width - 1 : cx + r;
    int64_t y1 = cy + r >= fb->height ? fb->height - 1 : cy + r;
    for (int64_t yy = y0; yy <= y1; yy++) {
        for (int64_t xx = x0; xx <= x1; xx++) {
            int64_t ddx = xx - cx, ddy = yy - cy;
            if (ddx * ddx + ddy * ddy <= r * r)
                gfx_put(fb, xx, yy, color);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Window presentation (iterations 18 and 21). The language API is   */
/* portable; the interpreter opens a real window on macOS through     */
/* AppKit loaded with dlopen, on Linux by speaking the X11 wire       */
/* protocol over the Unix socket with no X library, and on Windows    */
/* through user32 and gdi32. On any failure open returns a dummy      */
/* window and ok false, the same shape as a refused file open. One    */
/* window at a time: a second open while one is live returns a dummy. */
/* Native emit-bin mirrors all three: AppKit binding on macos-arm64,  */
/* X11 syscalls on linux-arm64, user32 and gdi32 imports on           */
/* windows-x64.                                                       */
/* ------------------------------------------------------------------ */

static MWindow *g_open_window = NULL;

static MWindow *window_dummy(void) {
    MWindow *win = xcalloc(1, sizeof(MWindow));
    win->dummy = true;
    win->closed = true;
    win->x_fd = -1;
    return win;
}

static void window_enqueue_key(MWindow *win, int64_t key) {
    int next = (win->key_tail + 1) % 64;
    if (next == win->key_head) return; /* queue full: drop newest */
    win->keys[win->key_tail] = key;
    win->key_tail = next;
}

#ifdef __APPLE__
/* AppKit through dlopen and the Objective-C runtime. Every symbol
   is resolved and checked; a missing symbol means dummy window,
   never a crash. objc_msgSend is always cast to the exact
   signature of the message being sent, which is the ARM64 ABI
   rule: arguments and returns travel in the registers the cast
   describes. NSRect is four doubles, returned in vector
   registers, and the struct definition below lets the compiler
   generate that correctly. BOOL is a signed char. */
typedef void *MacId;
typedef void *MacSel;
typedef void *MacClass;
typedef struct { double x, y; } MacPoint;
typedef struct { double width, height; } MacSize;
typedef struct { MacPoint origin; MacSize size; } MacRect;

typedef struct {
    bool tried;
    bool ok;
    MacClass (*get_class)(const char *);
    MacSel (*sel)(const char *);
    void *msg_send;
    MacClass (*alloc_class_pair)(MacClass, const char *, size_t);
    bool (*add_method)(MacClass, MacSel, void *, const char *);
    void (*register_class_pair)(MacClass);
    void *(*cg_color_space_create_device_rgb)(void);
    void *(*cg_data_provider_create)(void *, const void *, size_t,
                                     void *);
    void *(*cg_image_create)(size_t, size_t, size_t, size_t, size_t,
                             void *, uint32_t, void *, const double *,
                             bool, int);
    void (*cg_image_release)(void *);
    void (*cg_data_provider_release)(void *);
    void (*cg_color_space_release)(void *);
    void (*cg_context_draw_image)(void *, MacRect, void *);
    MacClass cls_application, cls_window, cls_view, cls_object;
    MacClass cls_string, cls_date, cls_graphics_context;
    MacClass cls_pool, cls_machina_view, cls_machina_delegate;
    MacId app;
    MacId delegate;
    bool launched;
} MacApi;
static MacApi g_mac;

#define MAC_SEL(name) g_mac.sel(name)
static MacId mac_msg_id(MacId obj, MacSel sel) {
    return ((MacId (*)(MacId, MacSel))g_mac.msg_send)(obj, sel);
}
static void mac_msg_void(MacId obj, MacSel sel) {
    ((void (*)(MacId, MacSel))g_mac.msg_send)(obj, sel);
}
static void mac_msg_void_id(MacId obj, MacSel sel, MacId arg) {
    ((void (*)(MacId, MacSel, MacId))g_mac.msg_send)(obj, sel, arg);
}
static void mac_msg_void_bool(MacId obj, MacSel sel, signed char arg) {
    ((void (*)(MacId, MacSel, signed char))g_mac.msg_send)(obj, sel,
                                                           arg);
}
static MacId mac_string(const char *utf8) {
    return ((MacId (*)(MacId, MacSel, const char *))g_mac.msg_send)(
        (MacId)g_mac.cls_string, MAC_SEL("stringWithUTF8String:"),
        utf8);
}
static MacId mac_pool_new(void) {
    MacId pool = mac_msg_id((MacId)g_mac.cls_pool, MAC_SEL("alloc"));
    return pool ? mac_msg_id(pool, MAC_SEL("init")) : NULL;
}
static void mac_pool_drain(MacId pool) {
    if (pool) mac_msg_void(pool, MAC_SEL("drain"));
}

/* drawRect: for the runtime-created NSView subclass. The current
   window pixels become a CGImage and are drawn into the view
   bounds. The view is not flipped, and Quartz draws the image
   with its first row at the top, so framebuffer row 0 stays the
   top row. Drawing is in points; the image scales to the window,
   including on Retina displays. */
static void mac_draw_rect(MacId self, MacSel cmd, MacRect dirty) {
    (void)cmd;
    MWindow *win = g_open_window;
    if (!win || win->dummy || !win->pixels || win->width <= 0 ||
        win->height <= 0) return;
    MacRect bounds = ((MacRect (*)(MacId, MacSel))g_mac.msg_send)(
        self, MAC_SEL("bounds"));
    if (bounds.size.width <= 0 || bounds.size.height <= 0)
        bounds = dirty;
    if (bounds.size.width <= 0 || bounds.size.height <= 0) return;
    MacId ctx = mac_msg_id((MacId)g_mac.cls_graphics_context,
                           MAC_SEL("currentContext"));
    if (!ctx) return;
    void *cg = mac_msg_id(ctx, MAC_SEL("CGContext"));
    if (!cg) return;
    void *space = g_mac.cg_color_space_create_device_rgb();
    void *provider = g_mac.cg_data_provider_create(
        NULL, win->pixels,
        (size_t)win->width * (size_t)win->height * 4, NULL);
    if (!space || !provider) {
        if (provider) g_mac.cg_data_provider_release(provider);
        if (space) g_mac.cg_color_space_release(space);
        return;
    }
    /* Bitmap info 5 is kCGImageAlphaNoneSkipLast: red, green,
       blue, skipped byte, matching the pixel buffer layout. */
    void *image = g_mac.cg_image_create(
        (size_t)win->width, (size_t)win->height, 8, 32,
        (size_t)win->width * 4, space, 5, provider, NULL, true, 0);
    if (image) {
        g_mac.cg_context_draw_image(cg, bounds, image);
        g_mac.cg_image_release(image);
    }
    g_mac.cg_data_provider_release(provider);
    g_mac.cg_color_space_release(space);
}

/* windowShouldClose: for the runtime-created delegate class.
   Records the close so present and poll report false, then lets
   AppKit close the window. */
static signed char mac_window_should_close(MacId self, MacSel cmd,
                                           MacId sender) {
    (void)self; (void)cmd; (void)sender;
    if (g_open_window) g_open_window->closed = true;
    return 1;
}

static bool mac_load_api(void) {
    if (g_mac.tried) return g_mac.ok;
    g_mac.tried = true;
    void *appkit = dlopen(
        "/System/Library/Frameworks/AppKit.framework/AppKit",
        RTLD_NOW | RTLD_GLOBAL);
    void *core_graphics = dlopen(
        "/System/Library/Frameworks/CoreGraphics.framework/"
        "CoreGraphics", RTLD_NOW | RTLD_GLOBAL);
    void *objc = dlopen("/usr/lib/libobjc.A.dylib",
                        RTLD_NOW | RTLD_GLOBAL);
    if (!appkit || !core_graphics || !objc) return false;
    g_mac.get_class = (MacClass (*)(const char *))
        dlsym(objc, "objc_getClass");
    g_mac.sel = (MacSel (*)(const char *))
        dlsym(objc, "sel_registerName");
    g_mac.msg_send = dlsym(objc, "objc_msgSend");
    g_mac.alloc_class_pair =
        (MacClass (*)(MacClass, const char *, size_t))
        dlsym(objc, "objc_allocateClassPair");
    g_mac.add_method =
        (bool (*)(MacClass, MacSel, void *, const char *))
        dlsym(objc, "class_addMethod");
    g_mac.register_class_pair = (void (*)(MacClass))
        dlsym(objc, "objc_registerClassPair");
    g_mac.cg_color_space_create_device_rgb =
        (void *(*)(void))dlsym(core_graphics,
                               "CGColorSpaceCreateDeviceRGB");
    g_mac.cg_data_provider_create =
        (void *(*)(void *, const void *, size_t, void *))
        dlsym(core_graphics, "CGDataProviderCreateWithData");
    g_mac.cg_image_create =
        (void *(*)(size_t, size_t, size_t, size_t, size_t, void *,
                   uint32_t, void *, const double *, bool, int))
        dlsym(core_graphics, "CGImageCreate");
    g_mac.cg_image_release = (void (*)(void *))
        dlsym(core_graphics, "CGImageRelease");
    g_mac.cg_data_provider_release = (void (*)(void *))
        dlsym(core_graphics, "CGDataProviderRelease");
    g_mac.cg_color_space_release = (void (*)(void *))
        dlsym(core_graphics, "CGColorSpaceRelease");
    g_mac.cg_context_draw_image =
        (void (*)(void *, MacRect, void *))
        dlsym(core_graphics, "CGContextDrawImage");
    if (!g_mac.get_class || !g_mac.sel || !g_mac.msg_send ||
        !g_mac.alloc_class_pair || !g_mac.add_method ||
        !g_mac.register_class_pair ||
        !g_mac.cg_color_space_create_device_rgb ||
        !g_mac.cg_data_provider_create || !g_mac.cg_image_create ||
        !g_mac.cg_image_release || !g_mac.cg_data_provider_release ||
        !g_mac.cg_color_space_release ||
        !g_mac.cg_context_draw_image) return false;
    g_mac.cls_application = g_mac.get_class("NSApplication");
    g_mac.cls_window = g_mac.get_class("NSWindow");
    g_mac.cls_view = g_mac.get_class("NSView");
    g_mac.cls_object = g_mac.get_class("NSObject");
    g_mac.cls_string = g_mac.get_class("NSString");
    g_mac.cls_date = g_mac.get_class("NSDate");
    g_mac.cls_graphics_context =
        g_mac.get_class("NSGraphicsContext");
    g_mac.cls_pool = g_mac.get_class("NSAutoreleasePool");
    if (!g_mac.cls_application || !g_mac.cls_window ||
        !g_mac.cls_view || !g_mac.cls_object || !g_mac.cls_string ||
        !g_mac.cls_date || !g_mac.cls_graphics_context ||
        !g_mac.cls_pool) return false;
    /* Runtime subclasses, created once and reused if a second
       window opens later in the same process. */
    g_mac.cls_machina_view = g_mac.get_class("MachinaWindowView");
    if (!g_mac.cls_machina_view) {
        g_mac.cls_machina_view = g_mac.alloc_class_pair(
            g_mac.cls_view, "MachinaWindowView", 0);
        if (!g_mac.cls_machina_view) return false;
        if (!g_mac.add_method(
                g_mac.cls_machina_view, MAC_SEL("drawRect:"),
                (void *)mac_draw_rect,
                "v@:{CGRect={CGPoint=dd}{CGSize=dd}}")) return false;
        g_mac.register_class_pair(g_mac.cls_machina_view);
    }
    g_mac.cls_machina_delegate =
        g_mac.get_class("MachinaWindowDelegate");
    if (!g_mac.cls_machina_delegate) {
        g_mac.cls_machina_delegate = g_mac.alloc_class_pair(
            g_mac.cls_object, "MachinaWindowDelegate", 0);
        if (!g_mac.cls_machina_delegate) return false;
        if (!g_mac.add_method(g_mac.cls_machina_delegate,
                              MAC_SEL("windowShouldClose:"),
                              (void *)mac_window_should_close,
                              "c@:@")) return false;
        g_mac.register_class_pair(g_mac.cls_machina_delegate);
    }
    g_mac.ok = true;
    return true;
}

/* macOS keyCode to the portable Machina key number. Escape,
   return, tab, backspace, and space are their ASCII codes,
   letters and digits are lowercase ASCII, arrows are 1001 to
   1004, anything else is 0. */
static int64_t mac_map_key(unsigned short code) {
    switch (code) {
        case 53: return 27;   /* escape */
        case 36: case 76: return 13; /* return, keypad enter */
        case 48: return 9;    /* tab */
        case 51: return 8;    /* backspace */
        case 49: return 32;   /* space */
        case 123: return 1001; /* left arrow */
        case 124: return 1002; /* right arrow */
        case 126: return 1003; /* up arrow */
        case 125: return 1004; /* down arrow */
        case 0: return 'a'; case 11: return 'b'; case 8: return 'c';
        case 2: return 'd'; case 14: return 'e'; case 3: return 'f';
        case 5: return 'g'; case 4: return 'h'; case 34: return 'i';
        case 38: return 'j'; case 40: return 'k'; case 37: return 'l';
        case 46: return 'm'; case 45: return 'n'; case 31: return 'o';
        case 35: return 'p'; case 12: return 'q'; case 15: return 'r';
        case 1: return 's'; case 17: return 't'; case 32: return 'u';
        case 9: return 'v'; case 13: return 'w'; case 7: return 'x';
        case 16: return 'y'; case 6: return 'z';
        case 18: return '1'; case 19: return '2'; case 20: return '3';
        case 21: return '4'; case 23: return '5'; case 22: return '6';
        case 26: return '7'; case 28: return '8'; case 25: return '9';
        case 29: return '0';
        default: return 0;
    }
}

/* Pump pending AppKit events without blocking. Key-down events
   are captured into the queue and consumed, so they never beep;
   every other event goes to the application as usual. */
static void mac_pump_events(MWindow *win) {
    if (!g_mac.app) return;
    MacId pool = mac_pool_new();
    MacId mode = mac_string("kCFRunLoopDefaultMode");
    for (int i = 0; i < 64; i++) {
        MacId past = mac_msg_id((MacId)g_mac.cls_date,
                                MAC_SEL("distantPast"));
        MacId event = ((MacId (*)(MacId, MacSel, unsigned long,
                                  MacId, MacId, signed char))
                       g_mac.msg_send)(
            g_mac.app,
            MAC_SEL("nextEventMatchingMask:untilDate:inMode:dequeue:"),
            ~0UL, past, mode, 1);
        if (!event) break;
        long type = ((long (*)(MacId, MacSel))g_mac.msg_send)(
            event, MAC_SEL("type"));
        if (type == 10) { /* NSEventTypeKeyDown */
            unsigned short code =
                ((unsigned short (*)(MacId, MacSel))g_mac.msg_send)(
                    event, MAC_SEL("keyCode"));
            window_enqueue_key(win, mac_map_key(code));
        } else {
            mac_msg_void_id(g_mac.app, MAC_SEL("sendEvent:"), event);
        }
    }
    mac_pool_drain(pool);
}

static bool mac_window_open(MWindow *win, const char *title) {
    if (!mac_load_api()) return false;
    MacId pool = mac_pool_new();
    bool ok = false;
    if (!g_mac.app) {
        g_mac.app = mac_msg_id((MacId)g_mac.cls_application,
                               MAC_SEL("sharedApplication"));
        if (!g_mac.app) goto done;
        /* Regular activation policy: a command line process that
           shows a window and takes keyboard focus. */
        ((void (*)(MacId, MacSel, long))g_mac.msg_send)(
            g_mac.app, MAC_SEL("setActivationPolicy:"), 0);
    }
    if (!g_mac.launched) {
        mac_msg_void(g_mac.app, MAC_SEL("finishLaunching"));
        g_mac.launched = true;
    }
    mac_msg_void_bool(g_mac.app,
                      MAC_SEL("activateIgnoringOtherApps:"), 1);
    {
        MacRect rect = { { 100.0, 100.0 },
                         { (double)win->width,
                           (double)win->height } };
        MacId ns_window = mac_msg_id((MacId)g_mac.cls_window,
                                     MAC_SEL("alloc"));
        if (!ns_window) goto done;
        /* Style mask 15: titled, closable, miniaturizable,
           resizable. Backing 2: buffered. Defer: no. */
        ns_window = ((MacId (*)(MacId, MacSel, MacRect,
                                unsigned long, unsigned long,
                                signed char))g_mac.msg_send)(
            ns_window,
            MAC_SEL("initWithContentRect:styleMask:backing:defer:"),
            rect, 15UL, 2UL, 0);
        if (!ns_window) goto done;
        win->ns_window = ns_window;
        mac_msg_void_bool(ns_window,
                          MAC_SEL("setReleasedWhenClosed:"), 0);
        mac_msg_void_id(ns_window, MAC_SEL("setTitle:"),
                        mac_string(title));
        if (!g_mac.delegate) {
            MacId delegate = mac_msg_id(
                (MacId)g_mac.cls_machina_delegate, MAC_SEL("alloc"));
            g_mac.delegate = delegate
                ? mac_msg_id(delegate, MAC_SEL("init")) : NULL;
        }
        if (g_mac.delegate) {
            mac_msg_void_id(ns_window, MAC_SEL("setDelegate:"),
                            g_mac.delegate);
        }
        MacRect view_rect = { { 0.0, 0.0 },
                              { (double)win->width,
                                (double)win->height } };
        MacId view = mac_msg_id((MacId)g_mac.cls_machina_view,
                                MAC_SEL("alloc"));
        if (!view) goto done;
        view = ((MacId (*)(MacId, MacSel, MacRect))g_mac.msg_send)(
            view, MAC_SEL("initWithFrame:"), view_rect);
        if (!view) goto done;
        win->ns_view = view;
        mac_msg_void_id(ns_window, MAC_SEL("setContentView:"), view);
        mac_msg_void(view, MAC_SEL("release"));
        g_open_window = win;
        mac_msg_void_id(ns_window,
                        MAC_SEL("makeKeyAndOrderFront:"), NULL);
        mac_pump_events(win);
        ok = !win->closed;
    }
done:
    if (!ok && win->ns_window) {
        MacId ns_window = win->ns_window;
        win->ns_window = NULL;
        win->ns_view = NULL;
        if (g_open_window == win) g_open_window = NULL;
        mac_msg_void_id(ns_window, MAC_SEL("setDelegate:"), NULL);
        mac_msg_void_id(ns_window, MAC_SEL("orderOut:"), NULL);
        mac_msg_void(ns_window, MAC_SEL("release"));
    }
    mac_pool_drain(pool);
    return ok;
}

/* Fallback close detection if the delegate ever failed to
   install: a window that is neither visible nor miniaturized
   was closed by the user. Miniaturizing keeps the program
   running; restoring the window resumes presentation. */
static void mac_refresh_closed(MWindow *win) {
    if (!win->ns_window || win->closed) return;
    signed char visible = ((signed char (*)(MacId, MacSel))
        g_mac.msg_send)(win->ns_window, MAC_SEL("isVisible"));
    signed char mini = ((signed char (*)(MacId, MacSel))
        g_mac.msg_send)(win->ns_window, MAC_SEL("isMiniaturized"));
    if (!visible && !mini) win->closed = true;
}

static void mac_window_destroy(MWindow *win) {
    if (!win->ns_window) return;
    MacId pool = mac_pool_new();
    MacId ns_window = win->ns_window;
    win->ns_window = NULL;
    win->ns_view = NULL;
    if (g_open_window == win) g_open_window = NULL;
    mac_msg_void_id(ns_window, MAC_SEL("setDelegate:"), NULL);
    mac_msg_void_id(ns_window, MAC_SEL("orderOut:"), NULL);
    mac_msg_void(ns_window, MAC_SEL("release"));
    mac_pool_drain(pool);
}
#endif /* __APPLE__ */

#ifdef __linux__
/* Linux window: the X11 wire protocol spoken directly over the
   Unix socket, no X library. DISPLAY forms supported: ":n",
   ":n.screen", "unix/:n", and "localhost:n" (the last two also
   use the Unix socket). Any other host, a missing DISPLAY, a
   failed connect, or a server that demands authentication
   gives a dummy window and ok false. No authentication data is
   read: servers that need a cookie refuse us, and that refusal
   is a dummy, never a crash. Only LSBFirst image byte order
   and 24 or 32 bits per pixel are supported, which covers
   ordinary X servers including Xvfb. */
static void x_put16(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static void x_put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static uint32_t x_get16(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}
static uint32_t x_get32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool x_wait_fd(int fd, short events) {
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = events;
    pfd.revents = 0;
    int r;
    do {
        r = poll(&pfd, 1, 2000);
    } while (r < 0 && errno == EINTR);
    return r > 0 && (pfd.revents & events) != 0;
}

static bool x_send_all(MWindow *win, const unsigned char *buf,
                       size_t len) {
    size_t sent = 0;
    while (sent < len) {
        if (!x_wait_fd(win->x_fd, POLLOUT)) return false;
        ssize_t n = send(win->x_fd, buf + sent, len - sent,
                         MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            return false;
        }
        if (n == 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static bool x_read_exact(MWindow *win, unsigned char *buf,
                         size_t len) {
    size_t got = 0;
    while (got < len) {
        if (!x_wait_fd(win->x_fd, POLLIN)) return false;
        ssize_t n = recv(win->x_fd, buf + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            return false;
        }
        if (n == 0) return false;
        got += (size_t)n;
    }
    return true;
}

static bool x_request(MWindow *win, const unsigned char *buf,
                      size_t len) {
    win->x_sequence++;
    return x_send_all(win, buf, len);
}

static uint32_t x_new_id(MWindow *win) {
    uint32_t id = win->x_rid_base |
                  (win->x_next_id & win->x_rid_mask);
    win->x_next_id++;
    return id;
}

static int64_t x_map_keysym(uint32_t sym) {
    if (sym == 0xff1b) return 27;          /* Escape */
    if (sym == 0xff0d || sym == 0xff8d) return 13;
    if (sym == 0xff09) return 9;           /* Tab */
    if (sym == 0xff08) return 8;           /* BackSpace */
    if (sym == 0xff51) return 1001;        /* Left */
    if (sym == 0xff53) return 1002;        /* Right */
    if (sym == 0xff52) return 1003;        /* Up */
    if (sym == 0xff54) return 1004;        /* Down */
    if (sym >= 'a' && sym <= 'z') return (int64_t)sym;
    if (sym >= 'A' && sym <= 'Z') return (int64_t)sym + 32;
    if (sym >= '0' && sym <= '9') return (int64_t)sym;
    if (sym == ' ') return 32;
    return 0;
}

/* Fixed evdev keycodes, used only when the server keyboard
   mapping could not be read. */
static int64_t x_map_keycode_fixed(uint32_t code) {
    static const char rows[] =
        "1234567890" "qwertyuiop" "asdfghjkl" "zxcvbnm";
    static const uint8_t codes[] = {
        10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
        24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
        38, 39, 40, 41, 42, 43, 44, 45, 46,
        52, 53, 54, 55, 56, 57, 58
    };
    if (code == 9) return 27;
    if (code == 22) return 8;
    if (code == 23) return 9;
    if (code == 36) return 13;
    if (code == 65) return 32;
    if (code == 113) return 1001;
    if (code == 114) return 1002;
    if (code == 111) return 1003;
    if (code == 116) return 1004;
    for (size_t i = 0; i < sizeof(codes); i++) {
        if (codes[i] == code) return rows[i];
    }
    return 0;
}

static int64_t x_map_keycode(MWindow *win, uint32_t code) {
    if (win->x_keysyms && code >= win->x_min_keycode &&
        code <= win->x_max_keycode && win->x_keysyms_per > 0) {
        uint32_t sym = win->x_keysyms[
            (code - win->x_min_keycode) * win->x_keysyms_per];
        if (sym != 0) return x_map_keysym(sym);
    }
    return x_map_keycode_fixed(code);
}

static bool x_present_image(MWindow *win);

static void x_handle_event(MWindow *win,
                           const unsigned char *msg) {
    uint32_t code = msg[0] & 0x7f;
    if (code == 2) {                       /* KeyPress */
        window_enqueue_key(win, x_map_keycode(win, msg[1]));
    } else if (code == 12) {               /* Expose */
        if (x_get16(msg + 16) == 0 && win->pixels &&
            !win->closed) {
            (void)x_present_image(win);
        }
    } else if (code == 17) {               /* DestroyNotify */
        win->closed = true;
    } else if (code == 22) {               /* ConfigureNotify */
        int64_t w = (int64_t)x_get16(msg + 20);
        int64_t h = (int64_t)x_get16(msg + 22);
        if (w > 0) win->x_cur_width = w;
        if (h > 0) win->x_cur_height = h;
    } else if (code == 33) {               /* ClientMessage */
        if (x_get32(msg + 8) == win->x_wm_protocols &&
            x_get32(msg + 12) == win->x_wm_delete) {
            win->closed = true;
        }
    }
}

/* Read one 32-byte message plus any reply body. Returns a
   malloc'd buffer, or NULL on failure. */
static unsigned char *x_read_message(MWindow *win,
                                     size_t *out_len) {
    unsigned char *msg = xmalloc(32);
    if (!x_read_exact(win, msg, 32)) {
        free(msg);
        return NULL;
    }
    size_t total = 32;
    if (msg[0] == 1) {
        total = 32 + (size_t)x_get32(msg + 4) * 4;
        if (total > 64u * 1024u * 1024u) {
            free(msg);
            return NULL;
        }
        msg = xrealloc(msg, total);
        if (total > 32 &&
            !x_read_exact(win, msg + 32, total - 32)) {
            free(msg);
            return NULL;
        }
    }
    *out_len = total;
    return msg;
}

/* Wait for a reply, handling events on the way. An error or a
   dead connection gives NULL. */
static unsigned char *x_wait_reply(MWindow *win,
                                   size_t *out_len) {
    for (;;) {
        size_t len = 0;
        unsigned char *msg = x_read_message(win, &len);
        if (!msg) return NULL;
        if (msg[0] == 1) {
            *out_len = len;
            return msg;
        }
        if (msg[0] == 0) {
            free(msg);
            return NULL;
        }
        x_handle_event(win, msg);
        free(msg);
    }
}

static uint32_t x_intern_atom(MWindow *win, const char *name) {
    size_t name_len = strlen(name);
    size_t padded = (name_len + 3) & ~(size_t)3;
    unsigned char *req = xcalloc(1, 8 + padded);
    req[0] = 16;                           /* InternAtom */
    req[1] = 0;
    x_put16(req + 2, (uint32_t)((8 + padded) / 4));
    x_put16(req + 4, (uint32_t)name_len);
    memcpy(req + 8, name, name_len);
    bool sent = x_request(win, req, 8 + padded);
    free(req);
    if (!sent) return 0;
    size_t len = 0;
    unsigned char *reply = x_wait_reply(win, &len);
    if (!reply) return 0;
    uint32_t atom = x_get32(reply + 8);
    free(reply);
    return atom;
}

static bool x_change_property(MWindow *win, uint32_t property,
                              uint32_t type, uint32_t format,
                              const unsigned char *data,
                              uint32_t items, size_t byte_len) {
    size_t padded = (byte_len + 3) & ~(size_t)3;
    unsigned char *req = xcalloc(1, 24 + padded);
    req[0] = 18;                           /* ChangeProperty */
    req[1] = 0;                            /* replace */
    x_put16(req + 2, (uint32_t)((24 + padded) / 4));
    x_put32(req + 4, win->x_window);
    x_put32(req + 8, property);
    x_put32(req + 12, type);
    req[16] = (unsigned char)format;
    x_put32(req + 20, items);
    if (byte_len) memcpy(req + 24, data, byte_len);
    bool sent = x_request(win, req, 24 + padded);
    free(req);
    return sent;
}

static bool x_parse_display(const char *display, int *number,
                            int *screen) {
    if (!display || !*display) return false;
    const char *colon = strrchr(display, ':');
    if (!colon) return false;
    size_t host_len = (size_t)(colon - display);
    bool local = host_len == 0 ||
        (host_len == 4 && memcmp(display, "unix", 4) == 0) ||
        (host_len == 5 && memcmp(display, "unix/", 5) == 0) ||
        (host_len == 9 &&
         memcmp(display, "localhost", 9) == 0);
    if (!local) return false;
    const char *p = colon + 1;
    if (!*p) return false;
    long n = 0;
    while (*p >= '0' && *p <= '9') {
        n = n * 10 + (*p - '0');
        if (n > 9999) return false;
        p++;
    }
    long scr = 0;
    if (*p == '.') {
        p++;
        if (!*p) return false;
        while (*p >= '0' && *p <= '9') {
            scr = scr * 10 + (*p - '0');
            if (scr > 255) return false;
            p++;
        }
    }
    if (*p != '\0') return false;
    *number = (int)n;
    *screen = (int)scr;
    return true;
}

static bool x_connect(MWindow *win, int number) {
    char path[64];
    snprintf(path, sizeof(path), "/tmp/.X11-unix/X%d", number);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    size_t path_len = strlen(path);
    if (path_len >= sizeof(addr.sun_path)) {
        close(fd);
        return false;
    }
    memcpy(addr.sun_path, path, path_len + 1);
    if (connect(fd, (struct sockaddr *)&addr,
                (socklen_t)(sizeof(addr.sun_family) +
                            path_len)) != 0) {
        close(fd);
        return false;
    }
    win->x_fd = fd;
    return true;
}

static bool x_handshake(MWindow *win, int screen_wanted) {
    unsigned char hello[12] = {0};
    hello[0] = 'l';                        /* LSBFirst */
    x_put16(hello + 2, 11);
    x_put16(hello + 4, 0);
    if (!x_send_all(win, hello, sizeof(hello))) return false;
    unsigned char head[8];
    if (!x_read_exact(win, head, sizeof(head))) return false;
    if (head[0] != 1) {
        /* Failure or authenticate: drain what was promised so
           the close is clean, then refuse. No cookie is read. */
        size_t extra = (size_t)x_get16(head + 6) * 4;
        unsigned char sink[256];
        while (extra > 0) {
            size_t chunk = extra < sizeof(sink) ? extra
                                                : sizeof(sink);
            if (!x_read_exact(win, sink, chunk)) break;
            extra -= chunk;
        }
        return false;
    }
    size_t body_len = (size_t)x_get16(head + 6) * 4;
    if (body_len < 32 || body_len > 16u * 1024u * 1024u) {
        return false;
    }
    unsigned char *body = xmalloc(body_len);
    bool ok = x_read_exact(win, body, body_len);
    if (!ok) {
        free(body);
        return false;
    }
    win->x_rid_base = x_get32(body + 4);
    win->x_rid_mask = x_get32(body + 8);
    uint32_t vendor_len = x_get16(body + 16);
    win->x_max_request = x_get16(body + 18);
    uint32_t screens = body[20];
    uint32_t formats = body[21];
    uint32_t image_order = body[22];
    win->x_min_keycode = body[26];
    win->x_max_keycode = body[27];
    if (image_order != 0 || screens == 0 ||
        screen_wanted >= (int)screens) {
        free(body);
        return false;
    }
    size_t at = 32 + ((vendor_len + 3) & ~(size_t)3);
    if (at + (size_t)formats * 8 > body_len) {
        free(body);
        return false;
    }
    const unsigned char *format_list = body + at;
    at += (size_t)formats * 8;
    /* Walk screens to the wanted one, remembering its fields. */
    const unsigned char *screen = NULL;
    size_t screen_at = 0;
    for (uint32_t s = 0; s < screens; s++) {
        if (at + 40 > body_len) {
            free(body);
            return false;
        }
        uint32_t depth_count = body[at + 39];
        size_t walk = at + 40;
        for (uint32_t d = 0; d < depth_count; d++) {
            if (walk + 8 > body_len) {
                free(body);
                return false;
            }
            uint32_t visuals = x_get16(body + walk + 2);
            walk += 8 + (size_t)visuals * 24;
            if (walk > body_len) {
                free(body);
                return false;
            }
        }
        if ((int)s == screen_wanted) {
            screen = body + at;
            screen_at = at;
        }
        at = walk;
    }
    if (!screen) {
        free(body);
        return false;
    }
    win->x_root = x_get32(screen);
    win->x_visual = x_get32(screen + 32);
    win->x_depth = screen[38];
    /* Pixmap format for the root depth. */
    win->x_bpp = 0;
    for (uint32_t f = 0; f < formats; f++) {
        const unsigned char *fmt = format_list + f * 8;
        if (fmt[0] == win->x_depth) {
            win->x_bpp = fmt[1];
            win->x_scanline_pad = fmt[2];
        }
    }
    if (win->x_bpp != 24 && win->x_bpp != 32) {
        free(body);
        return false;
    }
    /* Visual masks for the root visual. */
    bool found = false;
    size_t walk = screen_at + 40;
    uint32_t depth_count = screen[39];
    for (uint32_t d = 0; d < depth_count && !found; d++) {
        uint32_t depth = body[walk];
        uint32_t visuals = x_get16(body + walk + 2);
        for (uint32_t v = 0; v < visuals; v++) {
            const unsigned char *vis =
                body + walk + 8 + (size_t)v * 24;
            if (depth == win->x_depth &&
                x_get32(vis) == win->x_visual) {
                win->x_red_mask = x_get32(vis + 8);
                win->x_green_mask = x_get32(vis + 12);
                win->x_blue_mask = x_get32(vis + 16);
                found = true;
                break;
            }
        }
        walk += 8 + (size_t)visuals * 24;
    }
    free(body);
    return found && win->x_red_mask && win->x_green_mask &&
           win->x_blue_mask;
}

static bool x_read_keyboard(MWindow *win) {
    if (win->x_max_keycode < win->x_min_keycode) return false;
    uint32_t count = win->x_max_keycode - win->x_min_keycode + 1;
    unsigned char req[8] = {0};
    req[0] = 101;                          /* GetKeyboardMapping */
    x_put16(req + 2, 2);
    req[4] = (unsigned char)win->x_min_keycode;
    req[5] = (unsigned char)count;
    if (!x_request(win, req, sizeof(req))) return false;
    size_t len = 0;
    unsigned char *reply = x_wait_reply(win, &len);
    if (!reply) return false;
    uint32_t per = reply[1];
    size_t need = 32 + (size_t)count * per * 4;
    if (per == 0 || len < need) {
        free(reply);
        return false;
    }
    win->x_keysyms_per = per;
    win->x_keysyms = xmalloc((size_t)count * per * 4);
    for (size_t i = 0; i < (size_t)count * per; i++) {
        win->x_keysyms[i] = x_get32(reply + 32 + i * 4);
    }
    free(reply);
    return true;
}

static bool x11_open(MWindow *win, const MString *title) {
    int number = 0, screen = 0;
    if (!x_parse_display(getenv("DISPLAY"), &number, &screen)) {
        return false;
    }
    if (!x_connect(win, number)) return false;
    if (!x_handshake(win, screen)) return false;
    win->x_window = x_new_id(win);
    win->x_gc = x_new_id(win);
    unsigned char create[40] = {0};
    create[0] = 1;                         /* CreateWindow */
    create[1] = (unsigned char)win->x_depth;
    x_put16(create + 2, 10);
    x_put32(create + 4, win->x_window);
    x_put32(create + 8, win->x_root);
    x_put16(create + 16, (uint32_t)win->width);
    x_put16(create + 18, (uint32_t)win->height);
    x_put16(create + 22, 1);               /* InputOutput */
    x_put32(create + 24, win->x_visual);
    x_put32(create + 28, 0x2 | 0x800);     /* back pixel, events */
    x_put32(create + 32, 0);
    x_put32(create + 36, 1 | 32768 | 131072);
    if (!x_request(win, create, sizeof(create))) return false;
    unsigned char gc[16] = {0};
    gc[0] = 55;                            /* CreateGC */
    x_put16(gc + 2, 4);
    x_put32(gc + 4, win->x_gc);
    x_put32(gc + 8, win->x_window);
    if (!x_request(win, gc, sizeof(gc))) return false;
    size_t title_len = strlen(title->bytes);
    if (title_len > 1024) title_len = 1024;
    if (!x_change_property(win, 39, 31, 8,
                           (const unsigned char *)title->bytes,
                           (uint32_t)title_len, title_len)) {
        return false;                      /* WM_NAME, STRING */
    }
    win->x_wm_protocols = x_intern_atom(win, "WM_PROTOCOLS");
    win->x_wm_delete = x_intern_atom(win, "WM_DELETE_WINDOW");
    if (win->x_wm_protocols && win->x_wm_delete) {
        unsigned char atom_bytes[4];
        x_put32(atom_bytes, win->x_wm_delete);
        if (!x_change_property(win, win->x_wm_protocols, 4, 32,
                               atom_bytes, 1, 4)) {
            return false;
        }
    }
    (void)x_read_keyboard(win);            /* fixed table fallback */
    unsigned char map[8] = {0};
    map[0] = 8;                            /* MapWindow */
    x_put16(map + 2, 2);
    x_put32(map + 4, win->x_window);
    if (!x_request(win, map, sizeof(map))) return false;
    win->x_cur_width = win->width;
    win->x_cur_height = win->height;
    return true;
}

static void x_pump(MWindow *win) {
    if (win->x_fd < 0) return;
    for (;;) {
        struct pollfd pfd;
        pfd.fd = win->x_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 0) <= 0 ||
            (pfd.revents & POLLIN) == 0) {
            break;
        }
        if (win->x_events_len + 8192 > win->x_events_cap) {
            size_t cap = win->x_events_cap
                             ? win->x_events_cap * 2
                             : 16384;
            while (cap < win->x_events_len + 8192) cap *= 2;
            win->x_events = xrealloc(win->x_events, cap);
            win->x_events_cap = cap;
        }
        ssize_t n = recv(win->x_fd,
                         win->x_events + win->x_events_len, 8192,
                         MSG_DONTWAIT);
        if (n <= 0) break;
        win->x_events_len += (size_t)n;
        if (win->x_events_len > 1024u * 1024u) break;
    }
    size_t at = 0;
    while (win->x_events_len - at >= 32) {
        unsigned char *msg = win->x_events + at;
        size_t total = 32;
        if (msg[0] == 1) {
            total = 32 + (size_t)x_get32(msg + 4) * 4;
            if (total > 64u * 1024u * 1024u) {
                at = win->x_events_len;
                break;
            }
            if (win->x_events_len - at < total) break;
        }
        if (msg[0] != 0 && msg[0] != 1) {
            /* Copy out: an Expose redraw sends, never reads. */
            unsigned char copy[32];
            memcpy(copy, msg, 32);
            x_handle_event(win, copy);
        }
        at += total;
    }
    if (at > 0) {
        memmove(win->x_events, win->x_events + at,
                win->x_events_len - at);
        win->x_events_len -= at;
    }
}

static uint32_t x_mask_shift(uint32_t mask) {
    uint32_t shift = 0;
    while (mask && (mask & 1) == 0) {
        mask >>= 1;
        shift++;
    }
    return shift;
}
static uint32_t x_mask_bits(uint32_t mask) {
    uint32_t bits = 0;
    while (mask) {
        bits += mask & 1;
        mask >>= 1;
    }
    return bits;
}
static uint32_t x_component(uint32_t value, uint32_t mask) {
    uint32_t bits = x_mask_bits(mask);
    uint32_t top = bits >= 32 ? 0xffffffffu : ((1u << bits) - 1);
    uint32_t scaled = (value * top + 127) / 255;
    return (scaled << x_mask_shift(mask)) & mask;
}

/* Send the current pixels, scaled nearest-neighbor to the
   window current size like the Mac present, in PutImage tiles
   that stay under the server maximum request length. */
static bool x_present_image(MWindow *win) {
    if (win->x_fd < 0 || !win->pixels) return false;
    int64_t dst_w = win->x_cur_width;
    int64_t dst_h = win->x_cur_height;
    if (dst_w < 1) dst_w = win->width;
    if (dst_h < 1) dst_h = win->height;
    if (dst_w > 4096) dst_w = 4096;
    if (dst_h > 4096) dst_h = 4096;
    uint32_t bytes_pp = win->x_bpp / 8;
    size_t max_bytes = (size_t)win->x_max_request * 4;
    if (max_bytes < 4096) max_bytes = 65536;
    int64_t tile_w = dst_w;
    size_t stride = ((size_t)tile_w * bytes_pp + 3) &
                    ~(size_t)3;
    if (24 + stride > max_bytes) {
        tile_w = (int64_t)((max_bytes - 24) / bytes_pp);
        if (tile_w < 1) return false;
        stride = ((size_t)tile_w * bytes_pp + 3) & ~(size_t)3;
    }
    int64_t tile_h = (int64_t)((max_bytes - 24) / stride);
    if (tile_h < 1) tile_h = 1;
    if (tile_h > dst_h) tile_h = dst_h;
    size_t need = stride * (size_t)tile_h;
    if (need > win->platform_image_cap) {
        win->platform_image =
            xrealloc(win->platform_image, need);
        win->platform_image_cap = need;
    }
    for (int64_t ty = 0; ty < dst_h; ty += tile_h) {
        int64_t th = tile_h;
        if (ty + th > dst_h) th = dst_h - ty;
        for (int64_t tx = 0; tx < dst_w; tx += tile_w) {
            int64_t tw = tile_w;
            if (tx + tw > dst_w) tw = dst_w - tx;
            size_t tstride = ((size_t)tw * bytes_pp + 3) &
                             ~(size_t)3;
            memset(win->platform_image, 0,
                   tstride * (size_t)th);
            for (int64_t y = 0; y < th; y++) {
                int64_t sy = (ty + y) * win->height / dst_h;
                for (int64_t x = 0; x < tw; x++) {
                    int64_t sx = (tx + x) * win->width / dst_w;
                    const unsigned char *sp = win->pixels +
                        ((size_t)sy * (size_t)win->width +
                         (size_t)sx) * 4;
                    uint32_t pixel =
                        x_component(sp[0], win->x_red_mask) |
                        x_component(sp[1], win->x_green_mask) |
                        x_component(sp[2], win->x_blue_mask);
                    unsigned char *dp = win->platform_image +
                        (size_t)y * tstride +
                        (size_t)x * bytes_pp;
                    for (uint32_t b = 0; b < bytes_pp; b++) {
                        dp[b] = (unsigned char)(pixel >> (b * 8));
                    }
                }
            }
            size_t data_len = tstride * (size_t)th;
            unsigned char header[24] = {0};
            header[0] = 72;                /* PutImage */
            header[1] = 2;                 /* ZPixmap */
            x_put16(header + 2,
                    (uint32_t)((24 + data_len) / 4));
            x_put32(header + 4, win->x_window);
            x_put32(header + 8, win->x_gc);
            x_put16(header + 12, (uint32_t)tw);
            x_put16(header + 14, (uint32_t)th);
            x_put16(header + 16, (uint32_t)tx);
            x_put16(header + 18, (uint32_t)ty);
            header[21] = (unsigned char)win->x_depth;
            win->x_sequence++;
            if (!x_send_all(win, header, sizeof(header)) ||
                !x_send_all(win, win->platform_image,
                            data_len)) {
                win->closed = true;
                return false;
            }
        }
    }
    return true;
}

static void x11_destroy(MWindow *win) {
    if (win->x_fd >= 0) {
        unsigned char req[8] = {0};
        if (win->x_window) {
            req[0] = 4;                    /* DestroyWindow */
            x_put16(req + 2, 2);
            x_put32(req + 4, win->x_window);
            (void)x_request(win, req, sizeof(req));
        }
        if (win->x_gc) {
            req[0] = 60;                   /* FreeGC */
            x_put16(req + 2, 2);
            x_put32(req + 4, win->x_gc);
            (void)x_request(win, req, sizeof(req));
        }
        close(win->x_fd);
        win->x_fd = -1;
    }
    free(win->x_keysyms);
    win->x_keysyms = NULL;
    free(win->x_events);
    win->x_events = NULL;
    win->x_events_len = win->x_events_cap = 0;
}
#endif /* __linux__ */

#ifdef _WIN32
/* Windows window: user32 and gdi32, the same calls the emitted
   PE runtime makes. One window at a time, held in
   g_open_window for the window procedure. */
static bool g_win_class_ready = false;

static LRESULT CALLBACK win32_proc(HWND hwnd, UINT msg,
                                   WPARAM wparam,
                                   LPARAM lparam) {
    MWindow *win = g_open_window;
    switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        if (win) {
            int64_t key = 0;
            if (wparam == VK_ESCAPE) key = 27;
            else if (wparam == VK_RETURN) key = 13;
            else if (wparam == VK_TAB) key = 9;
            else if (wparam == VK_BACK) key = 8;
            else if (wparam == VK_SPACE) key = 32;
            else if (wparam == VK_LEFT) key = 1001;
            else if (wparam == VK_RIGHT) key = 1002;
            else if (wparam == VK_UP) key = 1003;
            else if (wparam == VK_DOWN) key = 1004;
            else if (wparam >= 'A' && wparam <= 'Z') {
                key = (int64_t)wparam + 32;
            } else if (wparam >= '0' && wparam <= '9') {
                key = (int64_t)wparam;
            }
            window_enqueue_key(win, key);
        }
        return 0;
    }
    case WM_CLOSE:
        if (win) win->closed = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (win) {
            win->closed = true;
            if (win->win_hwnd == (void *)hwnd) {
                win->win_hwnd = NULL;
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        if (win && win->platform_image && dc) {
            RECT rect;
            GetClientRect(hwnd, &rect);
            BITMAPINFO info;
            memset(&info, 0, sizeof(info));
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = (LONG)win->width;
            info.bmiHeader.biHeight = -(LONG)win->height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            StretchDIBits(dc, 0, 0, rect.right, rect.bottom,
                          0, 0, (int)win->width,
                          (int)win->height,
                          win->platform_image, &info,
                          DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

static bool win32_open(MWindow *win, const MString *title) {
    HINSTANCE instance = GetModuleHandleW(NULL);
    if (!g_win_class_ready) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = win32_proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        wc.lpszClassName = L"MachinaWindow";
        if (!RegisterClassExW(&wc)) return false;
        g_win_class_ready = true;
    }
    int wide_len = MultiByteToWideChar(
        CP_UTF8, 0, title->bytes, -1, NULL, 0);
    if (wide_len <= 0) wide_len = 1;
    if (wide_len > 1025) wide_len = 1025;
    WCHAR *wide = xcalloc((size_t)wide_len, sizeof(WCHAR));
    MultiByteToWideChar(CP_UTF8, 0, title->bytes, -1, wide,
                        wide_len);
    RECT rect = {0, 0, (LONG)win->width, (LONG)win->height};
    AdjustWindowRectEx(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    HWND hwnd = CreateWindowExW(
        0, L"MachinaWindow", wide, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top,
        NULL, NULL, instance, NULL);
    free(wide);
    if (!hwnd) return false;
    win->win_hwnd = (void *)hwnd;
    size_t need = (size_t)win->width * (size_t)win->height * 4;
    win->platform_image = xcalloc(1, need);
    win->platform_image_cap = need;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    return true;
}

static void win32_pump(MWindow *win) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            win->closed = true;
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static bool win32_present(MWindow *win) {
    if (!win->win_hwnd) return false;
    size_t count = (size_t)win->width * (size_t)win->height;
    if (count * 4 > win->platform_image_cap) {
        win->platform_image =
            xrealloc(win->platform_image, count * 4);
        win->platform_image_cap = count * 4;
    }
    for (size_t i = 0; i < count; i++) {
        const unsigned char *sp = win->pixels + i * 4;
        unsigned char *dp = win->platform_image + i * 4;
        dp[0] = sp[2];
        dp[1] = sp[1];
        dp[2] = sp[0];
        dp[3] = 0;
    }
    HWND hwnd = (HWND)win->win_hwnd;
    RECT rect;
    GetClientRect(hwnd, &rect);
    HDC dc = GetDC(hwnd);
    if (!dc) return false;
    BITMAPINFO info;
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = (LONG)win->width;
    info.bmiHeader.biHeight = -(LONG)win->height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    int lines = StretchDIBits(
        dc, 0, 0, rect.right, rect.bottom, 0, 0,
        (int)win->width, (int)win->height, win->platform_image,
        &info, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(hwnd, dc);
    return lines != 0;
}

static void win32_destroy(MWindow *win) {
    if (win->win_hwnd) {
        HWND hwnd = (HWND)win->win_hwnd;
        win->win_hwnd = NULL;
        DestroyWindow(hwnd);
    }
}
#endif /* _WIN32 */

static void window_destroy(MWindow *win) {
    if (!win) return;
#ifdef __APPLE__
    mac_window_destroy(win);
#endif
#ifdef __linux__
    x11_destroy(win);
#endif
#ifdef _WIN32
    win32_destroy(win);
#endif
    if (g_open_window == win) g_open_window = NULL;
    free(win->platform_image);
    free(win->pixels);
    free(win);
}

/* Open a window. Sizes are points on macOS: each side 64 to
   4096, at most 16777216 pixels, one window at a time. Any
   refusal returns a dummy and ok false. The title is borrowed;
   an embedded NUL ends it early, as with any C string. */
static MWindow *window_open(const MString *title, int64_t width,
                            int64_t height, bool *ok) {
    *ok = false;
    if (g_open_window || width < 64 || height < 64 ||
        width > MAX_FRAMEBUFFER_DIM ||
        height > MAX_FRAMEBUFFER_DIM ||
        width * height > MAX_FRAMEBUFFER_PIXELS) {
        return window_dummy();
    }
    MWindow *win = xcalloc(1, sizeof(MWindow));
    win->x_fd = -1;
    win->width = width;
    win->height = height;
    win->pixels = xcalloc((size_t)width * (size_t)height, 4);
    bool opened = false;
#ifdef __APPLE__
    opened = mac_window_open(win, title->bytes);
#endif
#ifdef __linux__
    opened = x11_open(win, title);
#endif
#ifdef _WIN32
    opened = win32_open(win, title);
#endif
#if !defined(__APPLE__) && !defined(__linux__) && !defined(_WIN32)
    (void)title;
#endif
    if (opened) {
        g_open_window = win;
        *ok = true;
        return win;
    }
    window_destroy(win);
    return window_dummy();
}

/* Present a framebuffer: copy its pixels into the window buffer,
   scaling nearest-neighbor when sizes differ, pump events, and
   redraw. False when the window is a dummy, already closed, or
   the user closed it. */
static bool window_present(MWindow *win, MFramebuffer *fb) {
    if (!win || win->dummy || win->closed || !fb ||
        fb->width <= 0 || fb->height <= 0) return false;
#ifdef __APPLE__
    mac_pump_events(win);
    mac_refresh_closed(win);
    if (win->closed) return false;
#endif
#ifdef __linux__
    x_pump(win);
    if (win->closed) return false;
#endif
#ifdef _WIN32
    win32_pump(win);
    if (win->closed) return false;
#endif
    for (int64_t y = 0; y < win->height; y++) {
        int64_t sy = y * fb->height / win->height;
        for (int64_t x = 0; x < win->width; x++) {
            int64_t sx = x * fb->width / win->width;
            const unsigned char *sp = fb->pixels +
                ((size_t)sy * (size_t)fb->width + (size_t)sx) * 3;
            unsigned char *dp = win->pixels +
                ((size_t)y * (size_t)win->width + (size_t)x) * 4;
            dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2];
            dp[3] = 255;
        }
    }
#ifdef __APPLE__
    if (win->ns_view) {
        MacId pool = mac_pool_new();
        mac_msg_void_bool(win->ns_view,
                          MAC_SEL("setNeedsDisplay:"), 1);
        mac_msg_void(win->ns_view, MAC_SEL("displayIfNeeded"));
        mac_pool_drain(pool);
    }
    mac_pump_events(win);
#endif
#ifdef __linux__
    if (!x_present_image(win)) return false;
    x_pump(win);
#endif
#ifdef _WIN32
    if (!win32_present(win)) return false;
    win32_pump(win);
#endif
    return !win->closed;
}

/* Non-blocking key poll. Pumps events, then returns the oldest
   queued key, or -1 and ok false when none is waiting or the
   window is a dummy or closed. */
static bool window_poll_key(MWindow *win, int64_t *key) {
    *key = -1;
    if (!win || win->dummy || win->closed) return false;
#ifdef __APPLE__
    mac_pump_events(win);
    mac_refresh_closed(win);
    if (win->closed) return false;
#endif
#ifdef __linux__
    x_pump(win);
    if (win->closed) return false;
#endif
#ifdef _WIN32
    win32_pump(win);
    if (win->closed) return false;
#endif
    if (win->key_head == win->key_tail) return false;
    *key = win->keys[win->key_head];
    win->key_head = (win->key_head + 1) % 64;
    return true;
}

static int run_program(Program *prog, uint64_t max_steps, int *exit_code) {
    Frame *frames = xcalloc(MAX_CALL_DEPTH, sizeof(Frame));
    if (!frames) return fail("out of memory");
    int frame_count = 0;
    uint64_t steps = 0;
    *exit_code = 0;

    Function *entry = find_function(prog, prog->entry_id);
    Frame *frame = &frames[frame_count++];
    frame->fn = entry;
    frame->pc = 0;
    frame->depth = 0;
    frame->locals = xcalloc((size_t)(entry->total_slots ? entry->total_slots : 1),
                           sizeof(Value));
    frame->stack = xmalloc((size_t)(entry->max_depth ? entry->max_depth : 1) * sizeof(Value));

    int rc = -1;
    while (frame_count > 0) {
        frame = &frames[frame_count - 1];
        if (++steps > max_steps) {
            g_steps = steps;
            fail("R001: instruction budget of %" PRIu64 " exceeded",
                 max_steps);
            goto done;
        }
        Instr *in = &frame->fn->instrs[frame->pc++];
        Value a, b, c;

        switch (in->op) {
            case OP_PUSH_INT: {
                int64_t mag = (int64_t)in->ops[1];
                VPUSH(value_int(in->ops[0] ? -mag : mag));
                break;
            }
            case OP_PUSH_FLOAT: {
                double val = (double)in->ops[1];
                for (uint64_t i = 0; i < in->ops[2]; i++) val /= 10.0;
                VPUSH(value_float(in->ops[0] ? -val : val));
                break;
            }
            case OP_PUSH_BOOL: VPUSH(value_bool(in->ops[0] != 0)); break;
            case OP_PUSH_STRING:
                uint64_t byte_len = 0;
                for (size_t si = 0; si < in->str_len; si++) {
                    uint64_t cp = in->str[si];
                    byte_len += cp < 0x80 ? 1 : cp < 0x800 ? 2 :
                                cp < 0x10000 ? 3 : 4;
                }
                if (!count_alloc(sizeof(MString) + byte_len + 1)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                VPUSH(value_string(in->str, in->str_len));
                break;
            case OP_POP: value_drop(VPOP()); break;
            case OP_DUP: /* copy types only; checker enforces */
                a = frame->stack[frame->depth - 1];
                VPUSH(a);
                break;
            case OP_CLONE:
                a = frame->stack[frame->depth - 1];
                if (!count_alloc(a.type == T_STRING
                        ? sizeof(MString) + a.v.s->byte_len + 1
                        : a.type == T_FRAMEBUFFER
                        ? sizeof(MFramebuffer) +
                          (size_t)a.v.fb->width *
                          (size_t)a.v.fb->height * 3
                        : sizeof(MArray) +
                          (size_t)a.v.a->len * sizeof(int64_t))) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                VPUSH(value_clone(a));
                break;
            case OP_SWAP:
                a = frame->stack[frame->depth - 1];
                frame->stack[frame->depth - 1] = frame->stack[frame->depth - 2];
                frame->stack[frame->depth - 2] = a;
                break;
            case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD: {
                b = VPOP(); a = VPOP();
                if (a.type == T_INT) {
                    int64_t r = 0;
                    bool overflow = false;
                    switch (in->op) {
                        case OP_ADD: overflow = __builtin_add_overflow(a.v.i, b.v.i, &r); break;
                        case OP_SUB: overflow = __builtin_sub_overflow(a.v.i, b.v.i, &r); break;
                        case OP_MUL: overflow = __builtin_mul_overflow(a.v.i, b.v.i, &r); break;
                        case OP_DIV:
                            if (b.v.i == 0) { fail("R002: division by zero"); goto done; }
                            if (a.v.i == INT64_MIN && b.v.i == -1) overflow = true;
                            else r = a.v.i / b.v.i;
                            break;
                        case OP_MOD:
                            if (b.v.i == 0) { fail("R002: modulo by zero"); goto done; }
                            r = (a.v.i == INT64_MIN && b.v.i == -1) ? 0 : a.v.i % b.v.i;
                            break;
                    }
                    if (overflow) { fail("R003: integer overflow"); goto done; }
                    VPUSH(value_int(r));
                } else {
                    double r = 0;
                    switch (in->op) {
                        case OP_ADD: r = a.v.f + b.v.f; break;
                        case OP_SUB: r = a.v.f - b.v.f; break;
                        case OP_MUL: r = a.v.f * b.v.f; break;
                        case OP_DIV: r = a.v.f / b.v.f; break;
                        default: break;
                    }
                    VPUSH(value_float(r));
                }
                break;
            }
            case OP_NEG:
                a = VPOP();
                if (a.type == T_INT) {
                    if (a.v.i == INT64_MIN) { fail("R003: integer overflow"); goto done; }
                    VPUSH(value_int(-a.v.i));
                } else VPUSH(value_float(-a.v.f));
                break;
            case OP_EQ: case OP_NE: {
                b = VPOP(); a = VPOP();
                bool eq;
                switch (a.type) {
                    case T_INT: eq = a.v.i == b.v.i; break;
                    case T_FLOAT: eq = a.v.f == b.v.f; break;
                    case T_BOOL: eq = a.v.b == b.v.b; break;
                    case T_STRING:
                        eq = a.v.s->byte_len == b.v.s->byte_len &&
                             memcmp(a.v.s->bytes, b.v.s->bytes,
                                    a.v.s->byte_len) == 0;
                        break;
                    default: eq = false; break;
                }
                value_drop(a); value_drop(b);
                VPUSH(value_bool(in->op == OP_EQ ? eq : !eq));
                break;
            }
            case OP_LT: case OP_LE: case OP_GT: case OP_GE: {
                b = VPOP(); a = VPOP();
                bool r;
                if (a.type == T_INT) {
                    r = in->op == OP_LT ? a.v.i < b.v.i :
                        in->op == OP_LE ? a.v.i <= b.v.i :
                        in->op == OP_GT ? a.v.i > b.v.i : a.v.i >= b.v.i;
                } else {
                    r = in->op == OP_LT ? a.v.f < b.v.f :
                        in->op == OP_LE ? a.v.f <= b.v.f :
                        in->op == OP_GT ? a.v.f > b.v.f : a.v.f >= b.v.f;
                }
                VPUSH(value_bool(r));
                break;
            }
            case OP_AND: b = VPOP(); a = VPOP(); VPUSH(value_bool(a.v.b && b.v.b)); break;
            case OP_OR:  b = VPOP(); a = VPOP(); VPUSH(value_bool(a.v.b || b.v.b)); break;
            case OP_NOT: a = VPOP(); VPUSH(value_bool(!a.v.b)); break;
            case OP_LOAD:
                a = frame->locals[in->ops[0]];
                if (is_owned(a.type)) {
                    frame->locals[in->ops[0]] = value_void();
                }
                VPUSH(a);
                break;
            case OP_DROP_LOCAL:
                value_drop(frame->locals[in->ops[0]]);
                frame->locals[in->ops[0]] = value_void();
                break;
            case OP_STORE:
                a = VPOP();
                value_drop(frame->locals[in->ops[0]]);
                frame->locals[in->ops[0]] = a;
                break;
            case OP_JMP: frame->pc = (size_t)in->ops[0]; break;
            case OP_JMP_IF_FALSE:
                a = VPOP();
                if (!a.v.b) frame->pc = (size_t)in->ops[0];
                break;
            case OP_CALL: {
                Function *callee = find_function(prog, in->ops[0]);
                if (frame_count >= MAX_CALL_DEPTH) {
                    fail("R004: call depth above %d", MAX_CALL_DEPTH);
                    goto done;
                }
                /* Args stay on the caller stack until the new frame
                   exists, so an error above leaks nothing. */
                Frame *nf = &frames[frame_count];
                nf->fn = callee;
                nf->pc = 0;
                nf->depth = 0;
                nf->locals = xcalloc((size_t)(callee->total_slots ?
                                              callee->total_slots : 1),
                                    sizeof(Value));
                nf->stack = xmalloc((size_t)(callee->max_depth ? callee->max_depth : 1) * sizeof(Value));
                for (int i = callee->param_count - 1; i >= 0; i--) {
                    nf->locals[i] = VPOP();
                }
                frame_count++;
                break;
            }
            case OP_RETURN: case OP_HALT: {
                Value result = value_void();
                bool has_result = in->op == OP_RETURN &&
                                  frame->fn->return_type != T_VOID;
                if (has_result) result = VPOP();
                for (int i = 0; i < frame->depth; i++) {
                    value_drop(frame->stack[i]);
                }
                for (int i = 0; i < frame->fn->total_slots; i++) {
                    value_drop(frame->locals[i]);
                }
                free(frame->locals);
                free(frame->stack);
                frame_count--;
                if (frame_count == 0) {
                    if (has_result && result.type == T_INT) {
                        *exit_code = (int)(result.v.i & 0xff);
                    }
                    value_drop(result);
                    rc = 0;
                    goto done;
                }
                if (has_result) {
                    Frame *caller = &frames[frame_count - 1];
                    caller->stack[caller->depth++] = result;
                }
                break;
            }
            case OP_ARRAY_NEW: {
                a = VPOP();
                if (a.v.i < 0 || a.v.i > MAX_ARRAY_LEN) {
                    fail("R005: array length %" PRId64 " out of range", a.v.i);
                    goto done;
                }
                if (!count_alloc(sizeof(MArray) +
                                 (size_t)a.v.i * sizeof(int64_t))) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MArray *arr = xcalloc(1, sizeof(MArray) +
                                      (size_t)a.v.i * sizeof(int64_t));
                arr->len = a.v.i;
                arr->cap = a.v.i;
                Value x = { T_ARRAY, { .a = arr } };
                VPUSH(x);
                break;
            }
            case OP_ARRAY_GET: /* borrows: array stays below result */
                b = VPOP(); a = frame->stack[frame->depth - 1];
                if (b.v.i < 0 || b.v.i >= a.v.a->len) {
                    fail("R006: array index %" PRId64 " out of bounds",
                         b.v.i);
                    goto done;
                }
                VPUSH(value_int(a.v.a->data[b.v.i]));
                break;
            case OP_ARRAY_SET: /* borrows: array stays on the stack */
                c = VPOP(); b = VPOP();
                a = frame->stack[frame->depth - 1];
                if (b.v.i < 0 || b.v.i >= a.v.a->len) {
                    fail("R006: array index %" PRId64 " out of bounds",
                         b.v.i);
                    goto done;
                }
                a.v.a->data[b.v.i] = c.v.i;
                break;
            case OP_ARRAY_LEN:
                a = frame->stack[frame->depth - 1];
                VPUSH(value_int(a.v.a->len));
                break;
            case OP_STRING_LEN:
                a = frame->stack[frame->depth - 1];
                VPUSH(value_int((int64_t)a.v.s->cp_len));
                break;
            case OP_STRING_GET:
                b = VPOP(); a = frame->stack[frame->depth - 1];
                if (b.v.i < 0 || b.v.i >= (int64_t)a.v.s->cp_len) {
                    fail("R007: string index %" PRId64 " out of bounds",
                         b.v.i);
                    goto done;
                }
                VPUSH(value_int(string_codepoint_at(a.v.s, b.v.i)));
                break;
            case OP_STRING_CONCAT: {
                b = VPOP(); a = VPOP();
                if (!count_alloc(sizeof(MString) + a.v.s->byte_len +
                                 b.v.s->byte_len + 1)) {
                    value_drop(a); value_drop(b);
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MString *str = xmalloc(sizeof(MString) + a.v.s->byte_len +
                                       b.v.s->byte_len + 1);
                str->byte_len = a.v.s->byte_len + b.v.s->byte_len;
                str->cp_len = a.v.s->cp_len + b.v.s->cp_len;
                memcpy(str->bytes, a.v.s->bytes, a.v.s->byte_len);
                memcpy(str->bytes + a.v.s->byte_len, b.v.s->bytes,
                       b.v.s->byte_len + 1);
                value_drop(a); value_drop(b);
                Value y = { T_STRING, { .s = str } };
                VPUSH(y);
                break;
            }
            case OP_STRING_PUSH: {
                b = VPOP(); a = VPOP();
                if (b.v.i < 0 || b.v.i > 0x10FFFF ||
                    (b.v.i >= 0xD800 && b.v.i <= 0xDFFF)) {
                    value_drop(a);
                    fail("R012: bad codepoint %" PRId64, b.v.i);
                    goto done;
                }
                if (!count_alloc(sizeof(MString) + a.v.s->byte_len + 5)) {
                    value_drop(a);
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MString *str = xmalloc(sizeof(MString) +
                                       a.v.s->byte_len + 5);
                memcpy(str->bytes, a.v.s->bytes, a.v.s->byte_len);
                int w = encode_utf8((uint64_t)b.v.i,
                                    str->bytes + a.v.s->byte_len);
                str->byte_len = a.v.s->byte_len + (size_t)w;
                str->cp_len = a.v.s->cp_len + 1;
                str->bytes[str->byte_len] = '\0';
                value_drop(a);
                Value y = { T_STRING, { .s = str } };
                VPUSH(y);
                break;
            }
            case OP_INT_TO_STRING: {
                a = VPOP();
                char buf[32];
                int len = snprintf(buf, sizeof(buf), "%" PRId64, a.v.i);
                if (!count_alloc(sizeof(MString) + (size_t)len + 1)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MString *str = xmalloc(sizeof(MString) + (size_t)len + 1);
                str->byte_len = (size_t)len;
                str->cp_len = (size_t)len;
                memcpy(str->bytes, buf, (size_t)len + 1);
                Value y = { T_STRING, { .s = str } };
                VPUSH(y);
                break;
            }
            case OP_BUILDER_NEW: {
                a = VPOP();
                if (a.v.i < 0 || a.v.i > 100000000) {
                    fail("R013: builder capacity %" PRId64 " out of range",
                         a.v.i);
                    goto done;
                }
                if (!count_alloc(sizeof(MBuilder) + (size_t)a.v.i + 1)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MBuilder *bd = xmalloc(sizeof(MBuilder) +
                                       (size_t)a.v.i + 1);
                bd->byte_len = 0; bd->cp_len = 0;
                bd->cap = (size_t)a.v.i;
                bd->bytes[0] = '\0';
                Value y = { T_BUILDER, { .bd = bd } };
                VPUSH(y);
                break;
            }
            case OP_BUILDER_PUSH_STRING: {
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                MBuilder *bd = a.v.bd;
                if (bd->byte_len + b.v.s->byte_len > bd->cap &&
                    !count_alloc(sizeof(MBuilder) + bd->byte_len +
                                 b.v.s->byte_len + 1)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                bd = builder_reserve(bd, b.v.s->byte_len);
                memcpy(bd->bytes + bd->byte_len, b.v.s->bytes,
                       b.v.s->byte_len + 1);
                bd->byte_len += b.v.s->byte_len;
                bd->cp_len += b.v.s->cp_len;
                frame->stack[frame->depth - 2].v.bd = bd;
                break;
            }
            case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP: {
                b = VPOP();
                a = frame->stack[frame->depth - 1];
                char buf[32];
                int len;
                if (in->op == OP_BUILDER_PUSH_INT) {
                    len = snprintf(buf, sizeof(buf), "%" PRId64, b.v.i);
                } else {
                    if (b.v.i < 0 || b.v.i > 0x10FFFF ||
                        (b.v.i >= 0xD800 && b.v.i <= 0xDFFF)) {
                        fail("R012: bad codepoint %" PRId64, b.v.i);
                        goto done;
                    }
                    len = encode_utf8((uint64_t)b.v.i, buf);
                }
                MBuilder *bd = a.v.bd;
                if (bd->byte_len + (size_t)len > bd->cap &&
                    !count_alloc(sizeof(MBuilder) + bd->byte_len +
                                 (size_t)len + 1)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                bd = builder_reserve(bd, (size_t)len);
                memcpy(bd->bytes + bd->byte_len, buf, (size_t)len);
                bd->byte_len += (size_t)len;
                bd->cp_len += in->op == OP_BUILDER_PUSH_CP
                                  ? 1 : (size_t)len;
                bd->bytes[bd->byte_len] = '\0';
                frame->stack[frame->depth - 1].v.bd = bd;
                break;
            }
            case OP_BUILDER_FINISH: {
                a = VPOP();
                MBuilder *bd = a.v.bd;
                /* Same allocation becomes the string: drop the cap
                   field by shifting the bytes over it. */
                MString *str = (MString *)bd;
                memmove(str->bytes, bd->bytes, bd->byte_len + 1);
                str->byte_len = bd->byte_len;
                str->cp_len = bd->cp_len;
                Value y = { T_STRING, { .s = str } };
                VPUSH(y);
                break;
            }
            case OP_RECORD_NEW: {
                Shape *shape = find_shape(prog, in->ops[0]);
                int depth = 1;
                for (int i = 0; i < shape->field_count; i++) {
                    Value f = frame->stack[frame->depth -
                                           shape->field_count + i];
                    if (f.type >= RECORD_TYPE_BASE &&
                        f.v.r->depth + 1 > depth) {
                        depth = f.v.r->depth + 1;
                    }
                }
                if (depth > 256) {
                    fail("R014: record nesting deeper than 256");
                    goto done;
                }
                if (!count_alloc(sizeof(MRecord) +
                    (size_t)shape->field_count * sizeof(Value))) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MRecord *rec = xmalloc(sizeof(MRecord) +
                    (size_t)shape->field_count * sizeof(Value));
                rec->shape = shape;
                rec->depth = depth;
                for (int i = shape->field_count - 1; i >= 0; i--) {
                    rec->fields[i] = VPOP();
                }
                Value y = { RECORD_TYPE_BASE + (int)(shape - prog->shapes),
                            { .r = rec } };
                VPUSH(y);
                break;
            }
            case OP_RECORD_GET:
                a = frame->stack[frame->depth - 1];
                VPUSH(a.v.r->fields[in->ops[0]]);
                break;
            case OP_RECORD_SET: {
                b = VPOP();
                a = frame->stack[frame->depth - 1];
                value_drop(a.v.r->fields[in->ops[0]]);
                a.v.r->fields[in->ops[0]] = b;
                break;
            }
            case OP_RECORD_SPLIT: {
                a = VPOP();
                for (int i = 0; i < a.v.r->shape->field_count; i++) {
                    VPUSH(a.v.r->fields[i]);
                }
                free(a.v.r);
                break;
            }
            case OP_ARRAY_PUSH: {
                b = VPOP(); a = VPOP();
                MArray *arr = a.v.a;
                if (arr->len == arr->cap) {
                    int64_t ncap = arr->cap ? arr->cap * 2 : 8;
                    if (!count_alloc(sizeof(MArray) +
                                     (size_t)ncap * sizeof(int64_t))) {
                        value_drop(a);
                        fail("R011: allocation budget of %" PRIu64
                             " exceeded", g_max_allocs);
                        goto done;
                    }
                    arr = xrealloc(arr, sizeof(MArray) +
                                   (size_t)ncap * sizeof(int64_t));
                    arr->cap = ncap;
                }
                arr->data[arr->len++] = b.v.i;
                Value y = { T_ARRAY, { .a = arr } };
                VPUSH(y);
                break;
            }
            case OP_ARRAY_POP: {
                a = frame->stack[frame->depth - 1];
                bool ok = a.v.a->len > 0;
                int64_t value = ok ? a.v.a->data[--a.v.a->len] : 0;
                VPUSH(value_int(value)); VPUSH(value_bool(ok));
                break;
            }
            case OP_ARRAY_SORT:
                a = frame->stack[frame->depth - 1];
                qsort(a.v.a->data, (size_t)a.v.a->len, sizeof(int64_t),
                      compare_int64);
                break;
            case OP_MAP_NEW: {
                a = VPOP();
                if (a.v.i < 0 || a.v.i > 100000000) {
                    fail("R015: map capacity %" PRId64 " out of range",
                         a.v.i);
                    goto done;
                }
                size_t cap = 16;
                while (cap < (size_t)a.v.i * 2) cap *= 2;
                if (!count_alloc(sizeof(MMap) + cap * sizeof(MapEntry))) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MMap *map = xmalloc(sizeof(MMap));
                map->count = 0;
                map->cap = cap;
                map->entries = xcalloc(cap, sizeof(MapEntry));
                Value y = { T_MAP, { .map = map } };
                VPUSH(y);
                break;
            }
            case OP_MAP_PUT: {
                c = VPOP();
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                MMap *map = a.v.map;
                if ((map->count + 1) * 10 >= map->cap * 7) {
                    count_alloc(map->cap * 2 * sizeof(MapEntry));
                    map_grow(map);
                }
                bool found;
                size_t slot = map_slot(map, b.v.s, &found);
                if (!found) {
                    MString *key = xmalloc(sizeof(MString) +
                                           b.v.s->byte_len + 1);
                    *key = *b.v.s;
                    memcpy(key->bytes, b.v.s->bytes,
                           b.v.s->byte_len + 1);
                    map->entries[slot].key = key;
                    map->count++;
                    count_alloc(sizeof(MString) + b.v.s->byte_len + 1);
                }
                map->entries[slot].value = c.v.i;
                VPUSH(value_bool(found));
                break;
            }
            case OP_MAP_GET: {
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                bool found;
                size_t slot = map_slot(a.v.map, b.v.s, &found);
                int64_t value = found ? a.v.map->entries[slot].value : 0;
                VPUSH(value_int(value)); VPUSH(value_bool(found));
                break;
            }
            case OP_MAP_REMOVE: {
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                bool found;
                size_t slot = map_slot(a.v.map, b.v.s, &found);
                if (found) {
                    free(a.v.map->entries[slot].key);
                    a.v.map->entries[slot].key = (MString *)1;
                    a.v.map->count--;
                }
                VPUSH(value_bool(found));
                break;
            }
            case OP_MAP_LEN:
                a = frame->stack[frame->depth - 1];
                VPUSH(value_int((int64_t)a.v.map->count));
                break;
            case OP_FARRAY_NEW: {
                a = VPOP();
                if (a.v.i < 0 || a.v.i > MAX_ARRAY_LEN) {
                    fail("R005: array length %" PRId64 " out of range",
                         a.v.i);
                    goto done;
                }
                if (!count_alloc(sizeof(MFArray) +
                                 (size_t)a.v.i * sizeof(double))) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MFArray *arr = xcalloc(1, sizeof(MFArray) +
                                       (size_t)a.v.i * sizeof(double));
                arr->len = a.v.i;
                arr->cap = a.v.i;
                Value y = { T_FARRAY, { .fa = arr } };
                VPUSH(y);
                break;
            }
            case OP_FARRAY_GET:
                b = VPOP(); a = frame->stack[frame->depth - 1];
                if (b.v.i < 0 || b.v.i >= a.v.fa->len) {
                    fail("R006: array index %" PRId64 " out of bounds",
                         b.v.i);
                    goto done;
                }
                VPUSH(value_float(a.v.fa->data[b.v.i]));
                break;
            case OP_FARRAY_SET:
                c = VPOP(); b = VPOP();
                a = frame->stack[frame->depth - 1];
                if (b.v.i < 0 || b.v.i >= a.v.fa->len) {
                    fail("R006: array index %" PRId64 " out of bounds",
                         b.v.i);
                    goto done;
                }
                a.v.fa->data[b.v.i] = c.v.f;
                break;
            case OP_FARRAY_LEN:
                a = frame->stack[frame->depth - 1];
                VPUSH(value_int(a.v.fa->len));
                break;
            case OP_FARRAY_PUSH: {
                b = VPOP(); a = VPOP();
                MFArray *arr = a.v.fa;
                if (arr->len == arr->cap) {
                    int64_t ncap = arr->cap ? arr->cap * 2 : 8;
                    if (!count_alloc(sizeof(MFArray) +
                                     (size_t)ncap * sizeof(double))) {
                        value_drop(a);
                        fail("R011: allocation budget of %" PRIu64
                             " exceeded", g_max_allocs);
                        goto done;
                    }
                    arr = xrealloc(arr, sizeof(MFArray) +
                                   (size_t)ncap * sizeof(double));
                    arr->cap = ncap;
                }
                arr->data[arr->len++] = b.v.f;
                Value y = { T_FARRAY, { .fa = arr } };
                VPUSH(y);
                break;
            }
            case OP_FARRAY_POP: {
                a = frame->stack[frame->depth - 1];
                bool ok = a.v.fa->len > 0;
                double value = ok ? a.v.fa->data[--a.v.fa->len] : 0.0;
                VPUSH(value_float(value)); VPUSH(value_bool(ok));
                break;
            }
            case OP_READ_LINE: {
                MString *str = read_line_from(stdin);
                bool ok = str != NULL;
                if (!str) {
                    str = xmalloc(sizeof(MString) + 1);
                    str->byte_len = 0; str->cp_len = 0;
                    str->bytes[0] = '\0';
                }
                count_alloc(sizeof(MString) + str->byte_len + 1);
                Value y = { T_STRING, { .s = str } };
                VPUSH(y); VPUSH(value_bool(ok));
                break;
            }
            case OP_READ_INT: {
                MString *str = read_line_from(stdin);
                int64_t value = 0;
                bool ok = false;
                if (str) {
                    char *end = NULL;
                    long long parsed = strtoll(str->bytes, &end, 10);
                    if (end != str->bytes && *end == '\0') {
                        value = (int64_t)parsed;
                        ok = true;
                    }
                    free(str);
                }
                VPUSH(value_int(value)); VPUSH(value_bool(ok));
                break;
            }
            case OP_FILE_OPEN: {
                b = VPOP(); a = VPOP();
                FILE *f = NULL;
                if (b.v.i >= 0 && b.v.i <= 2) {
                    f = confined_open(a.v.s, b.v.i);
                }
                value_drop(a);
                MFile *mf = xmalloc(sizeof(MFile));
                mf->f = f;
                count_alloc(sizeof(MFile));
                Value y = { T_FILE, { .file = mf } };
                VPUSH(y); VPUSH(value_bool(f != NULL));
                break;
            }
            case OP_FILE_READ_LINE: {
                a = frame->stack[frame->depth - 1];
                MString *str = a.v.file->f
                                   ? read_line_from(a.v.file->f) : NULL;
                bool ok = str != NULL;
                if (!str) {
                    str = xmalloc(sizeof(MString) + 1);
                    str->byte_len = 0; str->cp_len = 0;
                    str->bytes[0] = '\0';
                }
                count_alloc(sizeof(MString) + str->byte_len + 1);
                Value y = { T_STRING, { .s = str } };
                VPUSH(y); VPUSH(value_bool(ok));
                break;
            }
            case OP_FILE_WRITE_STRING: {
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                bool ok = false;
                if (a.v.file->f) {
                    ok = fwrite(b.v.s->bytes, 1, b.v.s->byte_len,
                                a.v.file->f) == b.v.s->byte_len;
                }
                VPUSH(value_bool(ok));
                break;
            }
            case OP_FILE_CLOSE: {
                a = VPOP();
                bool ok = true;
                if (a.v.file->f) ok = fclose(a.v.file->f) == 0;
                free(a.v.file);
                VPUSH(value_bool(ok));
                break;
            }
            case OP_GFX_NEW: {
                b = VPOP(); a = VPOP();
                bool ok = a.v.i >= 1 && b.v.i >= 1 &&
                    a.v.i <= MAX_FRAMEBUFFER_DIM &&
                    b.v.i <= MAX_FRAMEBUFFER_DIM &&
                    a.v.i * b.v.i <= MAX_FRAMEBUFFER_PIXELS;
                int64_t w = ok ? a.v.i : 0;
                int64_t h = ok ? b.v.i : 0;
                size_t bytes = (size_t)w * (size_t)h * 3;
                if (!count_alloc(sizeof(MFramebuffer) + bytes)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                MFramebuffer *fb = xcalloc(1,
                    sizeof(MFramebuffer) + bytes);
                fb->width = w;
                fb->height = h;
                Value y = { T_FRAMEBUFFER, { .fb = fb } };
                VPUSH(y); VPUSH(value_bool(ok));
                break;
            }
            case OP_GFX_CLEAR: {
                b = VPOP();
                a = frame->stack[frame->depth - 1];
                gfx_fill_rect(a.v.fb, 0, 0, a.v.fb->width,
                              a.v.fb->height, b.v.i);
                break;
            }
            case OP_GFX_SET: {
                c = VPOP(); b = VPOP();
                Value x = VPOP();
                a = frame->stack[frame->depth - 1];
                gfx_put(a.v.fb, x.v.i, b.v.i, c.v.i);
                break;
            }
            case OP_GFX_RECT: {
                Value color = VPOP(); Value hh = VPOP();
                Value ww = VPOP(); b = VPOP(); c = VPOP();
                a = frame->stack[frame->depth - 1];
                gfx_fill_rect(a.v.fb, c.v.i, b.v.i, ww.v.i, hh.v.i,
                              color.v.i);
                break;
            }
            case OP_GFX_LINE: {
                Value color = VPOP(); Value y1 = VPOP();
                Value x1 = VPOP(); b = VPOP(); c = VPOP();
                a = frame->stack[frame->depth - 1];
                gfx_line(a.v.fb, c.v.i, b.v.i, x1.v.i, y1.v.i,
                         color.v.i);
                break;
            }
            case OP_GFX_DISC: {
                Value color = VPOP(); Value rr = VPOP();
                b = VPOP(); c = VPOP();
                a = frame->stack[frame->depth - 1];
                gfx_disc(a.v.fb, c.v.i, b.v.i, rr.v.i, color.v.i);
                break;
            }
            case OP_GFX_GET: {
                b = VPOP(); c = VPOP();
                a = frame->stack[frame->depth - 1];
                int64_t value = -1;
                if (c.v.i >= 0 && b.v.i >= 0 &&
                    c.v.i < a.v.fb->width &&
                    b.v.i < a.v.fb->height) {
                    unsigned char *px = a.v.fb->pixels +
                        ((size_t)b.v.i * (size_t)a.v.fb->width +
                         (size_t)c.v.i) * 3;
                    value = ((int64_t)px[0] << 16) |
                            ((int64_t)px[1] << 8) | px[2];
                }
                VPUSH(value_int(value));
                break;
            }
            case OP_GFX_WIDTH:
                a = frame->stack[frame->depth - 1];
                VPUSH(value_int(a.v.fb->width));
                break;
            case OP_GFX_HEIGHT:
                a = frame->stack[frame->depth - 1];
                VPUSH(value_int(a.v.fb->height));
                break;
            case OP_GFX_SAVE_PPM: {
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                bool ok = false;
                if (a.v.fb->width > 0 && a.v.fb->height > 0) {
                    FILE *f = confined_open(b.v.s, 1);
                    if (f) {
                        char header[64];
                        int hn = snprintf(header, sizeof(header),
                            "P6\n%" PRId64 " %" PRId64 "\n255\n",
                            a.v.fb->width, a.v.fb->height);
                        size_t bytes = (size_t)a.v.fb->width *
                                       (size_t)a.v.fb->height * 3;
                        ok = hn > 0 &&
                            fwrite(header, 1, (size_t)hn, f) ==
                                (size_t)hn &&
                            fwrite(a.v.fb->pixels, 1, bytes, f) ==
                                bytes;
                        if (fclose(f) != 0) ok = false;
                    }
                }
                VPUSH(value_bool(ok));
                break;
            }
            case OP_GFX_BLIT: {
                b = VPOP(); c = VPOP();
                Value src = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                int64_t dx = gfx_clamp_coord(c.v.i);
                int64_t dy = gfx_clamp_coord(b.v.i);
                for (int64_t yy = 0; yy < src.v.fb->height; yy++) {
                    int64_t ty = dy + yy;
                    if (ty < 0 || ty >= a.v.fb->height) continue;
                    for (int64_t xx = 0; xx < src.v.fb->width;
                         xx++) {
                        int64_t tx = dx + xx;
                        if (tx < 0 || tx >= a.v.fb->width)
                            continue;
                        unsigned char *sp = src.v.fb->pixels +
                            ((size_t)yy *
                             (size_t)src.v.fb->width +
                             (size_t)xx) * 3;
                        unsigned char *dp = a.v.fb->pixels +
                            ((size_t)ty *
                             (size_t)a.v.fb->width +
                             (size_t)tx) * 3;
                        dp[0] = sp[0]; dp[1] = sp[1];
                        dp[2] = sp[2];
                    }
                }
                break;
            }
            case OP_GFX_WINDOW_OPEN: {
                Value hh = VPOP(); Value ww = VPOP();
                a = frame->stack[frame->depth - 1];
                bool size_ok = ww.v.i >= 64 && hh.v.i >= 64 &&
                    ww.v.i <= MAX_FRAMEBUFFER_DIM &&
                    hh.v.i <= MAX_FRAMEBUFFER_DIM &&
                    ww.v.i * hh.v.i <= MAX_FRAMEBUFFER_PIXELS;
                uint64_t bytes = sizeof(MWindow) +
                    (size_ok ? (uint64_t)ww.v.i *
                               (uint64_t)hh.v.i * 4 : 0);
                if (!count_alloc(bytes)) {
                    fail("R011: allocation budget of %" PRIu64
                         " exceeded", g_max_allocs);
                    goto done;
                }
                bool ok = false;
                MWindow *win = window_open(a.v.s, ww.v.i, hh.v.i,
                                           &ok);
                Value y = { T_WINDOW, { .win = win } };
                VPUSH(y); VPUSH(value_bool(ok));
                break;
            }
            case OP_GFX_PRESENT: {
                b = frame->stack[frame->depth - 1];
                a = frame->stack[frame->depth - 2];
                VPUSH(value_bool(window_present(a.v.win,
                                                b.v.fb)));
                break;
            }
            case OP_GFX_POLL_KEY: {
                a = frame->stack[frame->depth - 1];
                int64_t key = -1;
                bool ok = window_poll_key(a.v.win, &key);
                VPUSH(value_int(key)); VPUSH(value_bool(ok));
                break;
            }
            case OP_GFX_WINDOW_CLOSE: {
                a = VPOP();
                window_destroy(a.v.win);
                VPUSH(value_bool(true));
                break;
            }
            case OP_GFX_SLEEP_MS: {
                a = VPOP();
                int64_t ms = a.v.i < 0 ? 0
                           : a.v.i > 60000 ? 60000 : a.v.i;
                if (ms > 0) {
#ifdef _WIN32
                    Sleep((DWORD)ms);
#else
                    struct timespec ts;
                    ts.tv_sec = (time_t)(ms / 1000);
                    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
                    nanosleep(&ts, NULL);
#endif
                }
                break;
            }
            case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE:
                a = VPOP();
                if (!a.v.b) {
                    fail(in->op == OP_ASSERT
                             ? "R020: assertion failed in function %"
                               PRIu64
                             : in->op == OP_REQUIRE
                             ? "R021: requirement failed; the caller "
                               "broke the contract of function %" PRIu64
                             : "R022: promise failed; function %"
                               PRIu64 " broke its contract",
                         frame->fn->id);
                    goto done;
                }
                break;
            case OP_REFINE_RANGE: case OP_CHECK_RANGE: {
                a = frame->stack[frame->depth - 1];
                int64_t lo = in->ops[0] ? -(int64_t)in->ops[1]
                                        : (int64_t)in->ops[1];
                int64_t hi = in->ops[2] ? -(int64_t)in->ops[3]
                                        : (int64_t)in->ops[3];
                bool inside = a.v.i >= lo && a.v.i <= hi;
                if (in->op == OP_REFINE_RANGE) {
                    if (!inside) {
                        fail("R023: value %" PRId64 " outside refined "
                             "range [%" PRId64 ", %" PRId64 "]",
                             a.v.i, lo, hi);
                        goto done;
                    }
                } else {
                    VPUSH(value_bool(inside));
                }
                break;
            }
            case OP_PRINT_INT:
                a = VPOP(); printf("%" PRId64, a.v.i); break;
            case OP_PRINT_FLOAT: {
                a = VPOP();
                char num[64];
                int len = format_float_g15(a.v.f, num);
                fwrite(num, 1, (size_t)len, stdout);
                break;
            }
            case OP_PRINT_BOOL:
                a = VPOP(); printf("%s", a.v.b ? "true" : "false"); break;
            case OP_PRINT_STRING: /* borrows: string stays on stack */
                a = frame->stack[frame->depth - 1];
                fwrite(a.v.s->bytes, 1, a.v.s->byte_len, stdout);
                break;
            case OP_PRINT_NEWLINE: putchar('\n'); break;
            case OP_CLOCK_MS: VPUSH(value_int(clock_ms())); break;
            case OP_RANDOM_INT:
                a = VPOP();
                if (a.v.i <= 0) {
                    fail("R008: RANDOM_INT bound must be positive");
                    goto done;
                }
                VPUSH(value_int((int64_t)(next_random() % (uint64_t)a.v.i)));
                break;
            case OP_INT_TO_FLOAT:
                a = VPOP(); VPUSH(value_float((double)a.v.i)); break;
            case OP_FLOAT_TO_INT:
                a = VPOP();
                if (!isfinite(a.v.f) || a.v.f > 9.223372036854776e18 ||
                    a.v.f < -9.223372036854776e18) {
                    fail("R009: float out of int range");
                    goto done;
                }
                VPUSH(value_int((int64_t)a.v.f));
                break;
            default:
                fail("R010: unhandled opcode %" PRIu64, in->op);
                goto done;
        }
    }
    rc = 0;

done:
    /* Free any frames left behind by a runtime error. */
    for (int i = 0; i < frame_count; i++) {
        Frame *f = &frames[i];
        if (f->stack) {
            for (int j = 0; j < f->depth; j++) value_drop(f->stack[j]);
            free(f->stack);
        }
        if (f->locals) {
            for (int j = 0; j < f->fn->total_slots; j++) {
                value_drop(f->locals[j]);
            }
            free(f->locals);
        }
    }
    free(frames);
    g_steps = steps;
    fflush(stdout);
    return rc;
}

/* ------------------------------------------------------------------ */
/* Explain: the human trust surface.                                   */
/*                                                                     */
/* Programs are numbers for machines, but a human handing over or     */
/* receiving one must be able to get the sense of it in seconds.     */
/* Explain therefore leads with a plain summary (what the program     */
/* can do, what it cannot do, seal and checker status, visible       */
/* text, contracts), then readable pseudocode folded from the stack  */
/* instructions by fixed rules from the dictionary. It is generated  */
/* deterministically from the checked program, never by a model, so  */
/* it cannot flatter or invent. The old opcode disassembly remains   */
/* available with --raw for exact review. Explain refuses a program  */
/* the checker refuses, including a broken seal: a summary of an     */
/* unchecked program would be a lie by omission.                     */
/* ------------------------------------------------------------------ */

static char *x_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

static char *x_vfmt(const char *fmt, va_list ap)
    __attribute__((format(printf, 1, 0)));
static char *x_vfmt(const char *fmt, va_list ap) {
    char stack_buf[1024];
    va_list ap2;
    va_copy(ap2, ap);
    int need = vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap);
    if (need < 0) need = 0;
    if (need < (int)sizeof(stack_buf)) {
        va_end(ap2);
        return x_strdup(stack_buf);
    }
    char *buf = NULL;
    size_t buf_len = 0;
    FILE *mem = open_memstream(&buf, &buf_len);
    if (!mem) { fprintf(stderr, "machina: out of memory\n"); exit(1); }
    vfprintf(mem, fmt, ap2);
    fclose(mem);
    va_end(ap2);
    return buf;
}

static char *x_fmt(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));
static char *x_fmt(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char *buf = x_vfmt(fmt, ap);
    va_end(ap);
    return buf;
}

static char *x_join2(const char *a, const char *b) {
    return x_fmt("%s%s", a, b);
}

/* Type in words a seasoned developer and a normal human both read. */
static char *x_type_words(Program *prog, int t) {
    switch (t) {
        case T_VOID: return x_strdup("nothing");
        case T_INT: return x_strdup("integer");
        case T_FLOAT: return x_strdup("float");
        case T_BOOL: return x_strdup("boolean");
        case T_STRING: return x_strdup("string");
        case T_ARRAY: return x_strdup("array of integers");
        case T_BUILDER: return x_strdup("string builder");
        case T_FILE: return x_strdup("file handle");
        case T_MAP: return x_strdup("map from string to integer");
        case T_FARRAY: return x_strdup("array of floats");
        case T_FRAMEBUFFER: return x_strdup("framebuffer picture");
        case T_WINDOW: return x_strdup("window");
        default:
            if (t >= RECORD_TYPE_BASE &&
                t - RECORD_TYPE_BASE < (int)prog->shape_count) {
                return x_fmt("record (shape %" PRIu64 ")",
                             prog->shapes[t - RECORD_TYPE_BASE].id);
            }
            return x_strdup("value");
    }
}

struct XEffectWord {
    uint64_t bit;
    const char *can;
    const char *cannot;
};
static const struct XEffectWord X_EFFECTS[] = {
    { E_CONSOLE,  "print to the console", "print to the console" },
    { E_INPUT,    "read input from the user", "read input from the user" },
    { E_CLOCK,    "read the clock", "read the clock" },
    { E_RANDOM,   "use randomness", "use randomness" },
    { E_FILE,     "read and write files inside the allowed folder only",
                  "touch files" },
    { E_GRAPHICS, "draw pictures into a framebuffer and open a window",
                  "draw graphics or open a window" },
    { E_NETWORK,  "use the network", "use the network" },
    { E_AUDIO,    "play audio", "play audio" },
};
#define X_EFFECT_COUNT (sizeof(X_EFFECTS) / sizeof(X_EFFECTS[0]))

/* Print an effect mask as a plain list, never as a bare number. */
static void x_print_effects(uint64_t mask, bool can) {
    size_t total = 0, seen = 0;
    for (size_t i = 0; i < X_EFFECT_COUNT; i++) {
        bool has = (mask & X_EFFECTS[i].bit) != 0;
        if (has == can) total++;
    }
    if (total == 0) {
        printf(can ? "nothing outside itself; it only computes"
                   : "nothing; every effect is declared");
        return;
    }
    for (size_t i = 0; i < X_EFFECT_COUNT; i++) {
        bool has = (mask & X_EFFECTS[i].bit) != 0;
        if (has != can) continue;
        seen++;
        if (seen > 1) printf(seen == total ? (total == 2 ? " and " : ", and ")
                                           : ", ");
        printf("%s", can ? X_EFFECTS[i].can : X_EFFECTS[i].cannot);
    }
}

/* One folded expression on the simulated stack. */
typedef struct {
    char *text;
    char *statement_text; /* for flag results: the plain statement */
    char *flag_note;      /* what ignoring this flag means */
    int prec;             /* binding strength, for parentheses */
    int type;             /* internal type code, -1 unknown */
    int origin_slot;      /* slot it was loaded from, -1 none */
    bool simple;          /* a name or literal, safe to repeat */
    bool side_effect;     /* repeating the text would repeat work */
    bool silent_drop;     /* dropping it needs no line */
    bool is_flag;         /* an ok/replaced/found boolean result */
    bool flag_on_value;   /* flag note belongs to the value below */
    bool has_int;
    int64_t int_value;
} XExpr;

static XExpr *x_expr(char *text, int prec, int type) {
    XExpr *e = xcalloc(1, sizeof(XExpr));
    e->text = text;
    e->prec = prec;
    e->type = type;
    e->origin_slot = -1;
    return e;
}

static void x_expr_free(XExpr *e) {
    if (!e) return;
    free(e->text);
    free(e->statement_text);
    free(e->flag_note);
    free(e);
}

static XExpr *x_expr_clone(const XExpr *e) {
    XExpr *c = xcalloc(1, sizeof(XExpr));
    *c = *e;
    c->text = x_strdup(e->text);
    c->statement_text = e->statement_text ? x_strdup(e->statement_text) : NULL;
    c->flag_note = e->flag_note ? x_strdup(e->flag_note) : NULL;
    return c;
}

typedef struct {
    XExpr **items;
    size_t count;
    size_t cap;
} XStack;

static void x_stack_push(XStack *s, XExpr *e) {
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->items = xrealloc(s->items, s->cap * sizeof(XExpr *));
    }
    s->items[s->count++] = e;
}

static XExpr *x_stack_pop(XStack *s) {
    if (s->count == 0) {
        XExpr *e = x_expr(x_strdup("unknown value"), 8, -1);
        e->simple = true;
        return e;
    }
    return s->items[--s->count];
}

static XExpr *x_stack_peek(XStack *s) {
    if (s->count == 0) {
        x_stack_push(s, x_expr(x_strdup("unknown value"), 8, -1));
    }
    return s->items[s->count - 1];
}

static void x_stack_clear(XStack *s) {
    for (size_t i = 0; i < s->count; i++) x_expr_free(s->items[i]);
    free(s->items);
    s->items = NULL;
    s->count = s->cap = 0;
}

static XStack x_stack_clone(const XStack *s) {
    XStack c = { NULL, 0, 0 };
    for (size_t i = 0; i < s->count; i++) {
        x_stack_push(&c, x_expr_clone(s->items[i]));
    }
    return c;
}

typedef struct {
    Program *prog;
    Function *fn;
    char **lines;
    size_t line_count;
    size_t line_cap;
    int temp_count;
    int slot_types[MAX_SLOTS];
    bool *jump_targets;
    size_t suppress_label_once;
    bool *label_has_stack;
    XStack *label_stacks;
} XCtx;

static void x_line(XCtx *ctx, int indent, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
static void x_line(XCtx *ctx, int indent, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char *body = x_vfmt(fmt, ap);
    va_end(ap);
    char *line = xmalloc((size_t)indent * 2 + strlen(body) + 1);
    memset(line, ' ', (size_t)indent * 2);
    strcpy(line + (size_t)indent * 2, body);
    free(body);
    if (ctx->line_count == ctx->line_cap) {
        ctx->line_cap = ctx->line_cap ? ctx->line_cap * 2 : 32;
        ctx->lines = xrealloc(ctx->lines, ctx->line_cap * sizeof(char *));
    }
    ctx->lines[ctx->line_count++] = line;
}

static void x_annotate_last_line(XCtx *ctx, const char *note) {
    if (ctx->line_count == 0 || !note) return;
    char *old = ctx->lines[ctx->line_count - 1];
    if (strstr(old, note)) return;
    ctx->lines[ctx->line_count - 1] = x_fmt("%s (%s)", old, note);
    free(old);
}

static char *x_slot_name(XCtx *ctx, uint64_t slot) {
    if (slot < (uint64_t)ctx->fn->param_count) {
        return x_fmt("arg%" PRIu64, slot);
    }
    return x_fmt("local%" PRIu64, slot - (uint64_t)ctx->fn->param_count);
}

/* Give a complex expression a temp name, with the work on its own
   line, so later lines can repeat the name safely. */
static void x_materialize(XCtx *ctx, int indent, XExpr *e) {
    char *name = x_fmt("temp%d", ++ctx->temp_count);
    x_line(ctx, indent, "%s = %s", name, e->text);
    free(e->text);
    free(e->statement_text);
    e->statement_text = NULL;
    e->text = name;
    e->prec = 8;
    e->simple = true;
    e->side_effect = false;
    e->origin_slot = -1;
    e->silent_drop = false;
    e->is_flag = false;
    free(e->flag_note);
    e->flag_note = NULL;
    e->has_int = false;
}

static char *x_paren(const XExpr *e, int parent_prec, bool right) {
    bool need = e->prec < parent_prec ||
                (right && e->prec == parent_prec && parent_prec < 8);
    if (need) return x_fmt("(%s)", e->text);
    return x_strdup(e->text);
}

static char *x_quoted_string(const Instr *in, size_t cap_cp) {
    size_t shown = in->str_len < cap_cp ? in->str_len : cap_cp;
    size_t cap = shown * 4 + 64;
    char *buf = xmalloc(cap);
    size_t pos = 0;
    buf[pos++] = '"';
    for (size_t i = 0; i < shown; i++) {
        uint64_t cp = in->str[i];
        const char *esc = NULL;
        if (cp == '"') esc = "\\\"";
        else if (cp == '\\') esc = "\\\\";
        else if (cp == '\n') esc = "\\n";
        else if (cp == '\r') esc = "\\r";
        else if (cp == '\t') esc = "\\t";
        if (esc) {
            size_t n = strlen(esc);
            memcpy(buf + pos, esc, n);
            pos += n;
        } else if (cp < 0x20 || cp == 0x7f) {
            pos += (size_t)snprintf(buf + pos, cap - pos,
                                    "\\u{%" PRIx64 "}", cp);
        } else {
            pos += (size_t)encode_utf8(cp, buf + pos);
        }
    }
    buf[pos++] = '"';
    buf[pos] = '\0';
    if (in->str_len > cap_cp) {
        char *out = x_fmt("%s (truncated, %zu characters total)",
                          buf, in->str_len);
        free(buf);
        return out;
    }
    return buf;
}

static void x_record_label_stack(XCtx *ctx, size_t target, XStack *stack) {
    if (target >= ctx->fn->instr_count) return;
    if (ctx->label_has_stack[target]) return;
    ctx->label_stacks[target] = x_stack_clone(stack);
    ctx->label_has_stack[target] = true;
}

static void x_clear_label_stacks(XCtx *ctx, size_t start, size_t end) {
    if (end > ctx->fn->instr_count) end = ctx->fn->instr_count;
    for (size_t i = start; i < end; i++) {
        if (ctx->label_has_stack[i]) {
            x_stack_clear(&ctx->label_stacks[i]);
            ctx->label_has_stack[i] = false;
        }
    }
}

/* Before a jump, name every pending value, so the label it lands on
   can refer to the same names. */
static void x_materialize_stack(XCtx *ctx, int indent, XStack *stack) {
    for (size_t i = 0; i < stack->count; i++) {
        XExpr *e = stack->items[i];
        if (!e->simple || e->side_effect) x_materialize(ctx, indent, e);
    }
}

/* A borrowed owner stays below the result. If it came from a slot,
   storing it back or dropping it is a real line. If it is a literal
   or a folded value, dropping it after the read needs no line. */
static void x_borrow_owner(XCtx *ctx, int indent, XExpr *owner) {
    if (owner->side_effect) x_materialize(ctx, indent, owner);
    else if (owner->origin_slot < 0) owner->silent_drop = true;
}

static void x_push_flag(XStack *stack, char *text, char *statement_text,
                        const char *note, bool on_value) {
    XExpr *e = x_expr(text, 8, T_BOOL);
    e->statement_text = statement_text;
    e->flag_note = x_strdup(note);
    e->is_flag = true;
    e->flag_on_value = on_value;
    e->side_effect = true;
    x_stack_push(stack, e);
}

static void x_binary(XStack *stack, const char *symbol, int prec,
                     int result_type) {
    bool assoc = strcmp(symbol, "+") == 0 || strcmp(symbol, "*") == 0 ||
                 strcmp(symbol, "and") == 0 || strcmp(symbol, "or") == 0;
    XExpr *b = x_stack_pop(stack);
    XExpr *a = x_stack_pop(stack);
    char *at = x_paren(a, prec, false);
    char *bt = assoc && b->prec == prec ? x_strdup(b->text)
                                        : x_paren(b, prec, true);
    XExpr *e = x_expr(x_fmt("%s %s %s", at, symbol, bt), prec,
                      result_type >= 0 ? result_type : a->type);
    e->side_effect = a->side_effect || b->side_effect;
    free(at);
    free(bt);
    x_expr_free(a);
    x_expr_free(b);
    x_stack_push(stack, e);
}

static char *x_negated(const XExpr *e) {
    static const struct { const char *from; const char *to; } flips[] = {
        { " == ", " != " }, { " != ", " == " },
        { " <= ", " > " },  { " >= ", " < " },
        { " < ", " >= " },  { " > ", " <= " },
    };
    if (strncmp(e->text, "not ", 4) == 0) return x_strdup(e->text + 4);
    for (size_t i = 0; i < sizeof(flips) / sizeof(flips[0]); i++) {
        const char *hit = strstr(e->text, flips[i].from);
        if (hit && e->prec >= 3 && e->prec <= 4) {
            return x_fmt("%.*s%s%s", (int)(hit - e->text), e->text,
                         flips[i].to, hit + strlen(flips[i].from));
        }
    }
    if (e->prec >= 8) return x_fmt("not %s", e->text);
    return x_fmt("not (%s)", e->text);
}

static void x_render_range(XCtx *ctx, size_t start, size_t end,
                           int indent, XStack *stack,
                           size_t suppress_label);

/* Snapshot for structured-render trials: if the shape does not fit,
   roll back every line and name the trial produced and fall back to
   labeled steps. Never force structure that is not there. */
typedef struct {
    size_t line_count;
    int temp_count;
    int slot_types[MAX_SLOTS];
    XStack stack;
} XSnapshot;

static XSnapshot x_snapshot(XCtx *ctx, XStack *stack) {
    XSnapshot s;
    s.line_count = ctx->line_count;
    s.temp_count = ctx->temp_count;
    memcpy(s.slot_types, ctx->slot_types, sizeof(s.slot_types));
    s.stack = x_stack_clone(stack);
    return s;
}

static void x_rollback(XCtx *ctx, XStack *stack, XSnapshot *snap,
                       size_t clear_start, size_t clear_end) {
    while (ctx->line_count > snap->line_count) {
        free(ctx->lines[--ctx->line_count]);
    }
    ctx->temp_count = snap->temp_count;
    memcpy(ctx->slot_types, snap->slot_types, sizeof(ctx->slot_types));
    x_stack_clear(stack);
    *stack = snap->stack;
    snap->stack.items = NULL;
    snap->stack.count = snap->stack.cap = 0;
    x_clear_label_stacks(ctx, clear_start, clear_end);
}

static void x_snapshot_done(XSnapshot *snap) {
    x_stack_clear(&snap->stack);
}

/* True if some jump outside [src_start, src_end) lands inside
   [dst_start, dst_end): structuring would hide that entry point. */
static bool x_external_target(XCtx *ctx, size_t src_start, size_t src_end,
                              size_t dst_start, size_t dst_end) {
    Function *fn = ctx->fn;
    for (size_t pc = 0; pc < fn->instr_count; pc++) {
        Instr *in = &fn->instrs[pc];
        if (in->op != OP_JMP && in->op != OP_JMP_IF_FALSE) continue;
        size_t target = (size_t)in->ops[0];
        if (target >= dst_start && target < dst_end &&
            (pc < src_start || pc >= src_end)) {
            return true;
        }
    }
    return false;
}

/* True if a jump inside [start, end) leaves the range to somewhere
   other than the allowed exit. */
static bool x_jump_leaves(XCtx *ctx, size_t start, size_t end,
                          size_t allowed_exit) {
    Function *fn = ctx->fn;
    for (size_t pc = start; pc < end; pc++) {
        Instr *in = &fn->instrs[pc];
        if (in->op != OP_JMP && in->op != OP_JMP_IF_FALSE) continue;
        size_t target = (size_t)in->ops[0];
        if ((target < start || target >= end) && target != allowed_exit) {
            return true;
        }
    }
    return false;
}

static bool x_try_while(XCtx *ctx, size_t *pc_io, size_t end,
                        int indent, XStack *stack) {
    Function *fn = ctx->fn;
    size_t pc = *pc_io;
    if (stack->count != 0) return false;
    /* Find: condition, jump-if-false to exit, body, jump back here. */
    size_t jf = SIZE_MAX, exit_pc = 0;
    for (size_t i = pc; i < end; i++) {
        Instr *in = &fn->instrs[i];
        if (in->op == OP_JMP || in->op == OP_RETURN ||
            in->op == OP_HALT) {
            break;
        }
        if (in->op == OP_JMP_IF_FALSE) {
            size_t target = (size_t)in->ops[0];
            if (target > i + 1 && target <= end && target >= 2 &&
                fn->instrs[target - 1].op == OP_JMP &&
                (size_t)fn->instrs[target - 1].ops[0] == pc) {
                jf = i;
                exit_pc = target;
            }
            break;
        }
    }
    if (jf == SIZE_MAX) return false;
    if (x_external_target(ctx, pc, exit_pc, pc, exit_pc)) return false;
    if (x_jump_leaves(ctx, jf + 1, exit_pc - 1, exit_pc)) return false;

    XSnapshot snap = x_snapshot(ctx, stack);
    x_render_range(ctx, pc, jf, indent, stack, pc);
    if (ctx->line_count != snap.line_count || stack->count != 1) {
        x_rollback(ctx, stack, &snap, pc, exit_pc);
        return false;
    }
    XExpr *cond = x_stack_pop(stack);
    x_line(ctx, indent, "while %s:", cond->text);
    x_expr_free(cond);
    x_render_range(ctx, jf + 1, exit_pc - 1, indent + 1, stack, SIZE_MAX);
    if (stack->count != 0) {
        x_rollback(ctx, stack, &snap, pc, exit_pc);
        return false;
    }
    x_snapshot_done(&snap);
    bool only_jf = true;
    for (size_t i = 0; i < fn->instr_count; i++) {
        Instr *in = &fn->instrs[i];
        if ((in->op == OP_JMP || in->op == OP_JMP_IF_FALSE) &&
            (size_t)in->ops[0] == exit_pc && i != jf) {
            only_jf = false;
        }
    }
    if (only_jf) ctx->suppress_label_once = exit_pc;
    *pc_io = exit_pc;
    return true;
}

static bool x_try_if(XCtx *ctx, size_t *pc_io, size_t end,
                     int indent, XStack *stack) {
    Function *fn = ctx->fn;
    size_t pc = *pc_io;
    size_t target = (size_t)fn->instrs[pc].ops[0];
    if (stack->count != 1) return false;
    if (target <= pc + 1 || target > end) return false;
    size_t block_end = target;
    size_t else_start = SIZE_MAX, structured_end = target;
    if (block_end >= 1 && fn->instrs[block_end - 1].op == OP_JMP) {
        size_t jump_to = (size_t)fn->instrs[block_end - 1].ops[0];
        if (jump_to > target && jump_to <= end) {
            else_start = target;
            structured_end = jump_to;
            block_end = target - 1;
        }
    }
    if (x_external_target(ctx, pc, structured_end, pc + 1,
                          structured_end)) {
        return false;
    }
    if (x_jump_leaves(ctx, pc + 1, block_end, structured_end)) return false;
    if (else_start != SIZE_MAX &&
        x_jump_leaves(ctx, else_start, structured_end, structured_end)) {
        return false;
    }

    XSnapshot snap = x_snapshot(ctx, stack);
    XExpr *cond = x_stack_pop(stack);
    x_line(ctx, indent, "if %s:", cond->text);
    x_expr_free(cond);
    x_render_range(ctx, pc + 1, block_end, indent + 1, stack, SIZE_MAX);
    if (stack->count != 0) {
        x_rollback(ctx, stack, &snap, pc, structured_end);
        return false;
    }
    if (else_start != SIZE_MAX) {
        x_line(ctx, indent, "else:");
        x_render_range(ctx, else_start, structured_end, indent + 1,
                       stack, else_start);
        if (stack->count != 0) {
            x_rollback(ctx, stack, &snap, pc, structured_end);
            return false;
        }
    }
    x_snapshot_done(&snap);
    if (structured_end == target) {
        bool only_jf = true;
        for (size_t i = 0; i < fn->instr_count; i++) {
            Instr *in = &fn->instrs[i];
            if ((in->op == OP_JMP || in->op == OP_JMP_IF_FALSE) &&
                (size_t)in->ops[0] == structured_end && i != pc) {
                only_jf = false;
            }
        }
        if (only_jf) ctx->suppress_label_once = structured_end;
    }
    *pc_io = structured_end;
    return true;
}

static void x_flush_stack(XCtx *ctx, int indent, XStack *stack) {
    while (stack->count > 0) {
        XExpr *e = x_stack_pop(stack);
        if (e->is_flag && e->statement_text) {
            x_line(ctx, indent, "%s (%s)", e->statement_text,
                   e->flag_note ? e->flag_note : "result ignored");
        } else if (!e->silent_drop) {
            x_line(ctx, indent, "discard %s", e->text);
        }
        x_expr_free(e);
    }
}

/* Render one instruction. Returns how many extra instructions were
   consumed (a following print-newline folded into a print line). */
static size_t x_render_instr(XCtx *ctx, size_t pc, size_t end,
                             int indent, XStack *stack) {
    Program *prog = ctx->prog;
    Function *fn = ctx->fn;
    Instr *in = &fn->instrs[pc];
    uint64_t op = in->op;
    bool newline_next = pc + 1 < end &&
                        fn->instrs[pc + 1].op == OP_PRINT_NEWLINE &&
                        !ctx->jump_targets[pc + 1];
    /* Print string borrows, so the common shape is print, pop,
       print newline. Fold all three into one print line. */
    bool newline_after_pop = op == OP_PRINT_STRING && pc + 2 < end &&
        fn->instrs[pc + 1].op == OP_POP &&
        fn->instrs[pc + 2].op == OP_PRINT_NEWLINE &&
        !ctx->jump_targets[pc + 1] && !ctx->jump_targets[pc + 2];
    size_t newline_extra = newline_next ? 1
                           : newline_after_pop ? 2 : 0;

    switch (op) {
        case OP_PUSH_INT: {
            int64_t v = in->ops[0] ? -(int64_t)in->ops[1]
                                   : (int64_t)in->ops[1];
            XExpr *e = x_expr(x_fmt("%" PRId64, v), 8, T_INT);
            e->simple = true;
            e->has_int = true;
            e->int_value = v;
            x_stack_push(stack, e);
            return 0;
        }
        case OP_PUSH_FLOAT: {
            double val = (double)in->ops[1];
            for (uint64_t k = 0; k < in->ops[2]; k++) val /= 10.0;
            if (in->ops[0]) val = -val;
            char num[64];
            format_float_g15(val, num);
            if (!strchr(num, '.') && !strchr(num, 'e')) {
                strncat(num, ".0", sizeof(num) - strlen(num) - 1);
            }
            XExpr *e = x_expr(x_strdup(num), 8, T_FLOAT);
            e->simple = true;
            x_stack_push(stack, e);
            return 0;
        }
        case OP_PUSH_BOOL: {
            XExpr *e = x_expr(x_strdup(in->ops[0] ? "true" : "false"),
                              8, T_BOOL);
            e->simple = true;
            x_stack_push(stack, e);
            return 0;
        }
        case OP_PUSH_STRING: {
            XExpr *e = x_expr(x_quoted_string(in, 200), 8, T_STRING);
            e->simple = true;
            x_stack_push(stack, e);
            return 0;
        }
        case OP_POP: {
            XExpr *e = x_stack_pop(stack);
            if (e->is_flag) {
                if (e->flag_on_value && stack->count > 0) {
                    XExpr *below = x_stack_peek(stack);
                    char *joined = x_fmt("%s (%s)", below->text,
                                         e->flag_note);
                    free(below->text);
                    below->text = joined;
                    below->prec = 8;
                } else if (e->statement_text) {
                    x_line(ctx, indent, "%s (%s)", e->statement_text,
                           e->flag_note);
                } else {
                    x_annotate_last_line(ctx, e->flag_note);
                }
            } else if (e->silent_drop) {
                /* Borrowed key, printed string, split field: the
                   line that used it already says what happened. */
            } else if (e->origin_slot >= 0 && e->simple &&
                       e->type >= 0 && is_owned(e->type)) {
                bool exits_next = pc + 1 < end &&
                    (fn->instrs[pc + 1].op == OP_RETURN ||
                     fn->instrs[pc + 1].op == OP_HALT);
                bool named_below = false;
                for (size_t i = 0; i < stack->count; i++) {
                    if (strstr(stack->items[i]->text, e->text)) {
                        named_below = true;
                    }
                }
                if (!exits_next && !named_below) {
                    x_line(ctx, indent, "drop %s (frees it)", e->text);
                }
            } else {
                x_line(ctx, indent, "discard %s", e->text);
            }
            x_expr_free(e);
            return 0;
        }
        case OP_DUP: {
            XExpr *top = x_stack_peek(stack);
            if (top->side_effect) x_materialize(ctx, indent, top);
            x_stack_push(stack, x_expr_clone(top));
            return 0;
        }
        case OP_SWAP: {
            XExpr *b = x_stack_pop(stack);
            XExpr *a = x_stack_pop(stack);
            x_stack_push(stack, b);
            x_stack_push(stack, a);
            return 0;
        }
        case OP_CLONE: {
            /* Clone keeps the original below the copy: two owners. */
            XExpr *a = x_stack_peek(stack);
            if (a->side_effect || a->origin_slot >= 0) {
                x_materialize(ctx, indent, a);
            }
            XExpr *e = x_expr(x_fmt("clone(%s)", a->text), 8, a->type);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_ADD: x_binary(stack, "+", 5, -1); return 0;
        case OP_SUB: x_binary(stack, "-", 5, -1); return 0;
        case OP_MUL: x_binary(stack, "*", 6, -1); return 0;
        case OP_DIV: x_binary(stack, "/", 6, -1); return 0;
        case OP_MOD: x_binary(stack, "%", 6, T_INT); return 0;
        case OP_NEG: {
            XExpr *a = x_stack_pop(stack);
            if (a->has_int) {
                a->int_value = -a->int_value;
                free(a->text);
                a->text = x_fmt("%" PRId64, a->int_value);
                x_stack_push(stack, a);
            } else {
                char *at = x_paren(a, 7, false);
                XExpr *e = x_expr(x_fmt("-%s", at), 7, a->type);
                e->side_effect = a->side_effect;
                free(at);
                x_expr_free(a);
                x_stack_push(stack, e);
            }
            return 0;
        }
        case OP_EQ: x_binary(stack, "==", 3, T_BOOL); return 0;
        case OP_NE: x_binary(stack, "!=", 3, T_BOOL); return 0;
        case OP_LT: x_binary(stack, "<", 4, T_BOOL); return 0;
        case OP_LE: x_binary(stack, "<=", 4, T_BOOL); return 0;
        case OP_GT: x_binary(stack, ">", 4, T_BOOL); return 0;
        case OP_GE: x_binary(stack, ">=", 4, T_BOOL); return 0;
        case OP_AND: x_binary(stack, "and", 2, T_BOOL); return 0;
        case OP_OR: x_binary(stack, "or", 1, T_BOOL); return 0;
        case OP_NOT: {
            XExpr *a = x_stack_pop(stack);
            XExpr *e = x_expr(x_negated(a), 2, T_BOOL);
            e->side_effect = a->side_effect;
            x_expr_free(a);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_LOAD: {
            char *name = x_slot_name(ctx, in->ops[0]);
            int type = in->ops[0] < MAX_SLOTS
                           ? ctx->slot_types[in->ops[0]] : -1;
            XExpr *e = x_expr(name, 8, type);
            e->simple = true;
            e->origin_slot = (int)in->ops[0];
            x_stack_push(stack, e);
            return 0;
        }
        case OP_STORE: {
            XExpr *a = x_stack_pop(stack);
            if (a->origin_slot == (int)in->ops[0] && a->simple) {
                /* Borrowed owner stored back where it came from. */
            } else {
                char *name = x_slot_name(ctx, in->ops[0]);
                x_line(ctx, indent, "%s = %s", name, a->text);
                free(name);
            }
            if (in->ops[0] < MAX_SLOTS && a->type >= 0) {
                ctx->slot_types[in->ops[0]] = a->type;
            }
            x_expr_free(a);
            return 0;
        }
        case OP_DROP_LOCAL: {
            char *name = x_slot_name(ctx, in->ops[0]);
            int type = in->ops[0] < MAX_SLOTS
                           ? ctx->slot_types[in->ops[0]] : -1;
            if (type == T_FILE) {
                x_line(ctx, indent, "close %s by dropping it", name);
            } else if (type >= 0 && is_owned(type)) {
                x_line(ctx, indent, "drop %s (frees its memory)", name);
            } else {
                x_line(ctx, indent, "drop %s", name);
            }
            free(name);
            return 0;
        }
        case OP_JMP: {
            size_t target = (size_t)in->ops[0];
            x_materialize_stack(ctx, indent, stack);
            x_record_label_stack(ctx, target, stack);
            x_line(ctx, indent, "go to step %zu", target);
            return 0;
        }
        case OP_JMP_IF_FALSE: {
            size_t target = (size_t)in->ops[0];
            XExpr *cond = x_stack_pop(stack);
            x_materialize_stack(ctx, indent, stack);
            x_record_label_stack(ctx, target, stack);
            char *neg = x_negated(cond);
            x_line(ctx, indent, "if %s, go to step %zu", neg, target);
            free(neg);
            x_expr_free(cond);
            return 0;
        }
        case OP_CALL: {
            Function *callee = find_function(prog, in->ops[0]);
            size_t argc = (size_t)in->ops[1];
            XExpr **args = xcalloc(argc ? argc : 1, sizeof(XExpr *));
            for (size_t i = argc; i-- > 0;) args[i] = x_stack_pop(stack);
            char *text = x_fmt("function%" PRIu64 "(", in->ops[0]);
            for (size_t i = 0; i < argc; i++) {
                char *joined = x_fmt("%s%s%s", text, i ? ", " : "",
                                     args[i]->text);
                free(text);
                text = joined;
                x_expr_free(args[i]);
            }
            free(args);
            char *closed = x_join2(text, ")");
            free(text);
            if (callee && callee->return_type == T_VOID) {
                x_line(ctx, indent, "call %s", closed);
                free(closed);
            } else {
                XExpr *e = x_expr(closed, 8,
                                  callee ? callee->return_type : -1);
                e->side_effect = true;
                x_stack_push(stack, e);
            }
            return 0;
        }
        case OP_RETURN: {
            if (fn->return_type == T_VOID) {
                x_line(ctx, indent, "return");
            } else {
                XExpr *a = x_stack_pop(stack);
                x_line(ctx, indent, "return %s", a->text);
                x_expr_free(a);
            }
            return 0;
        }
        case OP_HALT:
            x_line(ctx, indent, "stop");
            return 0;
        case OP_ARRAY_NEW: case OP_FARRAY_NEW:
        case OP_BUILDER_NEW: case OP_MAP_NEW: {
            XExpr *a = x_stack_pop(stack);
            const char *what = op == OP_ARRAY_NEW ? "new array of integers"
                : op == OP_FARRAY_NEW ? "new array of floats"
                : op == OP_BUILDER_NEW ? "new string builder"
                : "new map";
            const char *arg = op == OP_BUILDER_NEW ||
                              op == OP_MAP_NEW ? "capacity " : "length ";
            int type = op == OP_ARRAY_NEW ? T_ARRAY
                : op == OP_FARRAY_NEW ? T_FARRAY
                : op == OP_BUILDER_NEW ? T_BUILDER : T_MAP;
            XExpr *e = x_expr(x_fmt("%s (%s%s)", what, arg, a->text),
                              5, type);
            e->side_effect = a->side_effect;
            x_expr_free(a);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_ARRAY_GET: case OP_FARRAY_GET: {
            XExpr *index = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("%s[%s]", owner->text, index->text),
                              8, op == OP_ARRAY_GET ? T_INT : T_FLOAT);
            e->side_effect = index->side_effect;
            x_expr_free(index);
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_ARRAY_SET: case OP_FARRAY_SET: {
            XExpr *value = x_stack_pop(stack);
            XExpr *index = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            x_line(ctx, indent, "%s[%s] = %s", owner->text,
                   index->text, value->text);
            x_expr_free(index);
            x_expr_free(value);
            x_stack_push(stack, owner);
            return 0;
        }
        case OP_ARRAY_LEN: case OP_FARRAY_LEN:
        case OP_STRING_LEN: case OP_MAP_LEN: {
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            const char *what = op == OP_MAP_LEN ? "entry count of"
                                               : "length of";
            XExpr *e = x_expr(x_fmt("%s %s", what, owner->text), 5, T_INT);
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_STRING_GET: {
            XExpr *index = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("character code at %s[%s]",
                                    owner->text, index->text), 5, T_INT);
            e->side_effect = index->side_effect;
            x_expr_free(index);
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_STRING_CONCAT: {
            XExpr *b = x_stack_pop(stack);
            XExpr *a = x_stack_pop(stack);
            XExpr *e = x_expr(x_fmt("join(%s, %s)", a->text, b->text),
                              8, T_STRING);
            e->side_effect = a->side_effect || b->side_effect;
            x_expr_free(a);
            x_expr_free(b);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_STRING_PUSH: {
            XExpr *cp = x_stack_pop(stack);
            XExpr *a = x_stack_pop(stack);
            XExpr *e = x_expr(x_fmt("append character code %s to %s",
                                    cp->text, a->text), 5, T_STRING);
            e->side_effect = a->side_effect || cp->side_effect;
            x_expr_free(a);
            x_expr_free(cp);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_INT_TO_STRING: {
            XExpr *a = x_stack_pop(stack);
            XExpr *e = x_expr(x_fmt("text of %s", a->text), 5, T_STRING);
            e->side_effect = a->side_effect;
            x_expr_free(a);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_BUILDER_PUSH_STRING: case OP_BUILDER_PUSH_INT:
        case OP_BUILDER_PUSH_CP: {
            XExpr *value = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            const char *what = op == OP_BUILDER_PUSH_CP
                ? "append character code" : "append";
            x_line(ctx, indent, "%s %s to %s", what, value->text,
                   owner->text);
            x_stack_push(stack, owner);
            if (op == OP_BUILDER_PUSH_STRING) {
                value->silent_drop = true;
                x_stack_push(stack, value);
            } else {
                x_expr_free(value);
            }
            return 0;
        }
        case OP_BUILDER_FINISH: {
            XExpr *a = x_stack_pop(stack);
            XExpr *e = x_expr(x_fmt("finished text of %s", a->text),
                              5, T_STRING);
            e->side_effect = a->side_effect;
            x_expr_free(a);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_ARRAY_PUSH: case OP_FARRAY_PUSH: {
            XExpr *value = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            x_line(ctx, indent, "append %s to %s", value->text,
                   owner->text);
            x_expr_free(value);
            x_stack_push(stack, owner);
            return 0;
        }
        case OP_ARRAY_POP: case OP_FARRAY_POP: {
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("last value popped from %s",
                                    owner->text), 8,
                              op == OP_ARRAY_POP ? T_INT : T_FLOAT);
            e->side_effect = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            x_push_flag(stack,
                        x_fmt("that pop from %s found a value",
                              owner->text),
                        NULL, "empty flag ignored", true);
            return 0;
        }
        case OP_ARRAY_SORT: {
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            x_line(ctx, indent, "sort %s in place, smallest first",
                   owner->text);
            x_stack_push(stack, owner);
            return 0;
        }
        case OP_RECORD_NEW: {
            Shape *shape = find_shape(prog, in->ops[0]);
            int fields = shape ? shape->field_count : 0;
            XExpr **vals = xcalloc(fields ? fields : 1, sizeof(XExpr *));
            for (int i = fields; i-- > 0;) vals[i] = x_stack_pop(stack);
            char *text = x_fmt("new record (shape %" PRIu64 ") with ",
                               in->ops[0]);
            for (int i = 0; i < fields; i++) {
                char *joined = x_fmt("%s%sfield %d = %s", text,
                                     i ? ", " : "", i, vals[i]->text);
                free(text);
                text = joined;
                x_expr_free(vals[i]);
            }
            free(vals);
            int type = shape ? RECORD_TYPE_BASE +
                               (int)(shape - prog->shapes) : -1;
            x_stack_push(stack, x_expr(text, 5, type));
            return 0;
        }
        case OP_RECORD_GET: {
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            int type = -1;
            if (owner->type >= RECORD_TYPE_BASE &&
                owner->type - RECORD_TYPE_BASE <
                    (int)prog->shape_count) {
                Shape *shape = &prog->shapes[owner->type -
                                             RECORD_TYPE_BASE];
                if (in->ops[0] < (uint64_t)shape->field_count) {
                    type = shape->field_types[in->ops[0]];
                }
            }
            XExpr *e = x_expr(x_fmt("%s.field%" PRIu64, owner->text,
                                    in->ops[0]), 8, type);
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_RECORD_SET: {
            XExpr *value = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            x_line(ctx, indent, "%s.field%" PRIu64 " = %s", owner->text,
                   in->ops[0], value->text);
            x_expr_free(value);
            x_stack_push(stack, owner);
            return 0;
        }
        case OP_RECORD_SPLIT: {
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            x_line(ctx, indent, "split %s into its fields", owner->text);
            Shape *shape = NULL;
            if (owner->type >= RECORD_TYPE_BASE &&
                owner->type - RECORD_TYPE_BASE <
                    (int)prog->shape_count) {
                shape = &prog->shapes[owner->type - RECORD_TYPE_BASE];
            }
            int fields = shape ? shape->field_count : 0;
            for (int i = 0; i < fields; i++) {
                XExpr *e = x_expr(x_fmt("field %d from %s", i,
                                        owner->text), 8,
                                  shape->field_types[i]);
                e->silent_drop = true;
                x_stack_push(stack, e);
            }
            x_expr_free(owner);
            return 0;
        }
        case OP_MAP_PUT: {
            XExpr *value = x_stack_pop(stack);
            XExpr *key = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            char *statement = x_fmt("%s[%s] = %s", owner->text,
                                    key->text, value->text);
            char *flag_text = x_fmt("putting %s in %s replaced an "
                                    "old value", key->text, owner->text);
            x_expr_free(value);
            key->silent_drop = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, key);
            x_push_flag(stack, flag_text, statement,
                        "replaced flag ignored", false);
            return 0;
        }
        case OP_MAP_GET: {
            XExpr *key = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("%s[%s]", owner->text, key->text),
                              8, T_INT);
            e->side_effect = true;
            char *flag_text = x_fmt("%s was present in %s", key->text,
                                    owner->text);
            key->silent_drop = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, key);
            x_stack_push(stack, e);
            x_push_flag(stack, flag_text, NULL,
                        "absent flag ignored; value is 0 if absent",
                        true);
            return 0;
        }
        case OP_MAP_REMOVE: {
            XExpr *key = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            char *statement = x_fmt("remove %s from %s", key->text,
                                    owner->text);
            char *flag_text = x_fmt("removing %s from %s found an entry",
                                    key->text, owner->text);
            key->silent_drop = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, key);
            x_push_flag(stack, flag_text, statement,
                        "found flag ignored", false);
            return 0;
        }
        case OP_PRINT_INT: case OP_PRINT_FLOAT: case OP_PRINT_BOOL: {
            XExpr *a = x_stack_pop(stack);
            x_line(ctx, indent, newline_extra ? "print line %s"
                                              : "print %s", a->text);
            x_expr_free(a);
            return newline_extra;
        }
        case OP_PRINT_STRING: {
            XExpr *a = x_stack_peek(stack);
            if (a->side_effect && !newline_after_pop) {
                x_materialize(ctx, indent, a);
            }
            x_line(ctx, indent, newline_extra ? "print line %s"
                                              : "print %s", a->text);
            a->silent_drop = true;
            if (newline_after_pop) {
                /* The pop instruction was folded into this line, so
                   the borrowed string leaves the stack here. */
                x_expr_free(x_stack_pop(stack));
            }
            return newline_extra;
        }
        case OP_PRINT_NEWLINE:
            x_line(ctx, indent, "print a new line");
            return 0;
        case OP_CLOCK_MS: {
            XExpr *e = x_expr(x_strdup("clock time in milliseconds"),
                              5, T_INT);
            e->side_effect = true;
            x_stack_push(stack, e);
            return 0;
        }
        case OP_RANDOM_INT: {
            XExpr *a = x_stack_pop(stack);
            XExpr *e = x_expr(x_fmt("random integer below %s", a->text),
                              5, T_INT);
            e->side_effect = true;
            x_expr_free(a);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_READ_LINE: case OP_READ_INT: {
            bool is_line = op == OP_READ_LINE;
            XExpr *e = x_expr(x_strdup(is_line
                ? "one line read from the user"
                : "one integer read from the user"), 5,
                is_line ? T_STRING : T_INT);
            e->side_effect = true;
            x_stack_push(stack, e);
            x_push_flag(stack,
                        x_strdup(is_line ? "that read reached input"
                                         : "that read parsed"),
                        NULL,
                        is_line ? "end-of-input flag ignored"
                                : "parse flag ignored",
                        true);
            return 0;
        }
        case OP_FILE_OPEN: {
            XExpr *mode = x_stack_pop(stack);
            XExpr *path = x_stack_pop(stack);
            const char *how = NULL;
            if (mode->has_int) {
                how = mode->int_value == 0 ? "for reading"
                    : mode->int_value == 1 ? "for writing"
                    : mode->int_value == 2 ? "for appending" : NULL;
            }
            char *text = how
                ? x_fmt("open file %s %s", path->text, how)
                : x_fmt("open file %s with mode %s", path->text,
                        mode->text);
            XExpr *e = x_expr(text, 5, T_FILE);
            e->side_effect = true;
            x_expr_free(path);
            x_expr_free(mode);
            x_stack_push(stack, e);
            x_push_flag(stack, x_strdup("that open succeeded"), NULL,
                        "success flag ignored", true);
            return 0;
        }
        case OP_FILE_READ_LINE: {
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("one line read from %s",
                                    owner->text), 5, T_STRING);
            e->side_effect = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            x_push_flag(stack,
                        x_fmt("that read from %s reached a line",
                              owner->text),
                        NULL, "end-of-file flag ignored", true);
            return 0;
        }
        case OP_FILE_WRITE_STRING: {
            XExpr *text = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            char *statement = x_fmt("write %s to %s", text->text,
                                    owner->text);
            char *flag_text = x_fmt("writing to %s succeeded",
                                    owner->text);
            text->silent_drop = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, text);
            x_push_flag(stack, flag_text, statement,
                        "success flag ignored", false);
            return 0;
        }
        case OP_FILE_CLOSE: {
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            char *statement = x_fmt("close %s", owner->text);
            char *flag_text = x_fmt("closing %s succeeded", owner->text);
            x_expr_free(owner);
            x_push_flag(stack, flag_text, statement,
                        "success flag ignored", false);
            return 0;
        }

        case OP_GFX_NEW: {
            XExpr *h = x_stack_pop(stack);
            XExpr *w = x_stack_pop(stack);
            XExpr *e = x_expr(x_fmt("a new framebuffer picture "
                                    "%s by %s pixels",
                                    w->text, h->text),
                              5, T_FRAMEBUFFER);
            e->side_effect = true;
            x_expr_free(w); x_expr_free(h);
            x_stack_push(stack, e);
            x_push_flag(stack,
                        x_strdup("that framebuffer size was allowed"),
                        NULL, "size flag ignored", true);
            return 0;
        }
        case OP_GFX_CLEAR: case OP_GFX_SET: case OP_GFX_RECT:
        case OP_GFX_LINE: case OP_GFX_DISC: {
            int nargs = op == OP_GFX_CLEAR ? 1 :
                        op == OP_GFX_SET ? 3 :
                        op == OP_GFX_DISC ? 4 : 5;
            XExpr *args[5];
            for (int i = nargs - 1; i >= 0; i--)
                args[i] = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            const char *what = op == OP_GFX_CLEAR ? "clear" :
                               op == OP_GFX_SET ? "set pixel" :
                               op == OP_GFX_RECT ? "fill rectangle" :
                               op == OP_GFX_LINE ? "draw line" :
                                                   "fill disc";
            char *joined = x_strdup(args[0]->text);
            for (int i = 1; i < nargs; i++) {
                char *next = x_fmt("%s, %s", joined, args[i]->text);
                free(joined);
                joined = next;
            }
            x_line(ctx, indent, "%s on %s (%s)", what, owner->text,
                   joined);
            free(joined);
            for (int i = 0; i < nargs; i++) x_expr_free(args[i]);
            owner->silent_drop = true;
            x_stack_push(stack, owner);
            return 0;
        }
        case OP_GFX_GET: {
            XExpr *y = x_stack_pop(stack);
            XExpr *x = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("pixel color of %s at (%s, %s)",
                                    owner->text, x->text, y->text),
                              5, T_INT);
            e->side_effect = true;
            x_expr_free(x); x_expr_free(y);
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_GFX_WIDTH: case OP_GFX_HEIGHT: {
            XExpr *owner = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, owner);
            XExpr *e = x_expr(x_fmt("%s of %s",
                op == OP_GFX_WIDTH ? "width" : "height",
                owner->text), 5, T_INT);
            e->side_effect = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_GFX_SAVE_PPM: {
            XExpr *path = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            char *statement = x_fmt("save picture %s as PPM file %s",
                                    owner->text, path->text);
            char *flag_text = x_fmt("saving %s to %s succeeded",
                                    owner->text, path->text);
            path->silent_drop = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, path);
            x_push_flag(stack, flag_text, statement,
                        "success flag ignored", false);
            return 0;
        }
        case OP_GFX_BLIT: {
            XExpr *y = x_stack_pop(stack);
            XExpr *x = x_stack_pop(stack);
            XExpr *src = x_stack_pop(stack);
            XExpr *owner = x_stack_pop(stack);
            if (!owner->simple) x_materialize(ctx, indent, owner);
            x_line(ctx, indent, "copy picture %s onto %s at (%s, %s)",
                   src->text, owner->text, x->text, y->text);
            x_expr_free(x); x_expr_free(y);
            src->silent_drop = true;
            owner->silent_drop = true;
            x_stack_push(stack, owner);
            x_stack_push(stack, src);
            return 0;
        }
        case OP_GFX_WINDOW_OPEN: {
            XExpr *h = x_stack_pop(stack);
            XExpr *w = x_stack_pop(stack);
            XExpr *title = x_stack_pop(stack);
            if (!title->simple) x_materialize(ctx, indent, title);
            XExpr *e = x_expr(x_fmt("a window titled %s, %s by %s",
                                    title->text, w->text, h->text),
                              5, T_WINDOW);
            e->side_effect = true;
            x_expr_free(w); x_expr_free(h);
            title->silent_drop = true;
            x_stack_push(stack, title);
            x_stack_push(stack, e);
            x_push_flag(stack,
                        x_strdup("that window opened"),
                        NULL, "window open flag ignored", true);
            return 0;
        }
        case OP_GFX_PRESENT: {
            XExpr *fb = x_stack_pop(stack);
            XExpr *win = x_stack_pop(stack);
            if (!win->simple) x_materialize(ctx, indent, win);
            if (!fb->simple) x_materialize(ctx, indent, fb);
            char *statement = x_fmt("show picture %s in window %s",
                                    fb->text, win->text);
            char *flag_text = x_fmt("window %s is still open",
                                    win->text);
            fb->silent_drop = true;
            win->silent_drop = true;
            x_stack_push(stack, win);
            x_stack_push(stack, fb);
            x_push_flag(stack, flag_text, statement,
                        "window closed flag ignored", false);
            return 0;
        }
        case OP_GFX_POLL_KEY: {
            XExpr *win = x_stack_pop(stack);
            x_borrow_owner(ctx, indent, win);
            XExpr *e = x_expr(x_fmt("next key pressed in window %s",
                                    win->text), 5, T_INT);
            e->side_effect = true;
            x_stack_push(stack, win);
            x_stack_push(stack, e);
            x_push_flag(stack,
                        x_strdup("a key was waiting"),
                        NULL, "key waiting flag ignored", true);
            return 0;
        }
        case OP_GFX_WINDOW_CLOSE: {
            XExpr *win = x_stack_pop(stack);
            if (!win->simple) x_materialize(ctx, indent, win);
            char *statement = x_fmt("close window %s", win->text);
            char *flag_text = x_fmt("closing window %s succeeded",
                                    win->text);
            x_expr_free(win);
            x_push_flag(stack, flag_text, statement,
                        "success flag ignored", false);
            return 0;
        }
        case OP_GFX_SLEEP_MS: {
            XExpr *ms = x_stack_pop(stack);
            x_line(ctx, indent, "wait %s milliseconds", ms->text);
            x_expr_free(ms);
            return 0;
        }
        case OP_INT_TO_FLOAT: case OP_FLOAT_TO_INT: {
            XExpr *a = x_stack_pop(stack);
            bool to_float = op == OP_INT_TO_FLOAT;
            XExpr *e = x_expr(x_fmt("%s as %s", a->text,
                                    to_float ? "a float" : "an integer"),
                              8, to_float ? T_FLOAT : T_INT);
            e->side_effect = a->side_effect;
            x_expr_free(a);
            x_stack_push(stack, e);
            return 0;
        }
        case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE: {
            XExpr *a = x_stack_pop(stack);
            const char *what = op == OP_ASSERT ? "assert"
                : op == OP_REQUIRE ? "require" : "ensure";
            const char *blame = op == OP_ASSERT
                ? "or stop"
                : op == OP_REQUIRE
                ? "or stop and blame the caller"
                : "or stop and blame this function";
            x_line(ctx, indent, "%s %s, %s", what, a->text, blame);
            x_expr_free(a);
            return 0;
        }
        case OP_REFINE_RANGE: case OP_CHECK_RANGE: {
            int64_t lo = in->ops[0] ? -(int64_t)in->ops[1]
                                    : (int64_t)in->ops[1];
            int64_t hi = in->ops[2] ? -(int64_t)in->ops[3]
                                    : (int64_t)in->ops[3];
            XExpr *a = x_stack_pop(stack);
            if (op == OP_REFINE_RANGE) {
                XExpr *e = x_expr(
                    x_fmt("require_in_range(%s, %" PRId64 ", %" PRId64 ")",
                          a->text, lo, hi), 8, T_INT);
                e->side_effect = true;
                x_expr_free(a);
                x_stack_push(stack, e);
            } else {
                if (a->side_effect) x_materialize(ctx, indent, a);
                char *flag_text = x_fmt("%s is between %" PRId64
                                        " and %" PRId64,
                                        a->text, lo, hi);
                x_stack_push(stack, a);
                x_push_flag(stack, flag_text, NULL,
                            "range check result ignored", true);
            }
            return 0;
        }
        default:
            x_line(ctx, indent, "instruction %" PRIu64 " (%s)", op,
                   opcode_name(op));
            return 0;
    }
}

static void x_render_range(XCtx *ctx, size_t start, size_t end,
                           int indent, XStack *stack,
                           size_t suppress_label) {
    size_t pc = start;
    while (pc < end) {
        if (x_try_while(ctx, &pc, end, indent, stack)) continue;
        if (pc == ctx->suppress_label_once) {
            ctx->suppress_label_once = SIZE_MAX;
        } else if (pc != suppress_label && ctx->jump_targets[pc]) {
            bool backward = false;
            for (size_t i = 0; i < ctx->fn->instr_count; i++) {
                Instr *in = &ctx->fn->instrs[i];
                if ((in->op == OP_JMP || in->op == OP_JMP_IF_FALSE) &&
                    (size_t)in->ops[0] == pc && i > pc) {
                    backward = true;
                }
            }
            x_line(ctx, indent, "step %zu:%s", pc,
                   backward ? "  (a loop repeats from here)" : "");
            bool falls_through = pc > 0 &&
                ctx->fn->instrs[pc - 1].op != OP_JMP &&
                ctx->fn->instrs[pc - 1].op != OP_RETURN &&
                ctx->fn->instrs[pc - 1].op != OP_HALT;
            if (!falls_through && ctx->label_has_stack[pc]) {
                x_stack_clear(stack);
                *stack = x_stack_clone(&ctx->label_stacks[pc]);
            }
        }
        if (ctx->fn->instrs[pc].op == OP_JMP_IF_FALSE &&
            x_try_if(ctx, &pc, end, indent, stack)) {
            continue;
        }
        pc += 1 + x_render_instr(ctx, pc, end, indent, stack);
    }
}

static bool *x_reachable_functions(Program *prog) {
    bool *reach = xcalloc(prog->func_count ? prog->func_count : 1,
                          sizeof(bool));
    Function *entry = find_function(prog, prog->entry_id);
    if (!entry) return reach;
    size_t *queue = xmalloc((prog->func_count ? prog->func_count : 1) *
                            sizeof(size_t));
    size_t head = 0, tail = 0;
    reach[entry - prog->funcs] = true;
    queue[tail++] = (size_t)(entry - prog->funcs);
    while (head < tail) {
        Function *fn = &prog->funcs[queue[head++]];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            if (fn->instrs[pc].op != OP_CALL) continue;
            Function *callee = find_function(prog, fn->instrs[pc].ops[0]);
            if (callee && !reach[callee - prog->funcs]) {
                reach[callee - prog->funcs] = true;
                queue[tail++] = (size_t)(callee - prog->funcs);
            }
        }
    }
    free(queue);
    return reach;
}

static void explain_program(Program *prog, const char *path) {
    bool *reach = x_reachable_functions(prog);
    Function *entry = find_function(prog, prog->entry_id);
    uint64_t effects = 0;
    size_t reach_funcs = 0, reach_instrs = 0;
    size_t contracts = 0, asserts = 0, requires = 0, ensures = 0,
           refines = 0, range_checks = 0;
    char **strings = NULL;
    size_t string_count = 0, string_cap = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        if (!reach[i]) continue;
        Function *fn = &prog->funcs[i];
        reach_funcs++;
        reach_instrs += fn->instr_count;
        effects |= fn->effects;
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            switch (in->op) {
                case OP_ASSERT: asserts++; contracts++; break;
                case OP_REQUIRE: requires++; contracts++; break;
                case OP_ENSURE: ensures++; contracts++; break;
                case OP_REFINE_RANGE: refines++; contracts++; break;
                case OP_CHECK_RANGE: range_checks++; contracts++; break;
                case OP_PUSH_STRING: {
                    char *text = x_quoted_string(in, 120);
                    bool seen = false;
                    for (size_t s = 0; s < string_count; s++) {
                        if (strcmp(strings[s], text) == 0) seen = true;
                    }
                    if (seen) {
                        free(text);
                    } else {
                        if (string_count == string_cap) {
                            string_cap = string_cap ? string_cap * 2 : 8;
                            strings = xrealloc(strings, string_cap *
                                               sizeof(char *));
                        }
                        strings[string_count++] = text;
                    }
                    break;
                }
                default: break;
            }
        }
    }

    printf("What this program does, in plain words\n");
    printf("  File: %s\n", path);
    printf("  Seal: matches. Checker: passed. The numbers below are\n"
           "        the numbers that were checked.\n");
    printf("  Starts in function %" PRIu64 ", the entry point. ",
           prog->entry_id);
    if (entry && entry->return_type == T_INT) {
        printf("It returns an integer as the exit code.\n");
    } else {
        printf("It returns nothing.\n");
    }
    printf("  Size: %zu function(s) reachable from the entry point, "
           "%zu instruction(s)", reach_funcs, reach_instrs);
    if (reach_funcs != prog->func_count) {
        printf(", plus %zu unreachable function(s)",
               prog->func_count - reach_funcs);
    }
    printf(".\n");
    printf("  It can:\n");
    {
        bool any = false;
        for (size_t i = 0; i < X_EFFECT_COUNT; i++) {
            if (effects & X_EFFECTS[i].bit) {
                printf("    - %s\n", X_EFFECTS[i].can);
                any = true;
            }
        }
        if (!any) printf("    - nothing outside itself; it only "
                         "computes\n");
    }
    printf("  It cannot:\n");
    {
        bool any = false;
        for (size_t i = 0; i < X_EFFECT_COUNT; i++) {
            if (!(effects & X_EFFECTS[i].bit)) {
                printf("    - %s\n", X_EFFECTS[i].cannot);
                any = true;
            }
        }
        if (!any) printf("    - nothing; every effect is declared\n");
    }
    if (effects & (E_NETWORK | E_AUDIO)) {
        printf("  Note: network and audio are reserved "
               "permissions;\n        no instruction for them exists "
               "yet, so declaring one does nothing today.\n");
    }
    if (effects & E_GRAPHICS) {
        printf("  Graphics draws into a framebuffer in memory "
               "and can\n        open a window. Saving a\n"
               "        picture needs the file effect too and "
               "stays inside\n        the allowed folder.\n");
    }
    if (effects & E_FILE) {
        printf("  Files need an explicit grant when run, and stay "
               "inside the\n        allowed folder. Absolute paths "
               "and escapes are refused.\n");
    }
    if (effects & E_INPUT) {
        printf("  Input needs an explicit grant when run.\n");
    }
    if (string_count > 0) {
        printf("  Text inside the program: ");
        size_t shown = string_count < 12 ? string_count : 12;
        for (size_t s = 0; s < shown; s++) {
            printf("%s%s", s ? ", " : "", strings[s]);
        }
        if (string_count > shown) {
            printf(", and %zu more", string_count - shown);
        }
        printf(".\n");
    } else {
        printf("  Text inside the program: none.\n");
    }
    if (contracts > 0) {
        printf("  Contracts: %zu check(s) that stop the program if "
               "broken", contracts);
        bool first = true;
        struct { size_t n; const char *word; } parts[] = {
            { asserts, "assert" }, { requires, "require" },
            { ensures, "ensure" }, { refines, "range requirement" },
            { range_checks, "range check" },
        };
        printf(" (");
        for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
            if (parts[i].n == 0) continue;
            printf("%s%zu %s%s", first ? "" : ", ", parts[i].n,
                   parts[i].word, parts[i].n == 1 ? "" : "s");
            first = false;
        }
        printf(").\n");
    } else {
        printf("  Contracts: none.\n");
    }
    printf("  Ownership: every owned value has one owner. The checker\n"
           "        proved no use after move, no leak, no double free.\n");

    printf("\nHow to read the pseudocode below\n");
    printf("  Names like arg0, local0, and temp1 are invented for "
           "reading.\n  Function numbers and step numbers are real. "
           "Integer division\n  truncates toward zero. Overflow, "
           "division by zero, and reading\n  outside an array or "
           "string stop the program with an error.\n  Where the "
           "shape is not a plain if or while, steps and go-to\n  "
           "lines show the jumps exactly as written.\n");

    for (size_t i = 0; i < prog->shape_count; i++) {
        Shape *shape = &prog->shapes[i];
        printf("\nrecord shape %" PRIu64 ":\n", shape->id);
        for (int fi = 0; fi < shape->field_count; fi++) {
            char *words = x_type_words(prog, shape->field_types[fi]);
            printf("  field %d: %s\n", fi, words);
            free(words);
        }
    }

    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        printf("\nfunction %" PRIu64, fn->id);
        if (fn->id == prog->entry_id) printf(" (entry point)");
        if (!reach[i]) printf(" (not reachable from the entry point)");
        printf(" (");
        for (int p = 0; p < fn->param_count; p++) {
            char *words = x_type_words(prog, fn->param_types[p]);
            printf("%sarg%d: %s", p ? ", " : "", p, words);
            free(words);
        }
        char *ret = x_type_words(prog, fn->return_type);
        printf(") -> %s\n", ret);
        free(ret);
        printf("  can: ");
        x_print_effects(fn->effects, true);
        printf("\n");

        XCtx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.suppress_label_once = SIZE_MAX;
        ctx.prog = prog;
        ctx.fn = fn;
        for (int s = 0; s < MAX_SLOTS; s++) ctx.slot_types[s] = -1;
        for (int p = 0; p < fn->param_count; p++) {
            ctx.slot_types[p] = fn->param_types[p];
        }
        ctx.jump_targets = xcalloc(fn->instr_count ? fn->instr_count : 1,
                                   sizeof(bool));
        ctx.label_has_stack = xcalloc(fn->instr_count ? fn->instr_count
                                                      : 1, sizeof(bool));
        ctx.label_stacks = xcalloc(fn->instr_count ? fn->instr_count : 1,
                                   sizeof(XStack));
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            if ((in->op == OP_JMP || in->op == OP_JMP_IF_FALSE) &&
                in->ops[0] < fn->instr_count) {
                ctx.jump_targets[in->ops[0]] = true;
            }
        }
        XStack stack = { NULL, 0, 0 };
        x_render_range(&ctx, 0, fn->instr_count, 1, &stack, SIZE_MAX);
        x_flush_stack(&ctx, 1, &stack);
        for (size_t li = 0; li < ctx.line_count; li++) {
            printf("%s\n", ctx.lines[li]);
            free(ctx.lines[li]);
        }
        free(ctx.lines);
        x_stack_clear(&stack);
        x_clear_label_stacks(&ctx, 0, fn->instr_count);
        free(ctx.jump_targets);
        free(ctx.label_has_stack);
        free(ctx.label_stacks);
    }

    printf("\nFor the exact opcode-by-opcode disassembly:\n"
           "  machina explain --raw %s\n", path);

    for (size_t s = 0; s < string_count; s++) free(strings[s]);
    free(strings);
    free(reach);
}

/* Raw disassembly, kept for exact review: machina explain --raw. */
static void explain_raw_program(Program *prog) {
    printf("Machina version %" PRIu64 ", entry function %" PRIu64 "\n",
           (uint64_t)MACHINA_VERSION, prog->entry_id);
    for (size_t i = 0; i < prog->shape_count; i++) {
        Shape *shape = &prog->shapes[i];
        printf("\nshape %" PRIu64 " (", shape->id);
        for (int fi = 0; fi < shape->field_count; fi++) {
            int code = shape->field_types[fi];
            if (code >= RECORD_TYPE_BASE) {
                printf("%srecord %" PRIu64, fi ? ", " : "",
                       prog->shapes[code - RECORD_TYPE_BASE].id);
            } else {
                printf("%s%s", fi ? ", " : "", type_name(code));
            }
        }
        printf(")\n");
    }
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        printf("\nfunction %" PRIu64 " (", fn->id);
        for (int p = 0; p < fn->param_count; p++) {
            printf("%s%s", p ? ", " : "", type_name(fn->param_types[p]));
        }
        printf(") -> %s, locals %d, can: ",
               type_name(fn->return_type), fn->local_count);
        x_print_effects(fn->effects, true);
        printf("\n");
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            printf("  %4zu  %s", pc, opcode_name(in->op));
            int oc = operand_count(in->op);
            if (in->op == OP_PUSH_STRING) {
                printf(" \"");
                for (size_t s = 0; s < in->str_len; s++) {
                    char buf[4];
                    int w = encode_utf8(in->str[s], buf);
                    fwrite(buf, 1, (size_t)w, stdout);
                }
                printf("\"");
            } else if (in->op == OP_PUSH_INT) {
                printf(" %s%" PRIu64, in->ops[0] ? "-" : "", in->ops[1]);
            } else if (in->op == OP_PUSH_FLOAT) {
                double val = (double)in->ops[1];
                for (uint64_t k = 0; k < in->ops[2]; k++) val /= 10.0;
                if (in->ops[0]) val = -val;
                char num[64];
                format_float_g15(val, num);
                printf(" %s", num);
            } else {
                for (int o = 0; o < oc; o++) printf(" %" PRIu64, in->ops[o]);
            }
            printf("\n");
        }
    }
}

/* ------------------------------------------------------------------ */
/* Seal and command line                                               */
/* ------------------------------------------------------------------ */

static int load_program(const char *path, Tokens *tokens, Program *prog) {
    size_t len;
    char *src = read_file(path, &len);
    if (!src) return -1;
    int rc = is_packed(src, len) ? unpack_tokens(src, len, tokens)
                                 : lex(src, len, tokens);
    free(src);
    if (rc != 0) { free_tokens(tokens); return -1; }
    if (parse_program(tokens, prog) != 0) {
        free_tokens(tokens);
        return -1;
    }
    return 0;
}

/* Native compilation without C: checked Machina numbers become
   ARM64 assembly numbers directly. No C semantics and no undefined
   behavior enter the program; every instruction is chosen here,
   overflow traps are explicit, and unsupported operations are
   refused by name. The assembler and linker only translate these
   instructions. Writing the Mach-O binary ourselves is a later
   iteration. Target: macOS on Apple Silicon. */
static bool emit_supported(uint64_t op) {
    switch (op) {
        case OP_PUSH_INT: case OP_PUSH_FLOAT: case OP_PUSH_BOOL:
        case OP_PUSH_STRING: case OP_POP: case OP_DUP: case OP_SWAP:
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
        case OP_NEG: case OP_EQ: case OP_NE: case OP_LT: case OP_LE:
        case OP_GT: case OP_GE: case OP_AND: case OP_OR: case OP_NOT:
        case OP_LOAD: case OP_STORE: case OP_DROP_LOCAL:
        case OP_JMP: case OP_JMP_IF_FALSE: case OP_CALL:
        case OP_RETURN: case OP_HALT:
        case OP_PRINT_INT: case OP_PRINT_FLOAT: case OP_PRINT_BOOL:
        case OP_PRINT_STRING: case OP_PRINT_NEWLINE:
        case OP_INT_TO_FLOAT: case OP_FLOAT_TO_INT:
        case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE:
        case OP_REFINE_RANGE: case OP_CHECK_RANGE:
            return true;
        default:
            return false;
    }
}

/* emit-bin supports more than emit-asm: the heap types (owned
   string, int array, float array, builder, records, and maps)
   compile to native code with an allocator written in emitted
   instructions, on all three targets, and so do input, files,
   clock, and random (iteration 16). emit-asm stays the scalar
   scaffolding. PRINT_FLOAT is native on every target since
   iteration 20: one exact integer formatter, defined in
   format_float_g15 and mirrored in emitted code, so every
   backend prints byte-identical %.15g text.
   Window opcodes (912 to 916) are native on every target
   (iterations 19 and 21): the hand-written Mach-O binds dlopen
   and dlsym from libSystem, the linux-arm64 ELF speaks X11 over
   raw syscalls, and the windows-x64 PE imports user32 and
   gdi32 only for window programs. emit-asm refuses them. */
/* Target kinds: 0 linux-arm64, 1 macos-arm64, 2 windows-x64. */
static bool emit_bin_supported_target(uint64_t op, int target) {
    (void)target;   /* window opcodes are native everywhere now */
    if (op >= OP_GFX_WINDOW_OPEN && op <= OP_GFX_SLEEP_MS)
        return true;
    if (emit_supported(op)) return true;
    switch (op) {
        case OP_CLONE:
        case OP_ARRAY_NEW: case OP_ARRAY_GET: case OP_ARRAY_SET:
        case OP_ARRAY_LEN: case OP_STRING_LEN: case OP_STRING_GET:
        case OP_STRING_CONCAT: case OP_STRING_PUSH:
        case OP_INT_TO_STRING:
        case OP_BUILDER_NEW: case OP_BUILDER_PUSH_STRING:
        case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
        case OP_BUILDER_FINISH:
        case OP_ARRAY_PUSH: case OP_ARRAY_POP: case OP_ARRAY_SORT:
        case OP_FARRAY_NEW: case OP_FARRAY_GET: case OP_FARRAY_SET:
        case OP_FARRAY_LEN: case OP_FARRAY_PUSH: case OP_FARRAY_POP:
        case OP_RECORD_NEW: case OP_RECORD_GET: case OP_RECORD_SET:
        case OP_RECORD_SPLIT:
        case OP_MAP_NEW: case OP_MAP_PUT: case OP_MAP_GET:
        case OP_MAP_REMOVE: case OP_MAP_LEN:
        case OP_CLOCK_MS: case OP_RANDOM_INT:
        case OP_READ_LINE: case OP_READ_INT:
        case OP_FILE_OPEN: case OP_FILE_READ_LINE:
        case OP_FILE_WRITE_STRING: case OP_FILE_CLOSE:
        case OP_GFX_NEW: case OP_GFX_CLEAR: case OP_GFX_SET:
        case OP_GFX_RECT: case OP_GFX_LINE: case OP_GFX_DISC:
        case OP_GFX_GET: case OP_GFX_WIDTH: case OP_GFX_HEIGHT:
        case OP_GFX_SAVE_PPM: case OP_GFX_BLIT:
            return true;
        default:
            return false;
    }
}

/* Heap types the native allocator manages. A file is a heap
   object too: its header carries the operating system handle,
   and dropping it closes the handle exactly once. */
static bool is_native_heap(int t) {
    return t == T_STRING || t == T_ARRAY || t == T_BUILDER ||
           t == T_FILE || t == T_MAP || t == T_FARRAY ||
           t == T_FRAMEBUFFER || t == T_WINDOW ||
           t >= RECORD_TYPE_BASE;
}

/* Which host services a program needs natively. Imports and
   runtime helpers are emitted only for the services used. */
static bool prog_uses_op(Program *prog, uint64_t op1, uint64_t op2,
                         uint64_t op3, uint64_t op4) {
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            uint64_t op = fn->instrs[pc].op;
            if (op == op1 || op == op2 || op == op3 || op == op4)
                return true;
        }
    }
    return false;
}
static bool prog_uses_input(Program *prog) {
    return prog_uses_op(prog, OP_READ_LINE, OP_READ_INT, 0, 0);
}
static bool prog_uses_clock(Program *prog) {
    return prog_uses_op(prog, OP_CLOCK_MS, 0, 0, 0);
}
static bool prog_uses_random(Program *prog) {
    return prog_uses_op(prog, OP_RANDOM_INT, 0, 0, 0);
}
static bool prog_uses_print_float(Program *prog) {
    return prog_uses_op(prog, OP_PRINT_FLOAT, 0, 0, 0);
}
/* Files: any file instruction, or a file value crossing a
   boundary or sitting in a record, because dropping it must
   close the handle. */
static bool prog_uses_gfx(Program *prog) {
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        if (fn->return_type == T_FRAMEBUFFER) return true;
        for (int p = 0; p < fn->param_count; p++) {
            if (fn->param_types[p] == T_FRAMEBUFFER) return true;
        }
        if (fn->slot_types) {
            for (int s = 0; s < fn->total_slots; s++) {
                if (fn->slot_types[s] == T_FRAMEBUFFER) return true;
            }
        }
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            uint64_t op = fn->instrs[pc].op;
            if (op >= OP_GFX_NEW && op <= OP_GFX_BLIT) return true;
        }
    }
    for (size_t i = 0; i < prog->shape_count; i++) {
        for (int f = 0; f < prog->shapes[i].field_count; f++) {
            if (prog->shapes[i].field_types[f] == T_FRAMEBUFFER)
                return true;
        }
    }
    return false;
}
static bool prog_uses_files(Program *prog) {
    if (prog_uses_op(prog, OP_FILE_OPEN, OP_FILE_READ_LINE,
                     OP_FILE_WRITE_STRING, OP_FILE_CLOSE) ||
        prog_uses_op(prog, OP_GFX_SAVE_PPM, 0, 0, 0))
        return true;
    for (size_t i = 0; i < prog->shape_count; i++) {
        for (int f = 0; f < prog->shapes[i].field_count; f++) {
            if (prog->shapes[i].field_types[f] == T_FILE)
                return true;
        }
    }
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        if (fn->return_type == T_FILE) return true;
        for (int p = 0; p < fn->param_count; p++) {
            if (fn->param_types[p] == T_FILE) return true;
        }
        if (fn->slot_types) {
            for (int s = 0; s < fn->total_slots; s++) {
                if (fn->slot_types[s] == T_FILE) return true;
            }
        }
    }
    return false;
}
static bool prog_uses_io(Program *prog) {
    /* Graphics alone needs no host service; saving a picture
       counts as file use above, which brings the IO runtime. */
    return prog_uses_input(prog) || prog_uses_files(prog) ||
           prog_uses_clock(prog) || prog_uses_random(prog);
}

/* Window opcodes, or a window value in a signature, slot, or
   shape field. On macos-arm64 this brings the dyld binding and
   the AppKit runtime into the binary; elsewhere emit-bin refuses
   the opcodes by name first. */
static bool prog_uses_window(Program *prog) {
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        if (fn->return_type == T_WINDOW) return true;
        for (int p = 0; p < fn->param_count; p++)
            if (fn->param_types[p] == T_WINDOW) return true;
        if (fn->slot_types)
            for (int s = 0; s < fn->total_slots; s++)
                if (fn->slot_types[s] == T_WINDOW) return true;
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            uint64_t op = fn->instrs[pc].op;
            if (op >= OP_GFX_WINDOW_OPEN && op <= OP_GFX_SLEEP_MS)
                return true;
        }
    }
    for (size_t i = 0; i < prog->shape_count; i++)
        for (int f = 0; f < prog->shapes[i].field_count; f++)
            if (prog->shapes[i].field_types[f] == T_WINDOW)
                return true;
    return false;
}

/* Map hashing needs a per-process seed. A program needs the seed
   source only when it can hash a key. */
static bool prog_uses_maps(Program *prog) {
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            switch (fn->instrs[pc].op) {
                case OP_MAP_NEW: case OP_MAP_PUT: case OP_MAP_GET:
                case OP_MAP_REMOVE:
                    return true;
                default:
                    break;
            }
        }
    }
    return false;
}

/* Does this program need the native heap runtime? Any heap
   instruction, or a heap value crossing a function boundary. */
static bool prog_uses_heap(Program *prog) {
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        if (is_native_heap(fn->return_type)) return true;
        for (int p = 0; p < fn->param_count; p++) {
            if (is_native_heap(fn->param_types[p])) return true;
        }
        if (fn->slot_types) {
            for (int s = 0; s < fn->total_slots; s++) {
                if (is_native_heap(fn->slot_types[s])) return true;
            }
        }
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            switch (fn->instrs[pc].op) {
                case OP_PUSH_STRING: case OP_CLONE:
                case OP_ARRAY_NEW: case OP_ARRAY_GET:
                case OP_ARRAY_SET: case OP_ARRAY_LEN:
                case OP_STRING_LEN: case OP_STRING_GET:
                case OP_STRING_CONCAT: case OP_STRING_PUSH:
                case OP_INT_TO_STRING: case OP_BUILDER_NEW:
                case OP_BUILDER_PUSH_STRING:
                case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
                case OP_BUILDER_FINISH: case OP_ARRAY_PUSH:
                case OP_ARRAY_POP: case OP_ARRAY_SORT:
                case OP_FARRAY_NEW: case OP_FARRAY_GET:
                case OP_FARRAY_SET: case OP_FARRAY_LEN:
                case OP_FARRAY_PUSH: case OP_FARRAY_POP:
                case OP_RECORD_NEW: case OP_RECORD_GET:
                case OP_RECORD_SET: case OP_RECORD_SPLIT:
                case OP_MAP_NEW: case OP_MAP_PUT: case OP_MAP_GET:
                case OP_MAP_REMOVE: case OP_MAP_LEN:
                case OP_READ_LINE: case OP_READ_INT:
                case OP_FILE_OPEN: case OP_FILE_READ_LINE:
                case OP_FILE_WRITE_STRING: case OP_FILE_CLOSE:
                case OP_GFX_NEW: case OP_GFX_CLEAR: case OP_GFX_SET:
                case OP_GFX_RECT: case OP_GFX_LINE: case OP_GFX_DISC:
                case OP_GFX_GET: case OP_GFX_WIDTH:
                case OP_GFX_HEIGHT: case OP_GFX_SAVE_PPM:
                case OP_GFX_BLIT:
                case OP_GFX_WINDOW_OPEN: case OP_GFX_PRESENT:
                case OP_GFX_POLL_KEY: case OP_GFX_WINDOW_CLOSE:
                case OP_GFX_SLEEP_MS:
                case OP_PRINT_STRING:
                    return true;
                default:
                    break;
            }
        }
    }
    return false;
}

/* Stack types per instruction, propagated like the checker, shared
   by all three emitters so int, float, and heap values are never
   confused. LOAD takes the checker-proved slot type. The buffer
   is sized by the checker's own depth cap, never a fixed guess.
   depths[pc] is the depth before the instruction, types holds the
   type of each stack entry before it. */
static void propagate_stack_types(Program *prog, Function *fn,
                                  int depth_cap, int *depths,
                                  uint8_t *types) {
    size_t n = fn->instr_count;
    for (size_t pc = 0; pc < n; pc++) depths[pc] = -1;
    if (n == 0) return;
    depths[0] = 0;
    uint8_t *cur = xmalloc((size_t)depth_cap);
    for (int iter = 0; iter < 10000; iter++) {
        bool changed = false;
        for (size_t pc = 0; pc < n; pc++) {
            if (depths[pc] < 0) continue;
            Instr *in = &fn->instrs[pc];
            int d = depths[pc];
            memcpy(cur, types + pc * (size_t)depth_cap, (size_t)d);
            int succ[2]; int nsucc = 0; bool fall = true;
            switch (in->op) {
                case OP_PUSH_INT: cur[d++] = T_INT; break;
                case OP_PUSH_FLOAT: cur[d++] = T_FLOAT; break;
                case OP_PUSH_BOOL: cur[d++] = T_BOOL; break;
                case OP_PUSH_STRING: cur[d++] = T_STRING; break;
                case OP_POP: d--; break;
                case OP_DUP: case OP_CLONE:
                    cur[d] = cur[d - 1]; d++; break;
                case OP_SWAP: {
                    uint8_t t = cur[d - 1];
                    cur[d - 1] = cur[d - 2]; cur[d - 2] = t;
                    break;
                }
                case OP_ADD: case OP_SUB: case OP_MUL:
                case OP_DIV: case OP_MOD: d--; break;
                case OP_NEG: case OP_NOT: break;
                case OP_EQ: case OP_NE: case OP_LT: case OP_LE:
                case OP_GT: case OP_GE: case OP_AND: case OP_OR:
                    d--; cur[d - 1] = T_BOOL; break;
                case OP_LOAD: {
                    int slot = (int)in->ops[0];
                    int t = T_INT;
                    if (fn->slot_types && slot < fn->total_slots &&
                        fn->slot_types[slot] >= 0) {
                        t = fn->slot_types[slot];
                    } else if (slot < fn->param_count) {
                        t = fn->param_types[slot];
                    }
                    cur[d++] = (uint8_t)t;
                    break;
                }
                case OP_STORE: d--; break;
                case OP_DROP_LOCAL: break;
                case OP_JMP:
                    succ[nsucc++] = (int)in->ops[0]; fall = false;
                    break;
                case OP_JMP_IF_FALSE:
                    d--; succ[nsucc++] = (int)in->ops[0]; break;
                case OP_CALL: {
                    Function *callee =
                        find_function(prog, in->ops[0]);
                    d -= (int)in->ops[1];
                    if (callee && callee->return_type != T_VOID)
                        cur[d++] = (uint8_t)callee->return_type;
                    break;
                }
                case OP_RETURN: case OP_HALT: fall = false; break;
                case OP_ARRAY_NEW: cur[d - 1] = T_ARRAY; break;
                case OP_FARRAY_NEW: cur[d - 1] = T_FARRAY; break;
                case OP_BUILDER_NEW: cur[d - 1] = T_BUILDER; break;
                case OP_ARRAY_GET: case OP_STRING_GET:
                    cur[d - 1] = T_INT; break;
                case OP_FARRAY_GET: cur[d - 1] = T_FLOAT; break;
                case OP_ARRAY_SET: case OP_FARRAY_SET: d -= 2; break;
                case OP_ARRAY_LEN: case OP_STRING_LEN:
                case OP_FARRAY_LEN: case OP_MAP_LEN:
                    cur[d++] = T_INT; break;
                case OP_STRING_CONCAT: case OP_STRING_PUSH:
                case OP_ARRAY_PUSH: case OP_FARRAY_PUSH:
                    d--; break;
                case OP_INT_TO_STRING: cur[d - 1] = T_STRING; break;
                case OP_BUILDER_PUSH_STRING: break;
                case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
                    d--; break;
                case OP_BUILDER_FINISH: cur[d - 1] = T_STRING; break;
                case OP_ARRAY_POP:
                    cur[d++] = T_INT; cur[d++] = T_BOOL; break;
                case OP_FARRAY_POP:
                    cur[d++] = T_FLOAT; cur[d++] = T_BOOL; break;
                case OP_ARRAY_SORT: break;
                case OP_PRINT_INT: case OP_PRINT_BOOL:
                case OP_PRINT_FLOAT: d--; break;
                case OP_PRINT_STRING: case OP_PRINT_NEWLINE: break;
                case OP_CLOCK_MS: cur[d++] = T_INT; break;
                case OP_RANDOM_INT: cur[d - 1] = T_INT; break;
                case OP_READ_LINE:
                    cur[d++] = T_STRING; cur[d++] = T_BOOL; break;
                case OP_READ_INT:
                    cur[d++] = T_INT; cur[d++] = T_BOOL; break;
                case OP_FILE_OPEN:
                    cur[d - 2] = T_FILE; cur[d - 1] = T_BOOL; break;
                case OP_FILE_READ_LINE:
                    cur[d++] = T_STRING; cur[d++] = T_BOOL; break;
                case OP_FILE_WRITE_STRING:
                    cur[d++] = T_BOOL; break;
                case OP_FILE_CLOSE:
                    cur[d - 1] = T_BOOL; break;
                case OP_MAP_NEW: cur[d - 1] = T_MAP; break;
                case OP_MAP_PUT: cur[d - 1] = T_BOOL; break;
                case OP_MAP_GET:
                    cur[d++] = T_INT; cur[d++] = T_BOOL; break;
                case OP_MAP_REMOVE: cur[d++] = T_BOOL; break;
                case OP_RECORD_NEW: {
                    Shape *shape = find_shape(prog, in->ops[0]);
                    int fc = shape ? shape->field_count : 0;
                    d -= fc;
                    cur[d++] = (uint8_t)(shape
                        ? RECORD_TYPE_BASE + (int)(shape - prog->shapes)
                        : T_INT);
                    break;
                }
                case OP_RECORD_GET: {
                    int rec = d > 0 ? cur[d - 1] : T_INT;
                    int field_type = T_INT;
                    if (rec >= RECORD_TYPE_BASE &&
                        rec - RECORD_TYPE_BASE <
                            (int)prog->shape_count) {
                        Shape *shape =
                            &prog->shapes[rec - RECORD_TYPE_BASE];
                        if (in->ops[0] <
                                (uint64_t)shape->field_count) {
                            field_type =
                                shape->field_types[in->ops[0]];
                        }
                    }
                    cur[d++] = (uint8_t)field_type;
                    break;
                }
                case OP_RECORD_SET: d--; break;
                case OP_RECORD_SPLIT: {
                    int rec = d > 0 ? cur[d - 1] : T_INT;
                    d--;
                    if (rec >= RECORD_TYPE_BASE &&
                        rec - RECORD_TYPE_BASE <
                            (int)prog->shape_count) {
                        Shape *shape =
                            &prog->shapes[rec - RECORD_TYPE_BASE];
                        for (int f = 0; f < shape->field_count; f++) {
                            cur[d++] =
                                (uint8_t)shape->field_types[f];
                        }
                    }
                    break;
                }
                case OP_GFX_NEW:
                    cur[d - 2] = T_FRAMEBUFFER; cur[d - 1] = T_BOOL;
                    break;
                case OP_GFX_CLEAR: d -= 1; break;
                case OP_GFX_SET: d -= 3; break;
                case OP_GFX_RECT: case OP_GFX_LINE: d -= 5; break;
                case OP_GFX_DISC: d -= 4; break;
                case OP_GFX_GET:
                    d -= 2; cur[d++] = T_INT; break;
                case OP_GFX_WIDTH: case OP_GFX_HEIGHT:
                    cur[d++] = T_INT; break;
                case OP_GFX_SAVE_PPM: cur[d++] = T_BOOL; break;
                case OP_GFX_BLIT: d -= 2; break;
                case OP_GFX_WINDOW_OPEN:
                    /* title stays; width, height become window,
                       ok. */
                    cur[d - 2] = T_WINDOW; cur[d - 1] = T_BOOL;
                    break;
                case OP_GFX_PRESENT: cur[d++] = T_BOOL; break;
                case OP_GFX_POLL_KEY:
                    cur[d++] = T_INT; cur[d++] = T_BOOL; break;
                case OP_GFX_WINDOW_CLOSE:
                    cur[d - 1] = T_BOOL; break;
                case OP_GFX_SLEEP_MS: d--; break;
                case OP_INT_TO_FLOAT: cur[d - 1] = T_FLOAT; break;
                case OP_FLOAT_TO_INT: cur[d - 1] = T_INT; break;
                case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE:
                    d--; break;
                case OP_REFINE_RANGE: break;
                case OP_CHECK_RANGE: cur[d++] = T_BOOL; break;
                default: break;
            }
            if (fall && pc + 1 < n) succ[nsucc++] = (int)pc + 1;
            for (int k = 0; k < nsucc; k++) {
                int s = succ[k];
                if (s < 0 || (size_t)s >= n) continue;
                if (depths[s] < 0) {
                    depths[s] = d;
                    memcpy(types + (size_t)s * depth_cap, cur,
                           (size_t)d);
                    changed = true;
                }
            }
        }
        if (!changed) break;
    }
    free(cur);
}

/* Load a 64-bit immediate into x9 using movz/movk chunks. */
static void emit_imm(FILE *out, const char *reg, int64_t value) {
    uint64_t v = (uint64_t)value;
    fprintf(out, "    movz %s, #%llu\n", reg,
            (unsigned long long)(v & 0xffff));
    for (int shift = 16; shift < 64; shift += 16) {
        uint64_t chunk = (v >> shift) & 0xffff;
        if (chunk) {
            fprintf(out, "    movk %s, #%llu, lsl #%d\n", reg,
                    (unsigned long long)chunk, shift);
        }
    }
}

/* Print float helper for emit-asm, iteration 20: same algorithm
   and register plan as the numeric ARM64 helper, written in
   assembly letters because emit-asm is the scaffolding backend.
   x0 holds the double bits. Stack layout: out 0..63, digits
   64..863, limbs 864..1247, reversed top digits 1248..1263. */
static void emit_asm_print_float(FILE *out) {
    fprintf(out,
        "_machina_print_float:\n"
        "    sub sp, sp, #2048\n"
        "    mov x11, x0\n"
        "    lsr x9, x11, #63\n"
        "    lsr x10, x11, #52\n"
        "    and x10, x10, #2047\n"
        "    mov x17, #0\n"
        "    cmp x9, #0\n"
        "    b.eq Lpf_nosign\n"
        "    mov w0, #45\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "Lpf_nosign:\n"
        "    cmp x10, #2047\n"
        "    b.ne Lpf_finite\n"
        "    and x11, x11, #4503599627370495\n"
        "    cmp x11, #0\n"
        "    b.eq Lpf_inf\n"
        "    mov w0, #110\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov w0, #97\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov w0, #110\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    b Lpf_write\n"
        "Lpf_inf:\n"
        "    mov w0, #105\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov w0, #110\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov w0, #102\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    b Lpf_write\n"
        "Lpf_finite:\n"
        "    and x11, x11, #4503599627370495\n"
        "    cmp x10, #0\n"
        "    b.ne Lpf_normal\n"
        "    cmp x11, #0\n"
        "    b.ne Lpf_sub\n"
        "    mov w0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    b Lpf_write\n"
        "Lpf_sub:\n"
        "    mov x12, #-1074\n"
        "    b Lpf_limbs\n"
        "Lpf_normal:\n"
        "    mov x0, #4503599627370496\n"
        "    orr x11, x11, x0\n"
        "    sub x12, x10, #1075\n"
        "Lpf_limbs:\n"
        "    mov x13, #0\n"
        "Lpf_init_loop:\n"
        "    cmp x11, #0\n"
        "    b.eq Lpf_init_done\n"
        "    ldr x4, =1000000000\n"
        "    udiv x5, x11, x4\n"
        "    msub x6, x5, x4, x11\n"
        "    add x1, sp, #864\n"
        "    str w6, [x1, x13, lsl #2]\n"
        "    add x13, x13, #1\n"
        "    mov x11, x5\n"
        "    b Lpf_init_loop\n"
        "Lpf_init_done:\n"
        "    cmp x12, #0\n"
        "    b.lt Lpf_neg_e\n"
        "    mov x4, #30\n"
        "    sdiv x10, x12, x4\n"
        "    msub x5, x10, x4, x12\n"
        "    mov x8, #1\n"
        "    lsl x8, x8, x5\n"
        "    mov x11, #1073741824\n"
        "    mov x12, #0\n"
        "    b Lpf_mul_init\n"
        "Lpf_neg_e:\n"
        "    neg x5, x12\n"
        "    mov x4, #13\n"
        "    sdiv x10, x5, x4\n"
        "    msub x6, x10, x4, x5\n"
        "    mov x8, #1\n"
        "Lpf_rest_loop:\n"
        "    cmp x6, #0\n"
        "    b.eq Lpf_rest_done\n"
        "    mov x4, #5\n"
        "    mul x8, x8, x4\n"
        "    sub x6, x6, #1\n"
        "    b Lpf_rest_loop\n"
        "Lpf_rest_done:\n"
        "    ldr x11, =1220703125\n"
        "Lpf_mul_init:\n"
        "    mov x7, #0\n"
        "Lpf_outer:\n"
        "    cmp x7, x10\n"
        "    b.gt Lpf_mul_done\n"
        "    cmp x7, x10\n"
        "    b.eq Lpf_use_rest\n"
        "    mov x4, x11\n"
        "    b Lpf_have_factor\n"
        "Lpf_use_rest:\n"
        "    mov x4, x8\n"
        "Lpf_have_factor:\n"
        "    cmp x4, #1\n"
        "    b.eq Lpf_outer_next\n"
        "    ldr x9, =1000000000\n"
        "    mov x6, #0\n"
        "    mov x3, #0\n"
        "Lpf_inner:\n"
        "    cmp x3, x13\n"
        "    b.ge Lpf_inner_done\n"
        "    add x1, sp, #864\n"
        "    ldr w5, [x1, x3, lsl #2]\n"
        "    mul x5, x5, x4\n"
        "    add x5, x5, x6\n"
        "    udiv x6, x5, x9\n"
        "    msub x0, x6, x9, x5\n"
        "    add x1, sp, #864\n"
        "    str w0, [x1, x3, lsl #2]\n"
        "    add x3, x3, #1\n"
        "    b Lpf_inner\n"
        "Lpf_inner_done:\n"
        "Lpf_carry_loop:\n"
        "    cmp x6, #0\n"
        "    b.eq Lpf_outer_next\n"
        "    udiv x5, x6, x9\n"
        "    msub x0, x5, x9, x6\n"
        "    add x1, sp, #864\n"
        "    str w0, [x1, x13, lsl #2]\n"
        "    add x13, x13, #1\n"
        "    mov x6, x5\n"
        "    b Lpf_carry_loop\n"
        "Lpf_outer_next:\n"
        "    add x7, x7, #1\n"
        "    b Lpf_outer\n"
        "Lpf_mul_done:\n"
        "    mov x14, #0\n"
        "    sub x3, x13, #1\n"
        "    add x1, sp, #864\n"
        "    ldr w4, [x1, x3, lsl #2]\n"
        "    mov x5, #0\n"
        "Lpf_rev_loop:\n"
        "    cmp x4, #0\n"
        "    b.eq Lpf_rev_done\n"
        "    mov x2, #10\n"
        "    udiv x6, x4, x2\n"
        "    msub x0, x6, x2, x4\n"
        "    add x1, sp, #1248\n"
        "    strb w0, [x1, x5]\n"
        "    add x5, x5, #1\n"
        "    mov x4, x6\n"
        "    b Lpf_rev_loop\n"
        "Lpf_rev_done:\n"
        "Lpf_rev_copy:\n"
        "    cmp x5, #0\n"
        "    b.eq Lpf_rev_copy_done\n"
        "    sub x5, x5, #1\n"
        "    add x1, sp, #1248\n"
        "    ldrb w0, [x1, x5]\n"
        "    add x1, sp, #64\n"
        "    strb w0, [x1, x14]\n"
        "    add x14, x14, #1\n"
        "    b Lpf_rev_copy\n"
        "Lpf_rev_copy_done:\n"
        "    sub x7, x13, #2\n"
        "Lpf_limb_digits:\n"
        "    cmp x7, #0\n"
        "    b.lt Lpf_digits_done\n"
        "    add x1, sp, #864\n"
        "    ldr w4, [x1, x7, lsl #2]\n"
        "    ldr x5, =100000000\n"
        "Lpf_div_loop:\n"
        "    cmp x5, #0\n"
        "    b.eq Lpf_div_done\n"
        "    udiv x6, x4, x5\n"
        "    mov x2, #10\n"
        "    udiv x0, x6, x2\n"
        "    msub x0, x0, x2, x6\n"
        "    add x1, sp, #64\n"
        "    strb w0, [x1, x14]\n"
        "    add x14, x14, #1\n"
        "    udiv x5, x5, x2\n"
        "    b Lpf_div_loop\n"
        "Lpf_div_done:\n"
        "    sub x7, x7, #1\n"
        "    b Lpf_limb_digits\n"
        "Lpf_digits_done:\n"
        "    sub x15, x14, #1\n"
        "    add x15, x15, x12\n"
        "    cmp x14, #15\n"
        "    b.le Lpf_kept_nd\n"
        "    mov x16, #15\n"
        "    b Lpf_round_check\n"
        "Lpf_kept_nd:\n"
        "    mov x16, x14\n"
        "Lpf_round_check:\n"
        "    cmp x14, #15\n"
        "    b.le Lpf_strip\n"
        "    mov x3, #15\n"
        "    add x1, sp, #64\n"
        "    ldrb w4, [x1, x3]\n"
        "    mov x5, #0\n"
        "    mov x3, #16\n"
        "Lpf_sticky_loop:\n"
        "    cmp x3, x14\n"
        "    b.ge Lpf_sticky_done\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    cmp x0, #0\n"
        "    b.eq Lpf_sticky_next\n"
        "    mov x5, #1\n"
        "Lpf_sticky_next:\n"
        "    add x3, x3, #1\n"
        "    b Lpf_sticky_loop\n"
        "Lpf_sticky_done:\n"
        "    cmp x4, #5\n"
        "    b.gt Lpf_up\n"
        "    b.lt Lpf_strip\n"
        "    cmp x5, #0\n"
        "    b.ne Lpf_up\n"
        "    mov x3, #14\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    and x0, x0, #1\n"
        "    cmp x0, #0\n"
        "    b.eq Lpf_strip\n"
        "Lpf_up:\n"
        "    mov x3, #14\n"
        "Lpf_inc_loop:\n"
        "    cmp x3, #0\n"
        "    b.lt Lpf_inc_over\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    cmp x0, #9\n"
        "    b.ne Lpf_inc_digit\n"
        "    mov w0, #0\n"
        "    add x1, sp, #64\n"
        "    strb w0, [x1, x3]\n"
        "    sub x3, x3, #1\n"
        "    b Lpf_inc_loop\n"
        "Lpf_inc_digit:\n"
        "    add x0, x0, #1\n"
        "    add x1, sp, #64\n"
        "    strb w0, [x1, x3]\n"
        "    b Lpf_strip\n"
        "Lpf_inc_over:\n"
        "    mov x3, #0\n"
        "    mov w0, #1\n"
        "    add x1, sp, #64\n"
        "    strb w0, [x1, x3]\n"
        "    add x15, x15, #1\n"
        "Lpf_strip:\n"
        "    cmp x16, #1\n"
        "    b.le Lpf_format\n"
        "    sub x3, x16, #1\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    cmp x0, #0\n"
        "    b.ne Lpf_format\n"
        "    sub x16, x16, #1\n"
        "    b Lpf_strip\n"
        "Lpf_format:\n"
        "    add x0, x15, #4\n"
        "    cmp x0, #0\n"
        "    b.lt Lpf_sci\n"
        "    cmp x15, #15\n"
        "    b.ge Lpf_sci\n"
        "    cmp x15, #0\n"
        "    b.ge Lpf_fixed_int\n"
        "    b Lpf_fixed_frac\n"
        "Lpf_sci:\n"
        "    mov x3, #0\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    cmp x16, #1\n"
        "    b.le Lpf_sci_exp\n"
        "    mov w0, #46\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov x3, #1\n"
        "Lpf_sci_loop:\n"
        "    cmp x3, x16\n"
        "    b.ge Lpf_sci_exp\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    add x3, x3, #1\n"
        "    b Lpf_sci_loop\n"
        "Lpf_sci_exp:\n"
        "    mov w0, #101\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov x4, x15\n"
        "    cmp x4, #0\n"
        "    b.ge Lpf_sci_plus\n"
        "    mov w0, #45\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    neg x4, x4\n"
        "    b Lpf_sci_digits\n"
        "Lpf_sci_plus:\n"
        "    mov w0, #43\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "Lpf_sci_digits:\n"
        "    cmp x4, #100\n"
        "    b.lt Lpf_sci_two\n"
        "    mov x2, #100\n"
        "    udiv x0, x4, x2\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "Lpf_sci_two:\n"
        "    mov x2, #10\n"
        "    udiv x6, x4, x2\n"
        "    udiv x0, x6, x2\n"
        "    msub x0, x0, x2, x6\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    udiv x6, x4, x2\n"
        "    msub x0, x6, x2, x4\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    b Lpf_write\n"
        "Lpf_fixed_int:\n"
        "    add x4, x15, #1\n"
        "    mov x3, #0\n"
        "Lpf_fi_loop:\n"
        "    cmp x3, x4\n"
        "    b.ge Lpf_fi_frac\n"
        "    cmp x3, x16\n"
        "    b.lt Lpf_fi_digit\n"
        "    mov w0, #48\n"
        "    b Lpf_fi_next\n"
        "Lpf_fi_digit:\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    add x0, x0, #48\n"
        "Lpf_fi_next:\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    add x3, x3, #1\n"
        "    b Lpf_fi_loop\n"
        "Lpf_fi_frac:\n"
        "    cmp x16, x4\n"
        "    b.le Lpf_write\n"
        "    mov w0, #46\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov x3, x4\n"
        "Lpf_fi_frac_loop:\n"
        "    cmp x3, x16\n"
        "    b.ge Lpf_write\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    add x3, x3, #1\n"
        "    b Lpf_fi_frac_loop\n"
        "Lpf_fixed_frac:\n"
        "    mov w0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    mov w0, #46\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    neg x4, x15\n"
        "    sub x4, x4, #1\n"
        "    mov x3, #0\n"
        "Lpf_ff_zero_loop:\n"
        "    cmp x3, x4\n"
        "    b.ge Lpf_ff_digits\n"
        "    mov w0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    add x3, x3, #1\n"
        "    b Lpf_ff_zero_loop\n"
        "Lpf_ff_digits:\n"
        "    mov x3, #0\n"
        "Lpf_ff_loop:\n"
        "    cmp x3, x16\n"
        "    b.ge Lpf_write\n"
        "    add x1, sp, #64\n"
        "    ldrb w0, [x1, x3]\n"
        "    add x0, x0, #48\n"
        "    add x1, sp, x17\n"
        "    strb w0, [x1]\n"
        "    add x17, x17, #1\n"
        "    add x3, x3, #1\n"
        "    b Lpf_ff_loop\n"
        "Lpf_write:\n"
        "    mov x2, x17\n"
        "    mov x1, sp\n"
        "    mov x0, #1\n"
        "    mov x16, #4\n"
        "    svc #0x80\n"
        "    add sp, sp, #2048\n"
        "    ret\n\n");
}

static int emit_asm(Program *prog, const char *out_path,
                    const char *target) {
    bool linux = strcmp(target, "linux-arm64") == 0;
    if (!linux && strcmp(target, "macos-arm64") != 0) {
        return fail("E302: unknown target %s; use macos-arm64 or "
                    "linux-arm64 (windows-x64 is emit-bin only)",
                    target);
    }
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        if (fn->param_count > 8) {
            return fail("E301: emit-asm supports at most 8 parameters");
        }
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            uint64_t op = fn->instrs[pc].op;
            if (!emit_supported(op)) {
                return fail("E300: emit-asm does not support %s (%"
                            PRIu64 ") yet; the interpreter runs it",
                            opcode_name(op), op);
            }
        }
    }
    FILE *out = linux ? tmpfile() : fopen(out_path, "wb");
    if (!out) return fail("cannot write %s", out_path);
    fprintf(out,
        "// Generated by machina emit-asm. Checked numbers to ARM64.\n"
        "// Build on a Mac: clang -o program program.s\n"
        "    .section __TEXT,__text,regular,pure_instructions\n"
        "    .globl _main\n    .p2align 2\n_main:\n"
        "    stp x29, x30, [sp, #-16]!\n"
        "    mov x29, sp\n"
        "    bl _fn_%" PRIu64 "\n"
        "    mov x0, #0\n"
        "    ldp x29, x30, [sp], #16\n"
        "    ret\n\n", prog->entry_id);
    /* Trap and print helpers, written in assembly like the rest. */
    fprintf(out,
        "_machina_trap:\n"
        "    mov x2, x1\n"
        "    mov x1, x0\n"
        "    mov x0, #2\n"
        "    mov x16, #4\n"
        "    svc #0x80\n"
        "    mov x0, #1\n"
        "    mov x16, #1\n"
        "    svc #0x80\n"
        "_machina_write:\n"
        "    mov x2, x1\n"
        "    mov x1, x0\n"
        "    mov x0, #1\n"
        "    mov x16, #4\n"
        "    svc #0x80\n"
        "    ret\n"
        "_machina_print_int:\n"
        "    sub sp, sp, #48\n"
        "    add x1, sp, #47\n"
        "    mov w2, #0\n"
        "    strb w2, [x1]\n"
        "    cmp x0, #0\n"
        "    b.ge 1f\n"
        "    neg x0, x0\n"
        "    mov x3, #1\n"
        "    b 2f\n"
        "1:  mov x3, #0\n"
        "2:  mov x4, #10\n"
        "3:  udiv x5, x0, x4\n"
        "    msub x6, x5, x4, x0\n"
        "    add x6, x6, #48\n"
        "    sub x1, x1, #1\n"
        "    strb w6, [x1]\n"
        "    mov x0, x5\n"
        "    cmp x0, #0\n"
        "    b.ne 3b\n"
        "    cmp x3, #0\n"
        "    b.eq 4f\n"
        "    sub x1, x1, #1\n"
        "    mov w6, #45\n"
        "    strb w6, [x1]\n"
        "4:  add x2, sp, #47\n"
        "    sub x2, x2, x1\n"
        "    mov x0, #1\n"
        "    mov x16, #4\n"
        "    svc #0x80\n"
        "    add sp, sp, #48\n"
        "    ret\n\n");
    if (prog_uses_print_float(prog)) emit_asm_print_float(out);
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        int slots = fn->total_slots;
        int depth_cap = fn->max_depth + 8;
        int frame = (slots + depth_cap + 4) * 8;
        frame = (frame + 15) & ~15;
        fprintf(out, "_fn_%" PRIu64 ":\n", fn->id);
        fprintf(out,
            "    stp x29, x30, [sp, #-16]!\n"
            "    stp x19, x20, [sp, #-16]!\n"
            "    stp x21, x22, [sp, #-16]!\n"
            "    mov x29, sp\n"
            "    sub sp, sp, #%d\n"
            "    mov x21, sp\n"
            "    add x19, sp, #%d\n"
            "    mov x20, #0\n", frame, slots * 8);
        for (int p = 0; p < fn->param_count; p++) {
            fprintf(out, "    str x%d, [x21, #%d]\n", p, p * 8);
        }
        /* Stack types from the shared propagation, which
           uses checker-proved slot types for LOAD. */
        size_t n = fn->instr_count;
        int *depths = xmalloc(n * sizeof(int));
        uint8_t *types = xcalloc(n * (size_t)depth_cap, 1);
        propagate_stack_types(prog, fn, depth_cap, depths,
                              types);
        for (size_t pc = 0; pc < n; pc++) {
            Instr *in = &fn->instrs[pc];
            int d = depths[pc] < 0 ? 0 : depths[pc];
            uint8_t *cur = types + pc * (size_t)depth_cap;
            int top = d > 0 ? cur[d - 1] : T_INT;
            fprintf(out, "L%" PRIu64 "_%zu:\n", fn->id, pc);
            switch (in->op) {
                case OP_PUSH_INT:
                    emit_imm(out, "x9", in->ops[0]
                        ? -(int64_t)in->ops[1] : (int64_t)in->ops[1]);
                    fprintf(out, "    str x9, [x19, x20, lsl #3]\n"
                            "    add x20, x20, #1\n");
                    break;
                case OP_PUSH_FLOAT: {
                    double v = (double)in->ops[1];
                    for (uint64_t k = 0; k < in->ops[2]; k++) v /= 10.0;
                    if (in->ops[0]) v = -v;
                    uint64_t bits;
                    memcpy(&bits, &v, 8);
                    emit_imm(out, "x9", (int64_t)bits);
                    fprintf(out, "    str x9, [x19, x20, lsl #3]\n"
                            "    add x20, x20, #1\n");
                    break;
                }
                case OP_PUSH_BOOL:
                    fprintf(out, "    mov x9, #%" PRIu64 "\n"
                            "    str x9, [x19, x20, lsl #3]\n"
                            "    add x20, x20, #1\n", in->ops[0]);
                    break;
                case OP_PUSH_STRING:
                    fprintf(out,
                        "    adrp x9, Lstr_%" PRIu64 "_%zu@PAGE\n"
                        "    add x9, x9, Lstr_%" PRIu64 "_%zu@PAGEOFF\n"
                        "    str x9, [x19, x20, lsl #3]\n"
                        "    add x20, x20, #1\n",
                        fn->id, pc, fn->id, pc);
                    break;
                case OP_POP:
                    fprintf(out, "    sub x20, x20, #1\n");
                    break;
                case OP_DUP:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x10, [x19, x9, lsl #3]\n"
                        "    str x10, [x19, x20, lsl #3]\n"
                        "    add x20, x20, #1\n");
                    break;
                case OP_SWAP:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    sub x10, x20, #2\n"
                        "    ldr x11, [x19, x9, lsl #3]\n"
                        "    ldr x12, [x19, x10, lsl #3]\n"
                        "    str x12, [x19, x9, lsl #3]\n"
                        "    str x11, [x19, x10, lsl #3]\n");
                    break;
                case OP_ADD: case OP_SUB: case OP_MUL:
                case OP_DIV: case OP_MOD:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x10, [x19, x20, lsl #3]\n"
                        "    sub x9, x20, #1\n"
                        "    ldr x11, [x19, x9, lsl #3]\n");
                    if (top == T_FLOAT) {
                        const char *op = in->op == OP_ADD ? "fadd" :
                            in->op == OP_SUB ? "fsub" :
                            in->op == OP_MUL ? "fmul" : "fdiv";
                        fprintf(out,
                            "    fmov d0, x11\n    fmov d1, x10\n"
                            "    %s d0, d0, d1\n"
                            "    fmov x11, d0\n", op);
                    } else if (in->op == OP_ADD) {
                        fprintf(out, "    adds x11, x11, x10\n"
                                "    b.vs Loverflow\n");
                    } else if (in->op == OP_SUB) {
                        fprintf(out, "    subs x11, x11, x10\n"
                                "    b.vs Loverflow\n");
                    } else if (in->op == OP_MUL) {
                        fprintf(out,
                            "    mul x12, x11, x10\n"
                            "    smulh x13, x11, x10\n"
                            "    asr x14, x12, #63\n"
                            "    cmp x13, x14\n"
                            "    b.ne Loverflow\n"
                            "    mov x11, x12\n");
                    } else {
                        fprintf(out,
                            "    cmp x10, #0\n"
                            "    b.eq Ldivzero\n");
                        if (in->op == OP_DIV) {
                            fprintf(out,
                                "    mov x12, #-1\n"
                                "    cmp x10, x12\n"
                                "    b.ne 1f\n"
                                "    mov x12, #0x8000000000000000\n"
                                "    cmp x11, x12\n"
                                "    b.eq Loverflow\n"
                                "1:  sdiv x11, x11, x10\n");
                        } else {
                            fprintf(out,
                                "    sdiv x12, x11, x10\n"
                                "    msub x11, x12, x10, x11\n");
                        }
                    }
                    fprintf(out, "    str x11, [x19, x9, lsl #3]\n");
                    break;
                case OP_NEG:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x10, [x19, x9, lsl #3]\n");
                    if (top == T_FLOAT) {
                        fprintf(out, "    fmov d0, x10\n"
                                "    fneg d0, d0\n"
                                "    fmov x10, d0\n");
                    } else {
                        fprintf(out,
                            "    mov x11, #0x8000000000000000\n"
                            "    cmp x10, x11\n"
                            "    b.eq Loverflow\n"
                            "    neg x10, x10\n");
                    }
                    fprintf(out, "    str x10, [x19, x9, lsl #3]\n");
                    break;
                case OP_EQ: case OP_NE: case OP_LT: case OP_LE:
                case OP_GT: case OP_GE: {
                    const char *cc = in->op == OP_EQ ? "eq" :
                        in->op == OP_NE ? "ne" :
                        in->op == OP_LT ? "lt" :
                        in->op == OP_LE ? "le" :
                        in->op == OP_GT ? "gt" : "ge";
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x10, [x19, x20, lsl #3]\n"
                        "    sub x9, x20, #1\n"
                        "    ldr x11, [x19, x9, lsl #3]\n");
                    if (top == T_FLOAT) {
                        fprintf(out, "    fmov d0, x11\n"
                                "    fmov d1, x10\n"
                                "    fcmp d0, d1\n");
                    } else {
                        fprintf(out, "    cmp x11, x10\n");
                    }
                    fprintf(out, "    cset x11, %s\n"
                            "    str x11, [x19, x9, lsl #3]\n", cc);
                    break;
                }
                case OP_AND: case OP_OR:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x10, [x19, x20, lsl #3]\n"
                        "    sub x9, x20, #1\n"
                        "    ldr x11, [x19, x9, lsl #3]\n"
                        "    %s x11, x11, x10\n"
                        "    and x11, x11, #1\n"
                        "    str x11, [x19, x9, lsl #3]\n",
                        in->op == OP_AND ? "and" : "orr");
                    break;
                case OP_NOT:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x10, [x19, x9, lsl #3]\n"
                        "    eor x10, x10, #1\n"
                        "    str x10, [x19, x9, lsl #3]\n");
                    break;
                case OP_LOAD:
                    fprintf(out,
                        "    ldr x9, [x21, #%" PRIu64 "]\n"
                        "    str x9, [x19, x20, lsl #3]\n"
                        "    add x20, x20, #1\n", in->ops[0] * 8);
                    break;
                case OP_STORE:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x9, [x19, x20, lsl #3]\n"
                        "    str x9, [x21, #%" PRIu64 "]\n",
                        in->ops[0] * 8);
                    break;
                case OP_DROP_LOCAL:
                    fprintf(out, "    str xzr, [x21, #%" PRIu64 "]\n",
                            in->ops[0] * 8);
                    break;
                case OP_JMP:
                    fprintf(out, "    b L%" PRIu64 "_%" PRIu64 "\n",
                            fn->id, in->ops[0]);
                    break;
                case OP_JMP_IF_FALSE:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x9, [x19, x20, lsl #3]\n"
                        "    cmp x9, #0\n"
                        "    b.eq L%" PRIu64 "_%" PRIu64 "\n",
                        fn->id, in->ops[0]);
                    break;
                case OP_CALL: {
                    Function *callee = find_function(prog, in->ops[0]);
                    int argc_ = (int)in->ops[1];
                    for (int k = 0; k < argc_; k++) {
                        fprintf(out,
                            "    sub x9, x20, #%d\n"
                            "    ldr x%d, [x19, x9, lsl #3]\n",
                            argc_ - k, k);
                    }
                    fprintf(out, "    sub x20, x20, #%d\n"
                            "    bl _fn_%" PRIu64 "\n",
                            argc_, in->ops[0]);
                    if (callee && callee->return_type != T_VOID) {
                        fprintf(out,
                            "    str x0, [x19, x20, lsl #3]\n"
                            "    add x20, x20, #1\n");
                    }
                    break;
                }
                case OP_RETURN:
                    if (fn->return_type != T_VOID) {
                        fprintf(out,
                            "    sub x9, x20, #1\n"
                            "    ldr x0, [x19, x9, lsl #3]\n");
                    } else {
                        fprintf(out, "    mov x0, #0\n");
                    }
                    fprintf(out,
                        "    add sp, sp, #%d\n"
                        "    ldp x21, x22, [sp], #16\n"
                        "    ldp x19, x20, [sp], #16\n"
                        "    ldp x29, x30, [sp], #16\n"
                        "    ret\n", frame);
                    break;
                case OP_HALT:
                    fprintf(out,
                        "    mov x0, #0\n"
                        "    mov x16, #1\n"
                        "    svc #0x80\n");
                    break;
                case OP_PRINT_INT:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x0, [x19, x20, lsl #3]\n"
                        "    bl _machina_print_int\n");
                    break;
                case OP_PRINT_FLOAT:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x0, [x19, x20, lsl #3]\n"
                        "    bl _machina_print_float\n");
                    break;
                case OP_PRINT_BOOL:
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x9, [x19, x20, lsl #3]\n"
                        "    cmp x9, #0\n"
                        "    b.eq 1f\n"
                        "    adrp x0, Ltrue@PAGE\n"
                        "    add x0, x0, Ltrue@PAGEOFF\n"
                        "    mov x1, #4\n"
                        "    b 2f\n"
                        "1:  adrp x0, Lfalse@PAGE\n"
                        "    add x0, x0, Lfalse@PAGEOFF\n"
                        "    mov x1, #5\n"
                        "2:  bl _machina_write\n");
                    break;
                case OP_PRINT_STRING:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x0, [x19, x9, lsl #3]\n"
                        "    mov x1, x0\n"
                        "1:  ldrb w10, [x1]\n"
                        "    cmp w10, #0\n"
                        "    b.eq 2f\n"
                        "    add x1, x1, #1\n"
                        "    b 1b\n"
                        "2:  sub x1, x1, x0\n"
                        "    bl _machina_write\n");
                    break;
                case OP_PRINT_NEWLINE:
                    fprintf(out,
                        "    adrp x0, Lnewline@PAGE\n"
                        "    add x0, x0, Lnewline@PAGEOFF\n"
                        "    mov x1, #1\n"
                        "    bl _machina_write\n");
                    break;
                case OP_INT_TO_FLOAT:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x10, [x19, x9, lsl #3]\n"
                        "    scvtf d0, x10\n"
                        "    fmov x10, d0\n"
                        "    str x10, [x19, x9, lsl #3]\n");
                    break;
                case OP_FLOAT_TO_INT:
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x10, [x19, x9, lsl #3]\n"
                        "    fmov d0, x10\n"
                        "    fcvtzs x10, d0\n"
                        "    str x10, [x19, x9, lsl #3]\n");
                    break;
                case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE: {
                    const char *label = in->op == OP_ASSERT
                        ? "Lassert" : in->op == OP_REQUIRE
                        ? "Lrequire" : "Lensure";
                    fprintf(out,
                        "    sub x20, x20, #1\n"
                        "    ldr x9, [x19, x20, lsl #3]\n"
                        "    cmp x9, #0\n"
                        "    b.eq %s\n", label);
                    break;
                }
                case OP_REFINE_RANGE: case OP_CHECK_RANGE: {
                    int64_t lo = in->ops[0] ? -(int64_t)in->ops[1]
                                            : (int64_t)in->ops[1];
                    int64_t hi = in->ops[2] ? -(int64_t)in->ops[3]
                                            : (int64_t)in->ops[3];
                    fprintf(out,
                        "    sub x9, x20, #1\n"
                        "    ldr x10, [x19, x9, lsl #3]\n");
                    emit_imm(out, "x11", lo);
                    emit_imm(out, "x12", hi);
                    if (in->op == OP_REFINE_RANGE) {
                        fprintf(out,
                            "    cmp x10, x11\n"
                            "    b.lt Lrefine\n"
                            "    cmp x10, x12\n"
                            "    b.gt Lrefine\n");
                    } else {
                        fprintf(out,
                            "    cmp x10, x11\n"
                            "    cset x13, ge\n"
                            "    cmp x10, x12\n"
                            "    cset x14, le\n"
                            "    and x13, x13, x14\n"
                            "    str x13, [x19, x20, lsl #3]\n"
                            "    add x20, x20, #1\n");
                    }
                    break;
                }
                default:
                    break;
            }
        }
        free(depths); free(types);
        fprintf(out,
            "    mov x0, #0\n"
            "    add sp, sp, #%d\n"
            "    ldp x21, x22, [sp], #16\n"
            "    ldp x19, x20, [sp], #16\n"
            "    ldp x29, x30, [sp], #16\n"
            "    ret\n\n", frame);
    }
    fprintf(out,
        "Loverflow:\n"
        "    adrp x0, Lmsg_overflow@PAGE\n"
        "    add x0, x0, Lmsg_overflow@PAGEOFF\n"
        "    mov x1, #32\n"
        "    b _machina_trap\n"
        "Ldivzero:\n"
        "    adrp x0, Lmsg_divzero@PAGE\n"
        "    add x0, x0, Lmsg_divzero@PAGEOFF\n"
        "    mov x1, #32\n"
        "    b _machina_trap\n"
        "Lassert:\n"
        "    adrp x0, Lmsg_assert@PAGE\n"
        "    add x0, x0, Lmsg_assert@PAGEOFF\n"
        "    mov x1, #32\n"
        "    b _machina_trap\n"
        "Lrequire:\n"
        "    adrp x0, Lmsg_require@PAGE\n"
        "    add x0, x0, Lmsg_require@PAGEOFF\n"
        "    mov x1, #65\n"
        "    b _machina_trap\n"
        "Lensure:\n"
        "    adrp x0, Lmsg_ensure@PAGE\n"
        "    add x0, x0, Lmsg_ensure@PAGEOFF\n"
        "    mov x1, #63\n"
        "    b _machina_trap\n"
        "Lrefine:\n"
        "    adrp x0, Lmsg_refine@PAGE\n"
        "    add x0, x0, Lmsg_refine@PAGEOFF\n"
        "    mov x1, #43\n"
        "    b _machina_trap\n"
        "    .section __TEXT,__cstring,cstring_literals\n"
        "Ltrue: .asciz \"true\"\n"
        "Lfalse: .asciz \"false\"\n"
        "Lnewline: .asciz \"\\n\"\n"
        "Lmsg_overflow: .asciz \"machina: R003: integer overflow\\n\"\n"
        "Lmsg_divzero: .asciz \"machina: R002: division by zero\\n\"\n"
        "Lmsg_assert: .asciz \"machina: R020: assertion failed\\n\"\n"
        "Lmsg_require: .asciz \"machina: R021: requirement failed; "
        "the caller broke the contract\\n\"\n"
        "Lmsg_ensure: .asciz \"machina: R022: promise failed; the "
        "function broke its contract\\n\"\n"
        "Lmsg_refine: .asciz \"machina: R023: value outside refined "
        "range\\n\"\n");
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            if (in->op != OP_PUSH_STRING) continue;
            fprintf(out, "Lstr_%" PRIu64 "_%zu: .asciz \"", fn->id, pc);
            for (size_t k = 0; k < in->str_len; k++) {
                char buf[8];
                int len = encode_utf8(in->str[k], buf);
                for (int j = 0; j < len; j++) {
                    fprintf(out, "\\%03o", (unsigned char)buf[j]);
                }
            }
            fprintf(out, "\"\n");
        }
    }
    if (!linux) { fclose(out); return 0; }
    /* Linux ARM64: same instructions, Linux entry, sections, and
       syscall numbers. Transform the macOS text line by line. */
    fflush(out);
    rewind(out);
    FILE *real = fopen(out_path, "wb");
    if (!real) { fclose(out); return fail("cannot write %s", out_path); }
    char line[1024];
    bool in_start = false;
    while (fgets(line, sizeof line, out)) {
        if (strstr(line, "Build on a Mac")) {
            fprintf(real, "// Build on Linux: clang -o program "
                          "program.s\n");
        } else if (strstr(line, ".section __TEXT,__text")) {
            fprintf(real, "    .text\n");
        } else if (strstr(line, ".section __TEXT,__cstring")) {
            fprintf(real, "    .section .rodata\n");
        } else if (strstr(line, ".globl _main")) {
            fprintf(real, "    .globl _start\n");
        } else if (strcmp(line, "_main:\n") == 0) {
            fprintf(real, "_start:\n");
            in_start = true;
        } else if (in_start && strstr(line, "ldp x29, x30")) {
            /* _start has no return address; exit instead. */
        } else if (in_start && strcmp(line, "    ret\n") == 0) {
            fprintf(real, "    mov x8, #93\n    svc #0\n");
            in_start = false;
        } else if (strstr(line, "adrp") && strstr(line, "@PAGE")) {
            char reg[16], label[128];
            if (sscanf(line, " adrp %15[^,], %127[^@]", reg,
                       label) == 2) {
                fprintf(real, "    adrp %s, %s\n", reg, label);
            }
        } else if (strstr(line, "@PAGEOFF")) {
            char reg[16], reg2[16], label[128];
            if (sscanf(line, " add %15[^,], %15[^,], %127[^@]",
                       reg, reg2, label) == 3) {
                fprintf(real, "    add %s, %s, :lo12:%s\n",
                        reg, reg2, label);
            }
        } else if (strstr(line, "mov x16, #4")) {
            fprintf(real, "    mov x8, #64\n");
        } else if (strstr(line, "mov x16, #1")) {
            fprintf(real, "    mov x8, #93\n");
        } else if (strstr(line, "svc #0x80")) {
            fprintf(real, "    svc #0\n");
        } else {
            fputs(line, real);
        }
    }
    fclose(out);
    fclose(real);
    return 0;
}


/* ------------------------------------------------------------------ */
/* Direct numeric machine code: no assembly letters, no assembler,    */
/* no linker. Machina computes every ARM64 instruction word itself    */
/* and writes a complete ELF64 executable itself. The encodings       */
/* below are checked against clang's assembler in the test suite,     */
/* word by word, for every instruction form used here. Staging is     */
/* honest: ELF for linux-arm64 (iteration 10), Mach-O plus ad-hoc     */
/* Apple code signing for macos-arm64 (iteration 11), PE later.       */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t *words;
    size_t count;
    size_t cap;
    int64_t *labels;      /* code labels: word index, -1 unset */
    size_t label_count;
    size_t label_cap;
    struct { size_t at; int kind; size_t label; } *fixups;
    size_t fixup_count;
    size_t fixup_cap;
} BinCode;

/* Fixup kinds: 0 branch, 1 branch-link, 2 branch-cond, 3 adr data. */
static void bin_word(BinCode *c, uint32_t w) {
    if (c->count == c->cap) {
        c->cap = c->cap ? c->cap * 2 : 256;
        c->words = xrealloc(c->words, c->cap * sizeof(uint32_t));
    }
    c->words[c->count++] = w;
}

static size_t bin_new_label(BinCode *c) {
    if (c->label_count == c->label_cap) {
        c->label_cap = c->label_cap ? c->label_cap * 2 : 64;
        c->labels = xrealloc(c->labels,
                             c->label_cap * sizeof(int64_t));
    }
    c->labels[c->label_count] = -1;
    return c->label_count++;
}

static void bin_set_label(BinCode *c, size_t label) {
    c->labels[label] = (int64_t)c->count;
}

static void bin_fixup(BinCode *c, int kind, size_t label) {
    if (c->fixup_count == c->fixup_cap) {
        c->fixup_cap = c->fixup_cap ? c->fixup_cap * 2 : 64;
        c->fixups = xrealloc(c->fixups, c->fixup_cap *
                             sizeof(*c->fixups));
    }
    c->fixups[c->fixup_count].at = c->count;
    c->fixups[c->fixup_count].kind = kind;
    c->fixups[c->fixup_count].label = label;
    c->fixup_count++;
}

/* Register numbers: x0-x22 as themselves, 29 frame, 30 link,
   31 stack pointer or zero register depending on instruction. */
static void bin_movz(BinCode *c, int rd, uint64_t imm16, int shift) {
    bin_word(c, 0xD2800000u | ((uint32_t)(shift / 16) << 21) |
             ((uint32_t)(imm16 & 0xffff) << 5) | (uint32_t)rd);
}

static void bin_movk(BinCode *c, int rd, uint64_t imm16, int shift) {
    bin_word(c, 0xF2800000u | ((uint32_t)(shift / 16) << 21) |
             ((uint32_t)(imm16 & 0xffff) << 5) | (uint32_t)rd);
}

/* Load a full 64-bit immediate: movz then movk per nonzero chunk. */
static void bin_imm(BinCode *c, int rd, uint64_t v) {
    bin_movz(c, rd, v & 0xffff, 0);
    for (int shift = 16; shift < 64; shift += 16) {
        uint64_t chunk = (v >> shift) & 0xffff;
        if (chunk) bin_movk(c, rd, chunk, shift);
    }
}

static void bin_mov_reg(BinCode *c, int rd, int rm) {
    bin_word(c, 0xAA0003E0u | ((uint32_t)rm << 16) | (uint32_t)rd);
}

static void bin_add_imm(BinCode *c, int rd, int rn, int imm) {
    bin_word(c, 0x91000000u | ((uint32_t)imm << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}

static void bin_sub_imm(BinCode *c, int rd, int rn, int imm) {
    bin_word(c, 0xD1000000u | ((uint32_t)imm << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}

/* Adjust sp by a frame size, any size, preserving x0. */
static void bin_sp_adjust(BinCode *c, int bytes, bool subtract) {
    if (bytes <= 4095) {
        if (subtract) bin_sub_imm(c, 31, 31, bytes);
        else bin_add_imm(c, 31, 31, bytes);
    } else {
        bin_imm(c, 9, (uint64_t)bytes);
        bin_word(c, (subtract ? 0xCB000000u : 0x8B000000u) |
                 (9u << 16) | (31u << 5) | 31u);
    }
}

static void bin_cmp_imm0(BinCode *c, int rn) {
    bin_word(c, 0xF100001Fu | ((uint32_t)rn << 5));
}

static void bin_cmp_reg(BinCode *c, int rn, int rm) {
    bin_word(c, 0xEB00001Fu | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5));
}

static void bin_ldr_stack(BinCode *c, int rt, int rbase, int ridx) {
    /* ldr xt, [xbase, xidx, lsl #3] */
    bin_word(c, 0xF8607800u | ((uint32_t)ridx << 16) |
             ((uint32_t)rbase << 5) | (uint32_t)rt);
}

static void bin_str_stack(BinCode *c, int rt, int rbase, int ridx) {
    bin_word(c, 0xF8207800u | ((uint32_t)ridx << 16) |
             ((uint32_t)rbase << 5) | (uint32_t)rt);
}

/* Load or store a local slot at byte offset from x21. */
static void bin_local(BinCode *c, bool load, int rt, uint64_t offset) {
    if (offset <= 32760) {
        bin_word(c, (load ? 0xF9400000u : 0xF9000000u) |
                 ((uint32_t)(offset / 8) << 10) | (21u << 5) |
                 (uint32_t)rt);
    } else {
        bin_imm(c, 10, offset);
        bin_word(c, (load ? 0xF8606800u : 0xF8206800u) |
                 (10u << 16) | (21u << 5) | (uint32_t)rt);
    }
}

static void bin_b(BinCode *c, size_t label) {
    bin_fixup(c, 0, label);
    bin_word(c, 0x14000000u);
}

static void bin_bl(BinCode *c, size_t label) {
    bin_fixup(c, 1, label);
    bin_word(c, 0x94000000u);
}

static void bin_bcond(BinCode *c, int cond, size_t label) {
    bin_fixup(c, 2, label);
    bin_word(c, 0x54000000u | (uint32_t)cond);
}

static void bin_adr_data(BinCode *c, int rd, size_t data_label) {
    bin_fixup(c, 3, data_label);
    bin_word(c, 0x10000000u | (uint32_t)rd);
}

static void bin_ret(BinCode *c) { bin_word(c, 0xD65F03C0u); }

/* One syscall, two operating systems. Linux: number in x8, svc #0.
   macOS: number in x16, svc #0x80. Arguments stay in x0-x2. */
static void bin_syscall(BinCode *c, bool macos, int linux_no,
                        int mac_no) {
    bin_movz(c, macos ? 16 : 8,
             (uint64_t)(macos ? mac_no : linux_no), 0);
    bin_word(c, macos ? 0xD4001001u : 0xD4000001u);
}

static void bin_stp_pre(BinCode *c, int rt, int rt2) {
    /* stp rt, rt2, [sp, #-16]! */
    bin_word(c, 0xA9800000u | (0x7eu << 15) |
             ((uint32_t)rt2 << 10) | (31u << 5) | (uint32_t)rt);
}

static void bin_ldp_post(BinCode *c, int rt, int rt2) {
    /* ldp rt, rt2, [sp], #16 */
    bin_word(c, 0xA8C00000u | (2u << 15) |
             ((uint32_t)rt2 << 10) | (31u << 5) | (uint32_t)rt);
}

static void bin_cset(BinCode *c, int rd, int cond) {
    /* cset rd, cond is csinc rd, xzr, xzr, invert(cond) */
    bin_word(c, 0x9A9F07E0u | ((uint32_t)(cond ^ 1) << 12) |
             (uint32_t)rd);
}

/* Heap runtime primitives. Offsets are unsigned immediates:
   ldr/str scale by 8, ldrb/strb by 1. */
static void bin_ldr_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0xF9400000u | ((uint32_t)(off / 8) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_str_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0xF9000000u | ((uint32_t)(off / 8) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_strb_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0x39000000u | ((uint32_t)off << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_ldrb_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0x39400000u | ((uint32_t)off << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_ldrb_reg(BinCode *c, int rt, int rn, int rm) {
    bin_word(c, 0x38606800u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_strb_reg(BinCode *c, int rt, int rn, int rm) {
    bin_word(c, 0x38206800u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_add_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x8B000000u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_sub_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0xCB000000u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_orr_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0xAA000000u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_and_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x8A000000u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_eor_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0xCA000000u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_mul_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x9B007C00u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
/* and rd, rn, #(2^k - 1) for k in 1..63 */
static void bin_and_mask(BinCode *c, int rd, int rn, int k) {
    bin_word(c, 0x92400000u | ((uint32_t)(k - 1) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_lsl_imm(BinCode *c, int rd, int rn, int shift) {
    bin_word(c, 0xD3400000u | ((uint32_t)(64 - shift) << 16) |
             ((uint32_t)(63 - shift) << 10) | ((uint32_t)rn << 5) |
             (uint32_t)rd);
}
static void bin_lsr_imm(BinCode *c, int rd, int rn, int shift) {
    bin_word(c, 0xD3400000u | ((uint32_t)shift << 16) |
             (63u << 10) | ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_cmp_imm(BinCode *c, int rn, int imm) {
    bin_word(c, 0xF1000000u | ((uint32_t)imm << 10) |
             ((uint32_t)rn << 5) | 31u);
}
/* cbz/cbnz use fixup kind 4, imm19 like branch-cond. */
static void bin_cbz(BinCode *c, int rt, size_t label) {
    bin_fixup(c, 4, label);
    bin_word(c, 0xB4000000u | (uint32_t)rt);
}
static void bin_cbnz(BinCode *c, int rt, size_t label) {
    bin_fixup(c, 4, label);
    bin_word(c, 0xB5000000u | (uint32_t)rt);
}

/* Window binding helpers (iteration 19). Fixup kind 5 is an
   adrp to the __DATA globals page of a window Mach-O; kind 6 is
   an adr to a code label, for the drawRect and delegate method
   implementations handed to class_addMethod. External calls go
   through blr on a pointer loaded from the globals, so the
   caller-saved registers are the only ones an outside call can
   clobber; x19 to x22 and the value stack survive. */
static void bin_adrp_globals(BinCode *c, int rd) {
    bin_fixup(c, 5, 0);
    bin_word(c, 0x90000000u | (uint32_t)rd);
}
static void bin_adr_code(BinCode *c, int rd, size_t label) {
    bin_fixup(c, 6, label);
    bin_word(c, 0x10000000u | (uint32_t)rd);
}
static void bin_blr(BinCode *c, int rn) {
    bin_word(c, 0xD63F0000u | ((uint32_t)rn << 5));
}
static void bin_scvtf(BinCode *c, int dd, int xn) {
    /* scvtf dd, xn: signed int to double, NSRect fields. */
    bin_word(c, 0x9E620000u | ((uint32_t)xn << 5) | (uint32_t)dd);
}
static void bin_str_d_off(BinCode *c, int dt, int rn, int off) {
    bin_word(c, 0xFD000000u | ((uint32_t)(off / 8) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)dt);
}
static void bin_ldr_d_off(BinCode *c, int dt, int rn, int off) {
    bin_word(c, 0xFD400000u | ((uint32_t)(off / 8) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)dt);
}
static void bin_fcmp_d_zero(BinCode *c, int dn) {
    bin_word(c, 0x1E602008u | ((uint32_t)dn << 5));
}
static void bin_sxtb(BinCode *c, int rd, int rn) {
    /* sxtb rd, wn: BOOL returns as a signed char. */
    bin_word(c, 0x93401C00u | ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_uxth(BinCode *c, int rd, int rn) {
    /* uxth rd, wn: keyCode returns as an unsigned short. */
    bin_word(c, 0x53003C00u | ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_sdiv_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x9AC00C00u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_udiv_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x9AC00800u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_msub_reg(BinCode *c, int rd, int rn, int rm, int ra) {
    /* msub rd, rn, rm, ra: rd = ra - rn * rm */
    bin_word(c, 0x9B008000u | ((uint32_t)rm << 16) |
             ((uint32_t)ra << 10) | ((uint32_t)rn << 5) |
             (uint32_t)rd);
}
static void bin_lsl_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x9AC02000u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}
static void bin_neg_reg(BinCode *c, int rd, int rn) {
    bin_word(c, 0xCB0003E0u | ((uint32_t)rn << 16) | (uint32_t)rd);
}
static void bin_ldr_w_reg(BinCode *c, int rt, int rn) {
    /* ldr wt, [xn], zero-extended */
    bin_word(c, 0xB9400000u | ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_str_w_reg(BinCode *c, int rt, int rn) {
    bin_word(c, 0xB9000000u | ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_ldr_w_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0xB9400000u | ((uint32_t)(off / 4) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_str_w_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0xB9000000u | ((uint32_t)(off / 4) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_ldrh_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0x79400000u | ((uint32_t)(off / 2) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_strh_off(BinCode *c, int rt, int rn, int off) {
    bin_word(c, 0x79000000u | ((uint32_t)(off / 2) << 10) |
             ((uint32_t)rn << 5) | (uint32_t)rt);
}
static void bin_lsr_reg(BinCode *c, int rd, int rn, int rm) {
    bin_word(c, 0x9AC02400u | ((uint32_t)rm << 16) |
             ((uint32_t)rn << 5) | (uint32_t)rd);
}

/* Condition codes. */
enum { CC_EQ = 0, CC_NE = 1, CC_HS = 2, CC_LO = 3, CC_VS = 6,
       CC_HI = 8, CC_LS = 9, CC_GE = 10, CC_LT = 11,
       CC_GT = 12, CC_LE = 13 };

/* Data labels: fixed strings first, then program string literals. */
enum { DATA_TRUE = 0, DATA_FALSE, DATA_NEWLINE, DATA_MSG_OVERFLOW,
       DATA_MSG_DIVZERO, DATA_MSG_ASSERT, DATA_MSG_REQUIRE,
       DATA_MSG_ENSURE, DATA_MSG_REFINE, DATA_MSG_ARRAY_LEN,
       DATA_MSG_ARRAY_INDEX, DATA_MSG_STRING_INDEX,
       DATA_MSG_ALLOC_BUDGET, DATA_MSG_BAD_CP, DATA_MSG_BUILDER_CAP,
       DATA_MSG_ALLOC_FAIL, DATA_MSG_RECORD_DEPTH,
       DATA_MSG_MAP_CAP, DATA_MSG_RANDOM_BOUND,
       DATA_FIXED_COUNT };

/* Trap stub indexes, in message order from DATA_MSG_OVERFLOW. */
enum { TRAP_OVERFLOW = 0, TRAP_DIVZERO, TRAP_ASSERT, TRAP_REQUIRE,
       TRAP_ENSURE, TRAP_REFINE, TRAP_ARRAY_LEN, TRAP_ARRAY_INDEX,
       TRAP_STRING_INDEX, TRAP_ALLOC_BUDGET, TRAP_BAD_CP,
       TRAP_BUILDER_CAP, TRAP_ALLOC_FAIL, TRAP_RECORD_DEPTH,
       TRAP_MAP_CAP, TRAP_RANDOM_BOUND, TRAP_COUNT };

static const char *const bin_messages[] = {
    "true", "false", "\n",
    "machina: R003: integer overflow\n",
    "machina: R002: division by zero\n",
    "machina: R020: assertion failed\n",
    "machina: R021: requirement failed; the caller broke the contract\n",
    "machina: R022: promise failed; the function broke its contract\n",
    "machina: R023: value outside refined range\n",
    "machina: R005: array length out of range\n",
    "machina: R006: array index out of bounds\n",
    "machina: R007: string index out of bounds\n",
    "machina: R011: allocation budget exceeded\n",
    "machina: R012: bad codepoint\n",
    "machina: R013: builder capacity out of range\n",
    "machina: R016: allocation failed, out of memory\n",
    "machina: R014: record nesting deeper than 256\n",
    "machina: R015: map capacity out of range\n",
    "machina: R008: RANDOM_INT bound must be positive\n",
};


/* ------------------------------------------------------------------ */
/* Native heap runtime, written in emitted instructions. One object  */
/* layout for string, builder, arrays, records, and maps:            */
/*   [len][cap][cp_len][kind][data...]                               */
/* len is byte length for text, element count for arrays, field     */
/* count for records, and live entry count for maps. cap is the     */
/* matching capacity. cp_len is codepoints for text, nesting depth  */
/* for records, and live plus tombstone entries for maps. kind is   */
/* the type code; record kind is 16 plus the shape index. Record     */
/* data is one 8 byte slot per field. Map data is cap entries of    */
/* [key pointer][value], inline in the map allocation; key 0 is     */
/* empty and key 1 is a tombstone. Shape metadata is read-only      */
/* data after the string literals: 72 bytes per shape, one field    */
/* count byte, then one type byte per field, padded. Clone and      */
/* drop read it to walk owned fields through any nesting.           */
/* The allocator block header sits 16 bytes before the object:       */
/*   [block size][free-list next]                                    */
/* Allocator state lives in the first page of the first mmap chunk,  */
/* pointed to by x22 on ARM64 and r14 on x86-64, both callee-saved   */
/* registers the value-stack frame already preserves:                 */
/*   [free head][arena cursor][arena end][allocation count][seed]    */
/* Allocation is first-fit over a free list with splitting, then     */
/* bump allocation inside arena chunks from mmap (Linux/macOS) or    */
/* VirtualAlloc (Windows). Freed blocks return to the free list;     */
/* there is no coalescing and no garbage collector, because the      */
/* ownership checker proves exactly one owner frees each object.     */
/* Every allocation event counts against the same budget as the      */
/* interpreter, 10000000, and traps R011 past it. Operating system   */
/* chunk requests do not count, matching the interpreter counting    */
/* language allocations, not malloc internals. Clone counts one     */
/* allocation at the top, like the interpreter, and nested copies    */
/* use the raw allocator. Map growth and key copies count without    */
/* trapping, matching the interpreter counting those events without  */
/* checking the result. Allocation failure traps R016, never a      */
/* null dereference. Map hash seed comes from the operating system   */
/* when the program hashes keys: getrandom on Linux, getentropy on  */
/* macOS, BCryptGenRandom on Windows.                                */
/* ------------------------------------------------------------------ */

enum { HEAP_INIT = 0, HEAP_ALLOC, HEAP_ALLOC_RAW, HEAP_ALLOC_SOFT,
       HEAP_FREE, HEAP_DROP, HEAP_GROW, HEAP_MEMCPY,
       HEAP_MEMSET0, HEAP_UTF8, HEAP_INT_FORMAT, HEAP_STR_FROM,
       HEAP_CONCAT, HEAP_STR_PUSH, HEAP_INT_STR, HEAP_BUILDER_NEW,
       HEAP_BUILDER_RESERVE, HEAP_BUILDER_PUSH_STR,
       HEAP_BUILDER_PUSH_INT, HEAP_BUILDER_PUSH_CP, HEAP_CLONE,
       HEAP_CLONE_RAW, HEAP_CLONE_SOFT,
       HEAP_ARRAY_NEW, HEAP_ARRAY_PUSH, HEAP_ARRAY_SORT,
       HEAP_STRING_GET, HEAP_STR_EQ, HEAP_MAP_NEW, HEAP_MAP_HASH,
       HEAP_MAP_SLOT, HEAP_MAP_GROW, HEAP_MAP_PUT, HEAP_MAP_GET,
       HEAP_MAP_REMOVE, HEAP_COUNT };

/* Emit the ARM64 heap runtime. Helpers take arguments in x0-x2,
   return in x0, clobber x0-x15, and preserve x19-x22, x29, and
   the value stack. trap_stub holds the trap label indexes. */
/* Window runtime labels (iterations 19 and 21). Mac
   helpers first, then the Linux X11 helpers. */
enum { WIN_SEL = 0, WIN_MSG_ID, WIN_MSG_VOID, WIN_MSG_VOID_ID,
       WIN_MSG_VOID_BOOL, WIN_MSG_BOOL, WIN_STRING, WIN_POOL_NEW,
       WIN_POOL_DRAIN, WIN_LOAD_API, WIN_MAP_KEY, WIN_ENQUEUE,
       WIN_PUMP, WIN_REFRESH, WIN_DESTROY_NS, WIN_DROP, WIN_OPEN,
       WIN_PRESENT, WIN_POLL, WIN_CLOSE, WIN_SLEEP, WIN_DRAW_RECT,
       WIN_SHOULD_CLOSE,
       /* Linux X11 helpers, iteration 21. */
       WIN_X_WAIT, WIN_X_SEND, WIN_X_RECV, WIN_X_REQUEST,
       WIN_X_MAP_SYM, WIN_X_MAP_KEY, WIN_X_HANDLE,
       WIN_X_READ_MSG, WIN_X_WAIT_REPLY, WIN_X_INTERN,
       WIN_X_CHANGE_PROP, WIN_X_COMPONENT,
       WIN_X_PRESENT_IMAGE, WIN_COUNT };

enum { IO_STR_FROM = 0, IO_READ_READER, IO_READ_STDIN,
       IO_READ_INT, IO_FILE_OPEN, IO_FILE_READ, IO_FILE_WRITE,
       IO_FILE_CLOSE, IO_DROP_FILE, IO_CLOCK, IO_RANDOM,
       IO_COUNT };

/* Print float helper, iteration 20: x0 holds the double bits.
   Mirrors format_float_g15 step for step: decompose, exact
   integer in base 1000000000 limbs on the stack, round to 15
   significant digits ties to even, %g layout, one write syscall.
   No allocation, so the allocation budget does not move. Only
   caller-saved registers x0 to x17 are used; x19 to x22 and the
   value stack survive. Stack layout: out 0..63, digits s
   64..863, limbs 864..1247, reversed top digits 1248..1263.
   Registers: x9 sign, x10 exponent field then steps, x11
   mantissa then chunk, x12 binary exponent then decimal
   exponent, x13 limb count, x14 digit count, x15 decimal
   exponent of the leading digit, x16 kept digits, x17 output
   length, x7 outer counter, x8 rest factor. */
static void pf_append(BinCode *c, int ch) {
    bin_add_imm(c, 1, 31, 0);
    bin_add_reg(c, 1, 1, 17);
    bin_strb_off(c, ch, 1, 0);
    bin_add_imm(c, 17, 17, 1);
}
static void pf_append_imm(BinCode *c, int ch) {
    bin_movz(c, 0, (uint64_t)ch, 0);
    pf_append(c, 0);
}
static void pf_load_s(BinCode *c, int rd, int index) {
    bin_add_imm(c, 1, 31, 64);
    bin_ldrb_reg(c, rd, 1, index);
}
static void pf_store_s(BinCode *c, int ch, int index) {
    bin_add_imm(c, 1, 31, 64);
    bin_strb_reg(c, ch, 1, index);
}
static void pf_load_limb(BinCode *c, int rd, int index) {
    bin_add_imm(c, 1, 31, 864);
    bin_lsl_imm(c, 2, index, 2);
    bin_add_reg(c, 1, 1, 2);
    bin_ldr_w_reg(c, rd, 1);
}
static void pf_store_limb(BinCode *c, int val, int index) {
    bin_add_imm(c, 1, 31, 864);
    bin_lsl_imm(c, 2, index, 2);
    bin_add_reg(c, 1, 1, 2);
    bin_str_w_reg(c, val, 1);
}

static void bin_emit_print_float(BinCode *c, bool macos,
                                 size_t label) {
    bin_set_label(c, label);
    size_t l_nosign = bin_new_label(c);
    size_t l_finite = bin_new_label(c);
    size_t l_inf = bin_new_label(c);
    size_t l_write = bin_new_label(c);
    size_t l_normal = bin_new_label(c);
    size_t l_sub = bin_new_label(c);
    size_t l_limbs = bin_new_label(c);
    size_t l_init_loop = bin_new_label(c);
    size_t l_init_done = bin_new_label(c);
    size_t l_neg_e = bin_new_label(c);
    size_t l_rest_loop = bin_new_label(c);
    size_t l_rest_done = bin_new_label(c);
    size_t l_mul_init = bin_new_label(c);
    size_t l_outer = bin_new_label(c);
    size_t l_use_rest = bin_new_label(c);
    size_t l_have_factor = bin_new_label(c);
    size_t l_inner = bin_new_label(c);
    size_t l_inner_done = bin_new_label(c);
    size_t l_carry_loop = bin_new_label(c);
    size_t l_outer_next = bin_new_label(c);
    size_t l_mul_done = bin_new_label(c);
    size_t l_rev_loop = bin_new_label(c);
    size_t l_rev_done = bin_new_label(c);
    size_t l_rev_copy = bin_new_label(c);
    size_t l_rev_copy_done = bin_new_label(c);
    size_t l_limb_digits = bin_new_label(c);
    size_t l_div_loop = bin_new_label(c);
    size_t l_div_done = bin_new_label(c);
    size_t l_digits_done = bin_new_label(c);
    size_t l_kept_nd = bin_new_label(c);
    size_t l_round_check = bin_new_label(c);
    size_t l_sticky_loop = bin_new_label(c);
    size_t l_sticky_done = bin_new_label(c);
    size_t l_sticky_next = bin_new_label(c);
    size_t l_up = bin_new_label(c);
    size_t l_inc_loop = bin_new_label(c);
    size_t l_inc_digit = bin_new_label(c);
    size_t l_inc_over = bin_new_label(c);
    size_t l_strip = bin_new_label(c);
    size_t l_format = bin_new_label(c);
    size_t l_sci = bin_new_label(c);
    size_t l_sci_loop = bin_new_label(c);
    size_t l_sci_exp = bin_new_label(c);
    size_t l_sci_plus = bin_new_label(c);
    size_t l_sci_digits = bin_new_label(c);
    size_t l_sci_two = bin_new_label(c);
    size_t l_fixed_int = bin_new_label(c);
    size_t l_fi_loop = bin_new_label(c);
    size_t l_fi_digit = bin_new_label(c);
    size_t l_fi_next = bin_new_label(c);
    size_t l_fi_frac = bin_new_label(c);
    size_t l_fi_frac_loop = bin_new_label(c);
    size_t l_fixed_frac = bin_new_label(c);
    size_t l_ff_zero_loop = bin_new_label(c);
    size_t l_ff_digits = bin_new_label(c);
    size_t l_ff_loop = bin_new_label(c);

    bin_sp_adjust(c, 2048, true);
    bin_mov_reg(c, 11, 0);              /* bits */
    bin_lsr_imm(c, 9, 11, 63);         /* sign */
    bin_lsr_imm(c, 10, 11, 52);
    bin_and_mask(c, 10, 10, 11);       /* exponent field */
    bin_movz(c, 17, 0, 0);              /* pos */
    bin_cmp_imm0(c, 9);
    bin_bcond(c, CC_EQ, l_nosign);
    pf_append_imm(c, '-');
    bin_set_label(c, l_nosign);
    bin_cmp_imm(c, 10, 2047);
    bin_bcond(c, CC_NE, l_finite);
    bin_and_mask(c, 11, 11, 52);
    bin_cmp_imm0(c, 11);
    bin_bcond(c, CC_EQ, l_inf);
    pf_append_imm(c, 'n');
    pf_append_imm(c, 'a');
    pf_append_imm(c, 'n');
    bin_b(c, l_write);
    bin_set_label(c, l_inf);
    pf_append_imm(c, 'i');
    pf_append_imm(c, 'n');
    pf_append_imm(c, 'f');
    bin_b(c, l_write);
    bin_set_label(c, l_finite);
    bin_and_mask(c, 11, 11, 52);       /* frac */
    bin_cmp_imm0(c, 10);
    bin_bcond(c, CC_NE, l_normal);
    bin_cmp_imm0(c, 11);
    bin_bcond(c, CC_NE, l_sub);
    pf_append_imm(c, '0');
    bin_b(c, l_write);
    bin_set_label(c, l_sub);
    bin_imm(c, 12, (uint64_t)-1074);   /* e2 */
    bin_b(c, l_limbs);
    bin_set_label(c, l_normal);
    bin_imm(c, 0, 1ULL << 52);
    bin_orr_reg(c, 11, 11, 0);         /* m */
    bin_sub_imm(c, 12, 10, 1075);      /* e2 */
    bin_set_label(c, l_limbs);
    bin_movz(c, 13, 0, 0);              /* nl */
    bin_set_label(c, l_init_loop);
    bin_cmp_imm0(c, 11);
    bin_bcond(c, CC_EQ, l_init_done);
    bin_imm(c, 4, 1000000000ULL);
    bin_udiv_reg(c, 5, 11, 4);
    bin_msub_reg(c, 6, 5, 4, 11);
    pf_store_limb(c, 6, 13);
    bin_add_imm(c, 13, 13, 1);
    bin_mov_reg(c, 11, 5);
    bin_b(c, l_init_loop);
    bin_set_label(c, l_init_done);
    bin_cmp_imm0(c, 12);
    bin_bcond(c, CC_LT, l_neg_e);
    /* e2 >= 0: steps = e2 / 30, chunk 2^30, rest 2^(e2 % 30) */
    bin_movz(c, 4, 30, 0);
    bin_sdiv_reg(c, 10, 12, 4);        /* steps */
    bin_msub_reg(c, 5, 10, 4, 12);     /* e2 % 30 */
    bin_movz(c, 8, 1, 0);
    bin_lsl_reg(c, 8, 8, 5);           /* rest */
    bin_imm(c, 11, 1ULL << 30);        /* chunk */
    bin_movz(c, 12, 0, 0);              /* dec_exp */
    bin_b(c, l_mul_init);
    bin_set_label(c, l_neg_e);
    /* e2 < 0: k = -e2, steps = k / 13, chunk 5^13, rest 5^(k%13),
       dec_exp stays e2 in x12. */
    bin_neg_reg(c, 5, 12);              /* k */
    bin_movz(c, 4, 13, 0);
    bin_sdiv_reg(c, 10, 5, 4);         /* steps */
    bin_msub_reg(c, 6, 10, 4, 5);      /* k % 13 */
    bin_movz(c, 8, 1, 0);               /* rest */
    bin_set_label(c, l_rest_loop);
    bin_cmp_imm0(c, 6);
    bin_bcond(c, CC_EQ, l_rest_done);
    bin_movz(c, 4, 5, 0);
    bin_mul_reg(c, 8, 8, 4);
    bin_sub_imm(c, 6, 6, 1);
    bin_b(c, l_rest_loop);
    bin_set_label(c, l_rest_done);
    bin_imm(c, 11, 1220703125ULL);     /* chunk 5^13 */
    bin_set_label(c, l_mul_init);
    bin_movz(c, 7, 0, 0);               /* i */
    bin_set_label(c, l_outer);
    bin_cmp_reg(c, 7, 10);
    bin_bcond(c, CC_GT, l_mul_done);
    bin_cmp_reg(c, 7, 10);
    bin_bcond(c, CC_EQ, l_use_rest);
    bin_mov_reg(c, 4, 11);              /* factor = chunk */
    bin_b(c, l_have_factor);
    bin_set_label(c, l_use_rest);
    bin_mov_reg(c, 4, 8);               /* factor = rest */
    bin_set_label(c, l_have_factor);
    bin_cmp_imm(c, 4, 1);
    bin_bcond(c, CC_EQ, l_outer_next);
    bin_imm(c, 9, 1000000000ULL);      /* divisor, sign is done */
    bin_movz(c, 6, 0, 0);               /* carry */
    bin_movz(c, 3, 0, 0);               /* j */
    bin_set_label(c, l_inner);
    bin_cmp_reg(c, 3, 13);
    bin_bcond(c, CC_GE, l_inner_done);
    pf_load_limb(c, 5, 3);
    bin_mul_reg(c, 5, 5, 4);
    bin_add_reg(c, 5, 5, 6);
    bin_udiv_reg(c, 6, 5, 9);          /* carry */
    bin_msub_reg(c, 0, 6, 9, 5);       /* remainder */
    pf_store_limb(c, 0, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_inner);
    bin_set_label(c, l_inner_done);
    bin_set_label(c, l_carry_loop);
    bin_cmp_imm0(c, 6);
    bin_bcond(c, CC_EQ, l_outer_next);
    bin_udiv_reg(c, 5, 6, 9);
    bin_msub_reg(c, 0, 5, 9, 6);
    pf_store_limb(c, 0, 13);
    bin_add_imm(c, 13, 13, 1);
    bin_mov_reg(c, 6, 5);
    bin_b(c, l_carry_loop);
    bin_set_label(c, l_outer_next);
    bin_add_imm(c, 7, 7, 1);
    bin_b(c, l_outer);
    bin_set_label(c, l_mul_done);
    /* Digits: top limb without leading zeros, then 9 per limb. */
    bin_movz(c, 14, 0, 0);              /* nd */
    bin_sub_imm(c, 3, 13, 1);
    pf_load_limb(c, 4, 3);              /* top */
    bin_movz(c, 5, 0, 0);               /* rev count */
    bin_set_label(c, l_rev_loop);
    bin_cmp_imm0(c, 4);
    bin_bcond(c, CC_EQ, l_rev_done);
    bin_movz(c, 2, 10, 0);
    bin_udiv_reg(c, 6, 4, 2);
    bin_msub_reg(c, 0, 6, 2, 4);
    bin_add_imm(c, 1, 31, 1248);
    bin_strb_reg(c, 0, 1, 5);
    bin_add_imm(c, 5, 5, 1);
    bin_mov_reg(c, 4, 6);
    bin_b(c, l_rev_loop);
    bin_set_label(c, l_rev_done);
    bin_set_label(c, l_rev_copy);
    bin_cmp_imm0(c, 5);
    bin_bcond(c, CC_EQ, l_rev_copy_done);
    bin_sub_imm(c, 5, 5, 1);
    bin_add_imm(c, 1, 31, 1248);
    bin_ldrb_reg(c, 0, 1, 5);
    pf_store_s(c, 0, 14);
    bin_add_imm(c, 14, 14, 1);
    bin_b(c, l_rev_copy);
    bin_set_label(c, l_rev_copy_done);
    bin_sub_imm(c, 7, 13, 2);           /* j = nl - 2 */
    bin_set_label(c, l_limb_digits);
    bin_cmp_imm0(c, 7);
    bin_bcond(c, CC_LT, l_digits_done);
    pf_load_limb(c, 4, 7);
    bin_imm(c, 5, 100000000ULL);       /* div */
    bin_set_label(c, l_div_loop);
    bin_cmp_imm0(c, 5);
    bin_bcond(c, CC_EQ, l_div_done);
    bin_udiv_reg(c, 6, 4, 5);          /* limb / div */
    bin_movz(c, 2, 10, 0);
    bin_udiv_reg(c, 0, 6, 2);
    bin_msub_reg(c, 0, 0, 2, 6);       /* digit */
    pf_store_s(c, 0, 14);
    bin_add_imm(c, 14, 14, 1);
    bin_udiv_reg(c, 5, 5, 2);          /* div /= 10 */
    bin_b(c, l_div_loop);
    bin_set_label(c, l_div_done);
    bin_sub_imm(c, 7, 7, 1);
    bin_b(c, l_limb_digits);
    bin_set_label(c, l_digits_done);
    bin_sub_imm(c, 15, 14, 1);
    bin_add_reg(c, 15, 15, 12);        /* exp10 */
    bin_cmp_imm(c, 14, 15);
    bin_bcond(c, CC_LE, l_kept_nd);
    bin_movz(c, 16, 15, 0);             /* kept */
    bin_b(c, l_round_check);
    bin_set_label(c, l_kept_nd);
    bin_mov_reg(c, 16, 14);
    bin_set_label(c, l_round_check);
    bin_cmp_imm(c, 14, 15);
    bin_bcond(c, CC_LE, l_strip);
    bin_movz(c, 3, 15, 0);
    pf_load_s(c, 4, 3);                 /* round digit */
    bin_movz(c, 5, 0, 0);               /* sticky */
    bin_movz(c, 3, 16, 0);              /* i */
    bin_set_label(c, l_sticky_loop);
    bin_cmp_reg(c, 3, 14);
    bin_bcond(c, CC_GE, l_sticky_done);
    pf_load_s(c, 0, 3);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_EQ, l_sticky_next);
    bin_movz(c, 5, 1, 0);
    bin_set_label(c, l_sticky_next);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_sticky_loop);
    bin_set_label(c, l_sticky_done);
    bin_cmp_imm(c, 4, 5);
    bin_bcond(c, CC_GT, l_up);
    bin_bcond(c, CC_LT, l_strip);
    bin_cmp_imm0(c, 5);
    bin_bcond(c, CC_NE, l_up);
    bin_movz(c, 3, 14, 0);
    pf_load_s(c, 0, 3);
    bin_and_mask(c, 0, 0, 1);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_EQ, l_strip);
    bin_set_label(c, l_up);
    bin_movz(c, 3, 14, 0);              /* i */
    bin_set_label(c, l_inc_loop);
    bin_cmp_imm0(c, 3);
    bin_bcond(c, CC_LT, l_inc_over);
    pf_load_s(c, 0, 3);
    bin_cmp_imm(c, 0, 9);
    bin_bcond(c, CC_NE, l_inc_digit);
    bin_movz(c, 0, 0, 0);
    pf_store_s(c, 0, 3);
    bin_sub_imm(c, 3, 3, 1);
    bin_b(c, l_inc_loop);
    bin_set_label(c, l_inc_digit);
    bin_add_imm(c, 0, 0, 1);
    pf_store_s(c, 0, 3);
    bin_b(c, l_strip);
    bin_set_label(c, l_inc_over);
    bin_movz(c, 3, 0, 0);
    bin_movz(c, 0, 1, 0);
    pf_store_s(c, 0, 3);
    bin_add_imm(c, 15, 15, 1);         /* exp10++ */
    bin_set_label(c, l_strip);
    bin_cmp_imm(c, 16, 1);
    bin_bcond(c, CC_LE, l_format);
    bin_sub_imm(c, 3, 16, 1);
    pf_load_s(c, 0, 3);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_NE, l_format);
    bin_sub_imm(c, 16, 16, 1);
    bin_b(c, l_strip);
    bin_set_label(c, l_format);
    bin_add_imm(c, 0, 15, 4);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LT, l_sci);
    bin_cmp_imm(c, 15, 15);
    bin_bcond(c, CC_GE, l_sci);
    bin_cmp_imm0(c, 15);
    bin_bcond(c, CC_GE, l_fixed_int);
    bin_b(c, l_fixed_frac);
    bin_set_label(c, l_sci);
    bin_movz(c, 3, 0, 0);
    pf_load_s(c, 0, 3);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_cmp_imm(c, 16, 1);
    bin_bcond(c, CC_LE, l_sci_exp);
    pf_append_imm(c, '.');
    bin_movz(c, 3, 1, 0);               /* i */
    bin_set_label(c, l_sci_loop);
    bin_cmp_reg(c, 3, 16);
    bin_bcond(c, CC_GE, l_sci_exp);
    pf_load_s(c, 0, 3);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_sci_loop);
    bin_set_label(c, l_sci_exp);
    pf_append_imm(c, 'e');
    bin_mov_reg(c, 4, 15);              /* ex */
    bin_cmp_imm0(c, 4);
    bin_bcond(c, CC_GE, l_sci_plus);
    pf_append_imm(c, '-');
    bin_neg_reg(c, 4, 4);
    bin_b(c, l_sci_digits);
    bin_set_label(c, l_sci_plus);
    pf_append_imm(c, '+');
    bin_set_label(c, l_sci_digits);
    bin_cmp_imm(c, 4, 100);
    bin_bcond(c, CC_LT, l_sci_two);
    bin_movz(c, 2, 100, 0);
    bin_udiv_reg(c, 0, 4, 2);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_set_label(c, l_sci_two);
    bin_movz(c, 2, 10, 0);
    bin_udiv_reg(c, 6, 4, 2);
    bin_udiv_reg(c, 0, 6, 2);
    bin_msub_reg(c, 0, 0, 2, 6);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_udiv_reg(c, 6, 4, 2);
    bin_msub_reg(c, 0, 6, 2, 4);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_b(c, l_write);
    bin_set_label(c, l_fixed_int);
    bin_add_imm(c, 4, 15, 1);          /* int_digits */
    bin_movz(c, 3, 0, 0);               /* i */
    bin_set_label(c, l_fi_loop);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_GE, l_fi_frac);
    bin_cmp_reg(c, 3, 16);
    bin_bcond(c, CC_LT, l_fi_digit);
    bin_movz(c, 0, 48, 0);
    bin_b(c, l_fi_next);
    bin_set_label(c, l_fi_digit);
    pf_load_s(c, 0, 3);
    bin_add_imm(c, 0, 0, 48);
    bin_set_label(c, l_fi_next);
    pf_append(c, 0);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_fi_loop);
    bin_set_label(c, l_fi_frac);
    bin_cmp_reg(c, 16, 4);
    bin_bcond(c, CC_LE, l_write);
    pf_append_imm(c, '.');
    bin_mov_reg(c, 3, 4);               /* i = int_digits */
    bin_set_label(c, l_fi_frac_loop);
    bin_cmp_reg(c, 3, 16);
    bin_bcond(c, CC_GE, l_write);
    pf_load_s(c, 0, 3);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_fi_frac_loop);
    bin_set_label(c, l_fixed_frac);
    pf_append_imm(c, '0');
    pf_append_imm(c, '.');
    bin_neg_reg(c, 4, 15);
    bin_sub_imm(c, 4, 4, 1);           /* leading zeros */
    bin_movz(c, 3, 0, 0);
    bin_set_label(c, l_ff_zero_loop);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_GE, l_ff_digits);
    pf_append_imm(c, '0');
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_ff_zero_loop);
    bin_set_label(c, l_ff_digits);
    bin_movz(c, 3, 0, 0);
    bin_set_label(c, l_ff_loop);
    bin_cmp_reg(c, 3, 16);
    bin_bcond(c, CC_GE, l_write);
    pf_load_s(c, 0, 3);
    bin_add_imm(c, 0, 0, 48);
    pf_append(c, 0);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, l_ff_loop);
    bin_set_label(c, l_write);
    bin_add_imm(c, 1, 31, 0);          /* buffer */
    bin_mov_reg(c, 2, 17);              /* length */
    bin_movz(c, 0, 1, 0);
    bin_syscall(c, macos, 64, 4);       /* write(1, buf, len) */
    bin_sp_adjust(c, 2048, false);
    bin_ret(c);
}

static void bin_emit_heap(BinCode *c, bool macos,
                          const size_t *trap_stub, size_t *heap,
                          size_t shape_meta_label, bool uses_maps,
                          const size_t *io, bool uses_files,
                          const size_t *win, bool uses_window) {
    int mmap_flags = macos ? 0x1002 : 0x22;
    /* init: mmap the first chunk, x22 points at its first page. */
    bin_set_label(c, heap[HEAP_INIT]);
    bin_movz(c, 0, 0, 0);
    bin_imm(c, 1, 1048576);
    bin_movz(c, 2, 3, 0);                 /* PROT_READ|PROT_WRITE */
    bin_movz(c, 3, (uint64_t)mmap_flags, 0);
    bin_word(c, 0x92800000u | 4u);        /* mov x4, #-1 */
    bin_movz(c, 5, 0, 0);
    bin_syscall(c, macos, 222, 197);      /* mmap */
    bin_add_imm(c, 12, 0, 4095);
    bin_cmp_imm(c, 12, 4095);
    bin_bcond(c, CC_LO, trap_stub[TRAP_ALLOC_FAIL]);
    bin_mov_reg(c, 22, 0);
    bin_add_imm(c, 1, 0, 4096);
    bin_str_off(c, 1, 22, 8);             /* arena cursor */
    bin_imm(c, 1, 1048576);
    bin_add_reg(c, 1, 0, 1);
    bin_str_off(c, 1, 22, 16);            /* arena end */
    if (uses_maps) {
        /* Seed the map hash from the operating system. Linux
           getrandom fills 8 bytes or reports how many it wrote;
           macOS getentropy returns 0 on success. A failed call
           falls back to mixing the heap address, stack address,
           and process id. That fallback is weaker and exists so
           an old kernel cannot make maps unusable. */
        size_t seed_done = bin_new_label(c);
        size_t seed_fallback = bin_new_label(c);
        bin_add_imm(c, 0, 22, 32);
        bin_movz(c, 1, 8, 0);
        bin_movz(c, 2, 0, 0);
        bin_syscall(c, macos, 278, 500);
        if (macos) {
            bin_cmp_imm0(c, 0);
            bin_bcond(c, CC_NE, seed_fallback);
        } else {
            bin_cmp_imm(c, 0, 8);
            bin_bcond(c, CC_NE, seed_fallback);
        }
        bin_b(c, seed_done);
        bin_set_label(c, seed_fallback);
        bin_word(c, 0x910003E3u);         /* mov x3, sp */
        bin_eor_reg(c, 3, 3, 22);
        bin_syscall(c, macos, 172, 20);   /* getpid */
        bin_eor_reg(c, 0, 0, 3);
        bin_imm(c, 1, 0x9E3779B97F4A7C15ULL);
        bin_mul_reg(c, 0, 0, 1);
        bin_str_off(c, 0, 22, 32);
        bin_set_label(c, seed_done);
        bin_ldr_off(c, 0, 22, 32);
        size_t seed_nonzero = bin_new_label(c);
        bin_cbnz(c, 0, seed_nonzero);
        bin_movz(c, 0, 1, 0);
        bin_str_off(c, 0, 22, 32);
        bin_set_label(c, seed_nonzero);
    }
    bin_ret(c);

    /* alloc(x0 size) -> x0 object pointer, 16 byte aligned. */
    bin_set_label(c, heap[HEAP_ALLOC]);
    bin_ldr_off(c, 1, 22, 24);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 22, 24);
    bin_imm(c, 2, DEFAULT_MAX_ALLOCS);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HI, trap_stub[TRAP_ALLOC_BUDGET]);
    size_t alloc_body = bin_new_label(c);
    bin_b(c, alloc_body);
    /* Raw allocation for nested clone copies: the top clone
       already counted one allocation, like the interpreter. */
    bin_set_label(c, heap[HEAP_ALLOC_RAW]);
    bin_b(c, alloc_body);
    /* Soft allocation for map growth and key copies: counted,
       but the interpreter does not check those two counts, so
       native code does not trap on them either. */
    bin_set_label(c, heap[HEAP_ALLOC_SOFT]);
    bin_ldr_off(c, 1, 22, 24);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 22, 24);
    bin_set_label(c, alloc_body);
    bin_imm(c, 2, 1ULL << 62);
    bin_cmp_reg(c, 0, 2);
    bin_bcond(c, CC_HS, trap_stub[TRAP_ALLOC_FAIL]);
    bin_add_imm(c, 9, 0, 16);
    bin_add_imm(c, 9, 9, 15);
    bin_lsr_imm(c, 9, 9, 4);
    bin_lsl_imm(c, 9, 9, 4);              /* need, in x9 */
    bin_cmp_imm(c, 9, 32);
    size_t alloc_need_ok = bin_new_label(c);
    bin_bcond(c, CC_HS, alloc_need_ok);
    bin_movz(c, 9, 32, 0);
    bin_set_label(c, alloc_need_ok);
    bin_ldr_off(c, 1, 22, 0);             /* free head */
    bin_movz(c, 2, 0, 0);                 /* previous block */
    size_t alloc_loop = bin_new_label(c);
    size_t alloc_bump = bin_new_label(c);
    size_t alloc_found = bin_new_label(c);
    bin_set_label(c, alloc_loop);
    bin_cbz(c, 1, alloc_bump);
    bin_ldr_off(c, 3, 1, 0);              /* block size */
    bin_cmp_reg(c, 3, 9);
    bin_bcond(c, CC_HS, alloc_found);
    bin_mov_reg(c, 2, 1);
    bin_ldr_off(c, 1, 1, 8);
    bin_b(c, alloc_loop);
    bin_set_label(c, alloc_found);
    bin_ldr_off(c, 4, 1, 8);              /* next free block */
    size_t alloc_head = bin_new_label(c);
    size_t alloc_unlinked = bin_new_label(c);
    bin_cbz(c, 2, alloc_head);
    bin_str_off(c, 4, 2, 8);
    bin_b(c, alloc_unlinked);
    bin_set_label(c, alloc_head);
    bin_str_off(c, 4, 22, 0);
    bin_set_label(c, alloc_unlinked);
    bin_sub_reg(c, 5, 3, 9);              /* remainder */
    bin_cmp_imm(c, 5, 32);
    size_t alloc_whole = bin_new_label(c);
    bin_bcond(c, CC_LO, alloc_whole);
    bin_str_off(c, 9, 1, 0);              /* split the block */
    bin_add_reg(c, 6, 1, 9);
    bin_str_off(c, 5, 6, 0);
    bin_ldr_off(c, 4, 22, 0);
    bin_str_off(c, 4, 6, 8);
    bin_str_off(c, 6, 22, 0);
    bin_set_label(c, alloc_whole);
    bin_add_imm(c, 0, 1, 16);
    bin_ret(c);
    bin_set_label(c, alloc_bump);
    bin_ldr_off(c, 1, 22, 8);
    bin_ldr_off(c, 2, 22, 16);
    bin_sub_reg(c, 3, 2, 1);
    bin_cmp_reg(c, 3, 9);
    size_t alloc_take = bin_new_label(c);
    bin_bcond(c, CC_HS, alloc_take);
    bin_add_imm(c, 11, 9, 4095);
    bin_lsr_imm(c, 11, 11, 12);
    bin_lsl_imm(c, 11, 11, 12);           /* chunk, page rounded */
    bin_imm(c, 12, 1048576);
    bin_cmp_reg(c, 11, 12);
    size_t alloc_chunk_ok = bin_new_label(c);
    bin_bcond(c, CC_HS, alloc_chunk_ok);
    bin_mov_reg(c, 11, 12);
    bin_set_label(c, alloc_chunk_ok);
    bin_movz(c, 0, 0, 0);
    bin_mov_reg(c, 1, 11);
    bin_movz(c, 2, 3, 0);
    bin_movz(c, 3, (uint64_t)mmap_flags, 0);
    bin_word(c, 0x92800000u | 4u);
    bin_movz(c, 5, 0, 0);
    bin_syscall(c, macos, 222, 197);      /* mmap */
    bin_add_imm(c, 12, 0, 4095);
    bin_cmp_imm(c, 12, 4095);
    bin_bcond(c, CC_LO, trap_stub[TRAP_ALLOC_FAIL]);
    bin_str_off(c, 0, 22, 8);
    bin_add_reg(c, 2, 0, 11);
    bin_str_off(c, 2, 22, 16);
    bin_mov_reg(c, 1, 0);
    bin_set_label(c, alloc_take);
    bin_add_reg(c, 3, 1, 9);
    bin_str_off(c, 3, 22, 8);
    bin_str_off(c, 9, 1, 0);
    bin_add_imm(c, 0, 1, 16);
    bin_ret(c);

    /* free(x0 ptr): null is a no-op, else push on the free list. */
    bin_set_label(c, heap[HEAP_FREE]);
    size_t free_done = bin_new_label(c);
    bin_cbz(c, 0, free_done);
    bin_sub_imm(c, 1, 0, 16);
    bin_ldr_off(c, 2, 22, 0);
    bin_str_off(c, 2, 1, 8);
    bin_str_off(c, 1, 22, 0);
    bin_set_label(c, free_done);
    bin_ret(c);

    /* memcpy(x0 dst, x1 src, x2 len) -> dst */
    bin_set_label(c, heap[HEAP_MEMCPY]);
    bin_movz(c, 3, 0, 0);
    size_t memcpy_loop = bin_new_label(c);
    size_t memcpy_done = bin_new_label(c);
    bin_set_label(c, memcpy_loop);
    bin_cmp_reg(c, 3, 2);
    bin_bcond(c, CC_HS, memcpy_done);
    bin_ldrb_reg(c, 4, 1, 3);
    bin_strb_reg(c, 4, 0, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, memcpy_loop);
    bin_set_label(c, memcpy_done);
    bin_ret(c);

    /* memset0(x0 dst, x1 len) -> dst */
    bin_set_label(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 2, 0, 0);
    size_t memset_loop = bin_new_label(c);
    size_t memset_done = bin_new_label(c);
    bin_set_label(c, memset_loop);
    bin_cmp_reg(c, 2, 1);
    bin_bcond(c, CC_HS, memset_done);
    bin_strb_reg(c, 31, 0, 2);
    bin_add_imm(c, 2, 2, 1);
    bin_b(c, memset_loop);
    bin_set_label(c, memset_done);
    bin_ret(c);

    /* grow(x0 old, x1 new size, x2 copy bytes) -> new pointer.
       Counts as one allocation, like the interpreter counting a
       growth. The old block is freed exactly once. */
    bin_set_label(c, heap[HEAP_GROW]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_mov_reg(c, 0, 1);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 31, 16);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 24);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* utf8(x0 codepoint, x1 dst) -> width. Caller validates. */
    bin_set_label(c, heap[HEAP_UTF8]);
    size_t utf8_w1 = bin_new_label(c);
    size_t utf8_w2 = bin_new_label(c);
    size_t utf8_w3 = bin_new_label(c);
    bin_cmp_imm(c, 0, 0x80);
    bin_bcond(c, CC_LO, utf8_w1);
    bin_imm(c, 2, 0x800);
    bin_cmp_reg(c, 0, 2);
    bin_bcond(c, CC_LO, utf8_w2);
    bin_imm(c, 2, 0x10000);
    bin_cmp_reg(c, 0, 2);
    bin_bcond(c, CC_LO, utf8_w3);
    bin_lsr_imm(c, 2, 0, 18);
    bin_movz(c, 3, 0xF0, 0);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 0);
    bin_lsr_imm(c, 2, 0, 12);
    bin_and_mask(c, 2, 2, 6);
    bin_movz(c, 3, 0x80, 0);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 1);
    bin_lsr_imm(c, 2, 0, 6);
    bin_and_mask(c, 2, 2, 6);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 2);
    bin_and_mask(c, 2, 0, 6);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 3);
    bin_movz(c, 0, 4, 0);
    bin_ret(c);
    bin_set_label(c, utf8_w3);
    bin_lsr_imm(c, 2, 0, 12);
    bin_movz(c, 3, 0xE0, 0);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 0);
    bin_lsr_imm(c, 2, 0, 6);
    bin_and_mask(c, 2, 2, 6);
    bin_movz(c, 3, 0x80, 0);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 1);
    bin_and_mask(c, 2, 0, 6);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 2);
    bin_movz(c, 0, 3, 0);
    bin_ret(c);
    bin_set_label(c, utf8_w2);
    bin_lsr_imm(c, 2, 0, 6);
    bin_movz(c, 3, 0xC0, 0);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 0);
    bin_and_mask(c, 2, 0, 6);
    bin_movz(c, 3, 0x80, 0);
    bin_orr_reg(c, 2, 2, 3);
    bin_strb_off(c, 2, 1, 1);
    bin_movz(c, 0, 2, 0);
    bin_ret(c);
    bin_set_label(c, utf8_w1);
    bin_strb_off(c, 0, 1, 0);
    bin_movz(c, 0, 1, 0);
    bin_ret(c);

    /* int_format(x0 value, x1 dst) -> length. Decimal, like the
       interpreter snprintf. INT64_MIN negates to itself, which
       read unsigned is the right magnitude. */
    bin_set_label(c, heap[HEAP_INT_FORMAT]);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 1, 31, 56);
    bin_add_imm(c, 2, 31, 48);
    bin_cmp_imm0(c, 0);
    size_t fmt_pos = bin_new_label(c);
    size_t fmt_digits = bin_new_label(c);
    bin_bcond(c, CC_GE, fmt_pos);
    bin_word(c, 0xCB0003E0u);             /* neg x0, x0 */
    bin_movz(c, 3, 1, 0);
    bin_b(c, fmt_digits);
    bin_set_label(c, fmt_pos);
    bin_movz(c, 3, 0, 0);
    bin_set_label(c, fmt_digits);
    bin_movz(c, 4, 10, 0);
    size_t fmt_loop = bin_new_label(c);
    bin_set_label(c, fmt_loop);
    bin_word(c, 0x9AC00800u | (4u << 16) | (0u << 5) | 5u);
    bin_word(c, 0x9B008000u | (4u << 16) | (0u << 10) |
             (5u << 5) | 6u);            /* msub x6, x5, x4, x0 */
    bin_add_imm(c, 6, 6, 48);
    bin_sub_imm(c, 2, 2, 1);
    bin_strb_off(c, 6, 2, 0);
    bin_mov_reg(c, 0, 5);
    bin_cbnz(c, 0, fmt_loop);
    size_t fmt_copy = bin_new_label(c);
    bin_cbz(c, 3, fmt_copy);
    bin_sub_imm(c, 2, 2, 1);
    bin_movz(c, 6, 45, 0);
    bin_strb_off(c, 6, 2, 0);
    bin_set_label(c, fmt_copy);
    bin_add_imm(c, 4, 31, 48);
    bin_sub_reg(c, 5, 4, 2);              /* length */
    bin_ldr_off(c, 1, 31, 56);
    bin_movz(c, 6, 0, 0);
    size_t fmt_cloop = bin_new_label(c);
    size_t fmt_done = bin_new_label(c);
    bin_set_label(c, fmt_cloop);
    bin_cmp_reg(c, 6, 5);
    bin_bcond(c, CC_HS, fmt_done);
    bin_ldrb_reg(c, 7, 2, 6);
    bin_strb_reg(c, 7, 1, 6);
    bin_add_imm(c, 6, 6, 1);
    bin_b(c, fmt_cloop);
    bin_set_label(c, fmt_done);
    bin_mov_reg(c, 0, 5);
    bin_add_imm(c, 31, 31, 64);
    bin_ret(c);

    /* str_from(x0 src, x1 byte_len, x2 cp_len) -> string object */
    bin_set_label(c, heap[HEAP_STR_FROM]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_add_imm(c, 0, 1, 33);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 8);
    bin_ldr_off(c, 1, 31, 16);
    bin_str_off(c, 1, 0, 16);
    bin_movz(c, 1, T_STRING, 0);
    bin_str_off(c, 1, 0, 24);
    bin_add_imm(c, 0, 0, 32);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 31, 8);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* concat(x0 a, x1 b) -> new string; frees both inputs */
    bin_set_label(c, heap[HEAP_CONCAT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_ldr_off(c, 3, 1, 0);
    bin_add_reg(c, 0, 2, 3);
    bin_add_imm(c, 0, 0, 33);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 1, 0);
    bin_ldr_off(c, 3, 31, 8);
    bin_ldr_off(c, 4, 3, 0);
    bin_add_reg(c, 5, 2, 4);
    bin_str_off(c, 5, 0, 0);
    bin_str_off(c, 5, 0, 8);
    bin_ldr_off(c, 2, 1, 16);
    bin_ldr_off(c, 4, 3, 16);
    bin_add_reg(c, 5, 2, 4);
    bin_str_off(c, 5, 0, 16);
    bin_movz(c, 5, T_STRING, 0);
    bin_str_off(c, 5, 0, 24);
    bin_add_imm(c, 0, 0, 32);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 0);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 0, 0);
    bin_ldr_off(c, 2, 31, 8);
    bin_ldr_off(c, 3, 2, 0);
    bin_sub_reg(c, 1, 1, 3);              /* a byte length */
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 8);
    bin_ldr_off(c, 2, 2, 0);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 8);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 16);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* str_push(x0 string, x1 codepoint) -> new string; frees old */
    bin_set_label(c, heap[HEAP_STR_PUSH]);
    bin_imm(c, 2, 0x10FFFF);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HI, trap_stub[TRAP_BAD_CP]);
    bin_imm(c, 2, 0xD800);
    bin_sub_reg(c, 2, 1, 2);
    bin_cmp_imm(c, 2, 0x7FF);
    bin_bcond(c, CC_LS, trap_stub[TRAP_BAD_CP]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_mov_reg(c, 0, 1);
    bin_add_imm(c, 1, 31, 32);            /* temp utf8 bytes */
    bin_bl(c, heap[HEAP_UTF8]);
    bin_str_off(c, 0, 31, 16);            /* width */
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 1, 0);
    bin_add_reg(c, 0, 2, 0);
    bin_add_imm(c, 0, 0, 33);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 1, 0);
    bin_ldr_off(c, 3, 31, 16);
    bin_add_reg(c, 4, 2, 3);
    bin_str_off(c, 4, 0, 0);
    bin_str_off(c, 4, 0, 8);
    bin_ldr_off(c, 2, 1, 16);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 16);
    bin_movz(c, 2, T_STRING, 0);
    bin_str_off(c, 2, 0, 24);
    bin_add_imm(c, 0, 0, 32);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 0);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 0, 0);
    bin_ldr_off(c, 2, 31, 16);
    bin_sub_reg(c, 1, 1, 2);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 0, 1);
    bin_add_imm(c, 1, 31, 32);
    bin_ldr_off(c, 2, 31, 16);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 24);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* int_str(x0 value) -> string object */
    bin_set_label(c, heap[HEAP_INT_STR]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_add_imm(c, 1, 31, 32);
    bin_bl(c, heap[HEAP_INT_FORMAT]);
    bin_str_off(c, 0, 31, 0);             /* length */
    bin_add_imm(c, 0, 0, 33);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 8);
    bin_ldr_off(c, 1, 31, 0);
    bin_str_off(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 8);
    bin_str_off(c, 1, 0, 16);
    bin_movz(c, 1, T_STRING, 0);
    bin_str_off(c, 1, 0, 24);
    bin_add_imm(c, 0, 0, 32);
    bin_add_imm(c, 1, 31, 32);
    bin_ldr_off(c, 2, 31, 0);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 8);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* builder_new(x0 capacity) -> builder object */
    bin_set_label(c, heap[HEAP_BUILDER_NEW]);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LT, trap_stub[TRAP_BUILDER_CAP]);
    bin_imm(c, 1, 100000000);
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_GT, trap_stub[TRAP_BUILDER_CAP]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 32);
    bin_str_off(c, 0, 31, 0);
    bin_add_imm(c, 0, 0, 33);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_ldr_off(c, 1, 31, 0);
    bin_movz(c, 2, 0, 0);
    bin_str_off(c, 2, 0, 0);
    bin_str_off(c, 1, 0, 8);
    bin_str_off(c, 2, 0, 16);
    bin_movz(c, 2, T_BUILDER, 0);
    bin_str_off(c, 2, 0, 24);
    bin_strb_off(c, 31, 0, 32);
    bin_add_imm(c, 31, 31, 32);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* builder_reserve(x0 builder, x1 extra) -> builder, grown if
       needed. Growth doubles capacity from 16, like the
       interpreter, and counts one allocation only when it grows. */
    bin_set_label(c, heap[HEAP_BUILDER_RESERVE]);
    bin_ldr_off(c, 2, 0, 0);
    bin_add_reg(c, 2, 2, 1);              /* needed */
    bin_ldr_off(c, 3, 0, 8);
    bin_cmp_reg(c, 2, 3);
    size_t reserve_grow = bin_new_label(c);
    bin_bcond(c, CC_HI, reserve_grow);
    bin_ret(c);
    bin_set_label(c, reserve_grow);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 2, 31, 8);             /* needed */
    bin_ldr_off(c, 3, 0, 8);
    size_t reserve_cap = bin_new_label(c);
    bin_cbnz(c, 3, reserve_cap);
    bin_movz(c, 3, 16, 0);
    bin_set_label(c, reserve_cap);
    size_t reserve_loop = bin_new_label(c);
    size_t reserve_done = bin_new_label(c);
    bin_set_label(c, reserve_loop);
    bin_ldr_off(c, 2, 31, 8);
    bin_cmp_reg(c, 3, 2);
    bin_bcond(c, CC_HS, reserve_done);
    bin_lsl_imm(c, 3, 3, 1);
    bin_b(c, reserve_loop);
    bin_set_label(c, reserve_done);
    bin_str_off(c, 3, 31, 16);            /* new cap */
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 3, 33);
    bin_ldr_off(c, 2, 0, 0);
    bin_add_imm(c, 2, 2, 33);
    bin_bl(c, heap[HEAP_GROW]);
    bin_ldr_off(c, 3, 31, 16);
    bin_str_off(c, 3, 0, 8);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* builder_push_str(x0 builder, x1 string) -> builder.
       Both stay owned by the caller; the string is borrowed. */
    bin_set_label(c, heap[HEAP_BUILDER_PUSH_STR]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 0);
    bin_bl(c, heap[HEAP_BUILDER_RESERVE]);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 8);
    bin_ldr_off(c, 2, 2, 0);
    bin_add_imm(c, 2, 2, 1);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_ldr_off(c, 3, 1, 0);
    bin_add_reg(c, 2, 2, 3);
    bin_str_off(c, 2, 0, 0);
    bin_ldr_off(c, 2, 0, 16);
    bin_ldr_off(c, 3, 1, 16);
    bin_add_reg(c, 2, 2, 3);
    bin_str_off(c, 2, 0, 16);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* builder_push_int(x0 builder, x1 value) -> builder */
    bin_set_label(c, heap[HEAP_BUILDER_PUSH_INT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    bin_mov_reg(c, 0, 1);
    bin_add_imm(c, 1, 31, 32);
    bin_bl(c, heap[HEAP_INT_FORMAT]);
    bin_str_off(c, 0, 31, 8);             /* text length */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_bl(c, heap[HEAP_BUILDER_RESERVE]);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 0, 1);
    bin_add_imm(c, 1, 31, 32);
    bin_ldr_off(c, 2, 31, 8);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_add_reg(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 0);
    bin_ldr_off(c, 2, 0, 16);
    bin_add_reg(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 16);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* builder_push_cp(x0 builder, x1 codepoint) -> builder */
    bin_set_label(c, heap[HEAP_BUILDER_PUSH_CP]);
    bin_imm(c, 2, 0x10FFFF);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HI, trap_stub[TRAP_BAD_CP]);
    bin_imm(c, 2, 0xD800);
    bin_sub_reg(c, 2, 1, 2);
    bin_cmp_imm(c, 2, 0x7FF);
    bin_bcond(c, CC_LS, trap_stub[TRAP_BAD_CP]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    bin_mov_reg(c, 0, 1);
    bin_add_imm(c, 1, 31, 32);
    bin_bl(c, heap[HEAP_UTF8]);
    bin_str_off(c, 0, 31, 8);             /* width */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_bl(c, heap[HEAP_BUILDER_RESERVE]);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 0, 1);
    bin_add_imm(c, 1, 31, 32);
    bin_ldr_off(c, 2, 31, 8);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_add_reg(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 0);
    bin_ldr_off(c, 2, 0, 16);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 16);
    bin_ldr_off(c, 1, 0, 0);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* clone(x0 object, x1 kind) -> deep copy. The top copy
       counts one allocation, matching the interpreter. Nested
       record fields and map keys use clone_raw, so a deep clone
       still counts once. clone_soft counts without trapping and
       is only for a new map key. String, builder, and array copy
       capacity is length. Map copy keeps capacity, drops
       tombstones, and deep-copies keys. Record copy walks the
       shape metadata and deep-copies owned fields. */
    bin_set_label(c, heap[HEAP_CLONE]);
    bin_movz(c, 2, 0, 0);
    size_t clone_body = bin_new_label(c);
    bin_b(c, clone_body);
    bin_set_label(c, heap[HEAP_CLONE_RAW]);
    bin_movz(c, 2, 1, 0);
    bin_b(c, clone_body);
    bin_set_label(c, heap[HEAP_CLONE_SOFT]);
    bin_movz(c, 2, 2, 0);
    bin_set_label(c, clone_body);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);             /* source */
    bin_str_off(c, 2, 31, 24);            /* allocation mode */
    bin_ldr_off(c, 3, 0, 24);             /* kind */
    bin_cmp_imm(c, 3, T_MAP);
    size_t clone_not_map = bin_new_label(c);
    bin_bcond(c, CC_NE, clone_not_map);
    bin_ldr_off(c, 2, 0, 8);              /* map capacity */
    bin_lsl_imm(c, 2, 2, 4);
    bin_add_imm(c, 2, 2, 32);
    size_t clone_have_size = bin_new_label(c);
    bin_b(c, clone_have_size);
    bin_set_label(c, clone_not_map);
    bin_ldr_off(c, 2, 0, 0);              /* len */
    bin_cmp_imm(c, 3, T_ARRAY);
    size_t clone_slots = bin_new_label(c);
    bin_bcond(c, CC_EQ, clone_slots);
    bin_cmp_imm(c, 3, T_FARRAY);
    bin_bcond(c, CC_EQ, clone_slots);
    bin_cmp_imm(c, 3, RECORD_TYPE_BASE);
    bin_bcond(c, CC_HS, clone_slots);
    bin_cmp_imm(c, 3, T_FRAMEBUFFER);
    size_t clone_fb = bin_new_label(c);
    bin_bcond(c, CC_EQ, clone_fb);
    bin_add_imm(c, 2, 2, 33);             /* text plus terminator */
    bin_b(c, clone_have_size);
    bin_set_label(c, clone_fb);
    bin_movz(c, 4, 3, 0);
    bin_mul_reg(c, 2, 2, 4);
    bin_add_imm(c, 2, 2, 32);
    bin_b(c, clone_have_size);
    bin_set_label(c, clone_slots);
    bin_lsl_imm(c, 2, 2, 3);
    bin_add_imm(c, 2, 2, 32);
    bin_set_label(c, clone_have_size);
    bin_str_off(c, 2, 31, 8);             /* size */
    bin_mov_reg(c, 0, 2);
    bin_ldr_off(c, 2, 31, 24);
    bin_cmp_imm(c, 2, 1);
    size_t clone_alloc_raw = bin_new_label(c);
    size_t clone_alloc_soft = bin_new_label(c);
    size_t clone_allocated = bin_new_label(c);
    bin_bcond(c, CC_EQ, clone_alloc_raw);
    bin_cmp_imm(c, 2, 2);
    bin_bcond(c, CC_EQ, clone_alloc_soft);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_b(c, clone_allocated);
    bin_set_label(c, clone_alloc_raw);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_b(c, clone_allocated);
    bin_set_label(c, clone_alloc_soft);
    bin_bl(c, heap[HEAP_ALLOC_SOFT]);
    bin_set_label(c, clone_allocated);
    bin_str_off(c, 0, 31, 16);            /* destination */
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 31, 8);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 3, 0, 24);             /* kind */
    bin_cmp_imm(c, 3, T_MAP);
    size_t clone_map = bin_new_label(c);
    bin_bcond(c, CC_EQ, clone_map);
    bin_cmp_imm(c, 3, RECORD_TYPE_BASE);
    size_t clone_record = bin_new_label(c);
    bin_bcond(c, CC_HS, clone_record);
    size_t clone_done = bin_new_label(c);
    bin_cmp_imm(c, 3, T_FRAMEBUFFER);
    bin_bcond(c, CC_EQ, clone_done);      /* width stays in cap */
    bin_ldr_off(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 8);              /* cap = len */
    bin_b(c, clone_done);
    bin_set_label(c, clone_map);
    bin_ldr_off(c, 1, 0, 0);              /* live count */
    bin_str_off(c, 1, 0, 16);             /* used = count */
    bin_movz(c, 1, 0, 0);
    bin_str_off(c, 1, 31, 32);            /* index */
    size_t clone_map_loop = bin_new_label(c);
    bin_set_label(c, clone_map_loop);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 32);
    bin_ldr_off(c, 2, 0, 8);              /* capacity */
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, clone_done);
    bin_lsl_imm(c, 2, 1, 4);
    bin_add_imm(c, 2, 2, 32);
    bin_add_reg(c, 2, 0, 2);              /* entry */
    bin_str_off(c, 2, 31, 40);
    bin_ldr_off(c, 3, 2, 0);              /* key */
    bin_cmp_imm(c, 3, 1);
    size_t clone_map_live = bin_new_label(c);
    bin_bcond(c, CC_HI, clone_map_live);
    bin_str_off(c, 31, 2, 0);             /* tombstone to empty */
    size_t clone_map_next = bin_new_label(c);
    bin_b(c, clone_map_next);
    bin_set_label(c, clone_map_live);
    bin_mov_reg(c, 0, 3);
    bin_movz(c, 1, T_STRING, 0);
    bin_bl(c, heap[HEAP_CLONE_RAW]);
    bin_ldr_off(c, 2, 31, 40);
    bin_str_off(c, 0, 2, 0);
    bin_set_label(c, clone_map_next);
    bin_ldr_off(c, 1, 31, 32);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 32);
    bin_b(c, clone_map_loop);
    bin_set_label(c, clone_record);
    bin_sub_imm(c, 3, 3, RECORD_TYPE_BASE);
    bin_lsl_imm(c, 4, 3, 6);
    bin_lsl_imm(c, 3, 3, 3);
    bin_add_reg(c, 3, 4, 3);              /* shape index * 72 */
    bin_adr_data(c, 4, shape_meta_label);
    bin_add_reg(c, 4, 4, 3);
    bin_str_off(c, 4, 31, 40);            /* metadata */
    bin_movz(c, 1, 0, 0);
    bin_str_off(c, 1, 31, 32);            /* field index */
    size_t clone_record_loop = bin_new_label(c);
    bin_set_label(c, clone_record_loop);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 32);
    bin_ldr_off(c, 2, 0, 0);              /* field count */
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, clone_done);
    bin_ldr_off(c, 4, 31, 40);
    bin_add_imm(c, 4, 4, 1);
    bin_ldrb_reg(c, 3, 4, 1);             /* field type */
    bin_str_off(c, 3, 31, 48);
    bin_cmp_imm(c, 3, T_STRING);
    size_t clone_field_owned = bin_new_label(c);
    size_t clone_field_next = bin_new_label(c);
    bin_bcond(c, CC_EQ, clone_field_owned);
    bin_cmp_imm(c, 3, T_ARRAY);
    bin_bcond(c, CC_EQ, clone_field_owned);
    bin_cmp_imm(c, 3, T_BUILDER);
    bin_bcond(c, CC_EQ, clone_field_owned);
    bin_cmp_imm(c, 3, T_MAP);
    bin_bcond(c, CC_EQ, clone_field_owned);
    bin_cmp_imm(c, 3, T_FARRAY);
    bin_bcond(c, CC_EQ, clone_field_owned);
    bin_cmp_imm(c, 3, T_FRAMEBUFFER);
    bin_bcond(c, CC_EQ, clone_field_owned);
    bin_cmp_imm(c, 3, RECORD_TYPE_BASE);
    bin_bcond(c, CC_LO, clone_field_next);
    bin_set_label(c, clone_field_owned);
    bin_ldr_off(c, 0, 31, 16);
    bin_lsl_imm(c, 2, 1, 3);
    bin_add_imm(c, 2, 2, 32);
    bin_add_reg(c, 2, 0, 2);              /* field slot */
    bin_str_off(c, 2, 31, 56);
    bin_ldr_off(c, 0, 2, 0);
    bin_ldr_off(c, 1, 31, 48);
    bin_bl(c, heap[HEAP_CLONE_RAW]);
    bin_ldr_off(c, 2, 31, 56);
    bin_str_off(c, 0, 2, 0);
    bin_set_label(c, clone_field_next);
    bin_ldr_off(c, 1, 31, 32);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 32);
    bin_b(c, clone_record_loop);
    bin_set_label(c, clone_done);
    bin_ldr_off(c, 0, 31, 16);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* array_new(x0 length, x1 kind) -> zeroed array object */
    bin_set_label(c, heap[HEAP_ARRAY_NEW]);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LT, trap_stub[TRAP_ARRAY_LEN]);
    bin_imm(c, 2, MAX_ARRAY_LEN);
    bin_cmp_reg(c, 0, 2);
    bin_bcond(c, CC_GT, trap_stub[TRAP_ARRAY_LEN]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_lsl_imm(c, 0, 0, 3);
    bin_add_imm(c, 0, 0, 32);
    bin_str_off(c, 0, 31, 16);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 16);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 0);
    bin_str_off(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 8);
    bin_movz(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 16);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 24);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* array_push(x0 array, x1 value bits) -> array. Growth
       doubles capacity from 8 and counts one allocation, like
       the interpreter. Works for int and float arrays. */
    bin_set_label(c, heap[HEAP_ARRAY_PUSH]);
    bin_ldr_off(c, 2, 0, 0);
    bin_ldr_off(c, 3, 0, 8);
    bin_cmp_reg(c, 2, 3);
    size_t push_grow = bin_new_label(c);
    size_t push_store = bin_new_label(c);
    bin_bcond(c, CC_HS, push_grow);
    bin_set_label(c, push_store);
    bin_lsl_imm(c, 4, 2, 3);
    bin_add_imm(c, 5, 0, 32);
    bin_add_reg(c, 5, 5, 4);
    bin_str_off(c, 1, 5, 0);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 0);
    bin_ret(c);
    bin_set_label(c, push_grow);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 0, 8);
    size_t push_cap = bin_new_label(c);
    bin_cbnz(c, 3, push_cap);
    bin_movz(c, 3, 8, 0);
    size_t push_have_cap = bin_new_label(c);
    bin_set_label(c, push_cap);
    bin_lsl_imm(c, 3, 3, 1);
    bin_set_label(c, push_have_cap);
    bin_str_off(c, 3, 31, 16);
    bin_lsl_imm(c, 1, 3, 3);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 0, 0);
    bin_lsl_imm(c, 2, 2, 3);
    bin_add_imm(c, 2, 2, 32);
    bin_bl(c, heap[HEAP_GROW]);
    bin_ldr_off(c, 3, 31, 16);
    bin_str_off(c, 3, 0, 8);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_lsl_imm(c, 4, 2, 3);
    bin_add_imm(c, 5, 0, 32);
    bin_add_reg(c, 5, 5, 4);
    bin_str_off(c, 1, 5, 0);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 0);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* array_sort(x0 array): insertion sort, ascending, in place.
       Same result as the interpreter sort; slower on large
       arrays, which the docs state plainly. */
    bin_set_label(c, heap[HEAP_ARRAY_SORT]);
    bin_ldr_off(c, 1, 0, 0);              /* len */
    bin_add_imm(c, 2, 0, 32);             /* data */
    bin_movz(c, 3, 1, 0);                 /* i */
    size_t sort_outer = bin_new_label(c);
    size_t sort_done = bin_new_label(c);
    size_t sort_inner = bin_new_label(c);
    size_t sort_place = bin_new_label(c);
    bin_set_label(c, sort_outer);
    bin_cmp_reg(c, 3, 1);
    bin_bcond(c, CC_HS, sort_done);
    bin_lsl_imm(c, 4, 3, 3);
    bin_add_reg(c, 4, 2, 4);
    bin_ldr_off(c, 5, 4, 0);              /* key */
    bin_sub_imm(c, 6, 3, 1);              /* j */
    bin_set_label(c, sort_inner);
    bin_cmp_imm0(c, 6);
    bin_bcond(c, CC_LT, sort_place);
    bin_lsl_imm(c, 4, 6, 3);
    bin_add_reg(c, 4, 2, 4);
    bin_ldr_off(c, 7, 4, 0);              /* data[j] */
    bin_cmp_reg(c, 7, 5);
    bin_bcond(c, CC_LE, sort_place);
    bin_str_off(c, 7, 4, 8);
    bin_sub_imm(c, 6, 6, 1);
    bin_b(c, sort_inner);
    bin_set_label(c, sort_place);
    bin_add_imm(c, 6, 6, 1);
    bin_lsl_imm(c, 4, 6, 3);
    bin_add_reg(c, 4, 2, 4);
    bin_str_off(c, 5, 4, 0);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, sort_outer);
    bin_set_label(c, sort_done);
    bin_ret(c);

    /* string_get(x0 string, x1 index) -> codepoint */
    bin_set_label(c, heap[HEAP_STRING_GET]);
    bin_ldr_off(c, 2, 0, 16);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, trap_stub[TRAP_STRING_INDEX]);
    bin_add_imm(c, 2, 0, 32);             /* bytes */
    bin_movz(c, 3, 0, 0);                 /* byte position */
    bin_movz(c, 4, 0, 0);                 /* seen codepoints */
    size_t sget_loop = bin_new_label(c);
    bin_set_label(c, sget_loop);
    bin_ldrb_reg(c, 5, 2, 3);             /* lead byte */
    bin_cmp_imm(c, 5, 0x80);
    size_t sget_w1 = bin_new_label(c);
    size_t sget_w2 = bin_new_label(c);
    size_t sget_w3 = bin_new_label(c);
    size_t sget_have = bin_new_label(c);
    bin_bcond(c, CC_LO, sget_w1);
    bin_cmp_imm(c, 5, 0xE0);
    bin_bcond(c, CC_LO, sget_w2);
    bin_cmp_imm(c, 5, 0xF0);
    bin_bcond(c, CC_LO, sget_w3);
    bin_movz(c, 6, 4, 0);
    bin_and_mask(c, 7, 5, 3);
    bin_b(c, sget_have);
    bin_set_label(c, sget_w3);
    bin_movz(c, 6, 3, 0);
    bin_and_mask(c, 7, 5, 4);
    bin_b(c, sget_have);
    bin_set_label(c, sget_w2);
    bin_movz(c, 6, 2, 0);
    bin_and_mask(c, 7, 5, 5);
    bin_b(c, sget_have);
    bin_set_label(c, sget_w1);
    bin_movz(c, 6, 1, 0);
    bin_mov_reg(c, 7, 5);
    bin_set_label(c, sget_have);
    bin_cmp_reg(c, 4, 1);
    size_t sget_next = bin_new_label(c);
    bin_bcond(c, CC_NE, sget_next);
    bin_movz(c, 8, 1, 0);                 /* fold continuation */
    size_t sget_fold = bin_new_label(c);
    size_t sget_ret = bin_new_label(c);
    bin_set_label(c, sget_fold);
    bin_cmp_reg(c, 8, 6);
    bin_bcond(c, CC_HS, sget_ret);
    bin_add_reg(c, 9, 3, 8);
    bin_ldrb_reg(c, 10, 2, 9);
    bin_and_mask(c, 10, 10, 6);
    bin_lsl_imm(c, 7, 7, 6);
    bin_orr_reg(c, 7, 7, 10);
    bin_add_imm(c, 8, 8, 1);
    bin_b(c, sget_fold);
    bin_set_label(c, sget_ret);
    bin_mov_reg(c, 0, 7);
    bin_ret(c);
    bin_set_label(c, sget_next);
    bin_add_reg(c, 3, 3, 6);
    bin_add_imm(c, 4, 4, 1);
    bin_b(c, sget_loop);

    /* str_eq(x0 a, x1 b) -> 0 or 1. Frees neither. */
    bin_set_label(c, heap[HEAP_STR_EQ]);
    bin_ldr_off(c, 2, 0, 0);
    bin_ldr_off(c, 3, 1, 0);
    bin_cmp_reg(c, 2, 3);
    size_t seq_no = bin_new_label(c);
    size_t seq_loop = bin_new_label(c);
    size_t seq_yes = bin_new_label(c);
    bin_bcond(c, CC_NE, seq_no);
    bin_add_imm(c, 0, 0, 32);
    bin_add_imm(c, 1, 1, 32);
    bin_movz(c, 4, 0, 0);
    bin_set_label(c, seq_loop);
    bin_cmp_reg(c, 4, 2);
    bin_bcond(c, CC_HS, seq_yes);
    bin_ldrb_reg(c, 5, 0, 4);
    bin_ldrb_reg(c, 6, 1, 4);
    bin_cmp_reg(c, 5, 6);
    bin_bcond(c, CC_NE, seq_no);
    bin_add_imm(c, 4, 4, 1);
    bin_b(c, seq_loop);
    bin_set_label(c, seq_yes);
    bin_movz(c, 0, 1, 0);
    bin_ret(c);
    bin_set_label(c, seq_no);
    bin_movz(c, 0, 0, 0);
    bin_ret(c);

    /* drop(x0 object): free an owned value exactly once, walking
       record fields and map keys through any nesting. Null is a
       no-op for a moved-from local. */
    bin_set_label(c, heap[HEAP_DROP]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    size_t drop_done = bin_new_label(c);
    bin_cbz(c, 0, drop_done);
    bin_ldr_off(c, 1, 0, 24);             /* kind */
    if (uses_files) {
        bin_cmp_imm(c, 1, T_FILE);
        size_t drop_file = bin_new_label(c);
        bin_bcond(c, CC_EQ, drop_file);
        size_t drop_not_file = bin_new_label(c);
        bin_b(c, drop_not_file);
        bin_set_label(c, drop_file);
        bin_bl(c, io[IO_DROP_FILE]);
        bin_b(c, drop_done);
        bin_set_label(c, drop_not_file);
    }
    if (uses_window) {
        /* A window closes exactly once on drop, like a file,
           including nested inside a record. */
        bin_cmp_imm(c, 1, T_WINDOW);
        size_t drop_window = bin_new_label(c);
        bin_bcond(c, CC_EQ, drop_window);
        size_t drop_not_window = bin_new_label(c);
        bin_b(c, drop_not_window);
        bin_set_label(c, drop_window);
        bin_bl(c, win[WIN_DROP]);
        bin_b(c, drop_done);
        bin_set_label(c, drop_not_window);
        bin_ldr_off(c, 0, 31, 0);
        bin_ldr_off(c, 1, 0, 24);         /* kind again */
    }
    bin_cmp_imm(c, 1, T_MAP);
    size_t drop_map = bin_new_label(c);
    bin_bcond(c, CC_EQ, drop_map);
    bin_cmp_imm(c, 1, RECORD_TYPE_BASE);
    size_t drop_record = bin_new_label(c);
    bin_bcond(c, CC_HS, drop_record);
    size_t drop_free = bin_new_label(c);
    bin_b(c, drop_free);
    bin_set_label(c, drop_map);
    bin_movz(c, 1, 0, 0);
    bin_str_off(c, 1, 31, 8);             /* index */
    size_t drop_map_loop = bin_new_label(c);
    bin_set_label(c, drop_map_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 8);              /* capacity */
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, drop_free);
    bin_lsl_imm(c, 2, 1, 4);
    bin_add_imm(c, 2, 2, 32);
    bin_add_reg(c, 2, 0, 2);
    bin_ldr_off(c, 3, 2, 0);              /* key */
    bin_cmp_imm(c, 3, 1);
    size_t drop_map_next = bin_new_label(c);
    bin_bcond(c, CC_LS, drop_map_next);
    bin_mov_reg(c, 0, 3);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, drop_map_next);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 8);
    bin_b(c, drop_map_loop);
    bin_set_label(c, drop_record);
    bin_sub_imm(c, 1, 1, RECORD_TYPE_BASE);
    bin_lsl_imm(c, 2, 1, 6);
    bin_lsl_imm(c, 1, 1, 3);
    bin_add_reg(c, 1, 2, 1);              /* shape index * 72 */
    bin_adr_data(c, 2, shape_meta_label);
    bin_add_reg(c, 2, 2, 1);
    bin_str_off(c, 2, 31, 16);            /* metadata */
    bin_movz(c, 1, 0, 0);
    bin_str_off(c, 1, 31, 8);             /* field index */
    size_t drop_record_loop = bin_new_label(c);
    bin_set_label(c, drop_record_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);              /* field count */
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, drop_free);
    bin_ldr_off(c, 4, 31, 16);
    bin_add_imm(c, 4, 4, 1);
    bin_ldrb_reg(c, 3, 4, 1);             /* field type */
    bin_cmp_imm(c, 3, T_STRING);
    size_t drop_field_owned = bin_new_label(c);
    size_t drop_field_next = bin_new_label(c);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_ARRAY);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_BUILDER);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_FILE);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_MAP);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_FARRAY);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_FRAMEBUFFER);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, T_WINDOW);
    bin_bcond(c, CC_EQ, drop_field_owned);
    bin_cmp_imm(c, 3, RECORD_TYPE_BASE);
    bin_bcond(c, CC_LO, drop_field_next);
    bin_set_label(c, drop_field_owned);
    bin_ldr_off(c, 0, 31, 0);
    bin_lsl_imm(c, 2, 1, 3);
    bin_add_imm(c, 2, 2, 32);
    bin_add_reg(c, 2, 0, 2);
    bin_ldr_off(c, 0, 2, 0);              /* field value */
    bin_bl(c, heap[HEAP_DROP]);
    bin_set_label(c, drop_field_next);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 8);
    bin_b(c, drop_record_loop);
    bin_set_label(c, drop_free);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, drop_done);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* map_new(x0 capacity hint) -> map. Internal capacity is a
       power of two, at least 16, at least twice the hint. */
    bin_set_label(c, heap[HEAP_MAP_NEW]);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LT, trap_stub[TRAP_MAP_CAP]);
    bin_imm(c, 1, 100000000ULL);
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_GT, trap_stub[TRAP_MAP_CAP]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_lsl_imm(c, 1, 0, 1);              /* hint * 2 */
    bin_movz(c, 2, 16, 0);                /* capacity */
    size_t map_new_cap = bin_new_label(c);
    size_t map_new_alloc = bin_new_label(c);
    bin_set_label(c, map_new_cap);
    bin_cmp_reg(c, 2, 1);
    bin_bcond(c, CC_HS, map_new_alloc);
    bin_lsl_imm(c, 2, 2, 1);
    bin_b(c, map_new_cap);
    bin_set_label(c, map_new_alloc);
    bin_str_off(c, 2, 31, 0);
    bin_lsl_imm(c, 0, 2, 4);
    bin_add_imm(c, 0, 0, 32);
    bin_str_off(c, 0, 31, 8);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 8);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 16);
    bin_str_off(c, 31, 0, 0);             /* count */
    bin_ldr_off(c, 1, 31, 0);
    bin_str_off(c, 1, 0, 8);              /* capacity */
    bin_str_off(c, 31, 0, 16);            /* used */
    bin_movz(c, 1, T_MAP, 0);
    bin_str_off(c, 1, 0, 24);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* map_hash(x0 key string) -> keyed hash. Same byte loop and
       finalizer as the interpreter, with the operating system
       seed from allocator state. */
    bin_set_label(c, heap[HEAP_MAP_HASH]);
    bin_ldr_off(c, 1, 0, 0);              /* byte length */
    bin_add_imm(c, 2, 0, 32);             /* bytes */
    bin_imm(c, 0, 1469598103934665603ULL);
    bin_ldr_off(c, 3, 22, 32);            /* seed */
    bin_eor_reg(c, 0, 0, 3);
    bin_movz(c, 3, 0, 0);                 /* index */
    bin_imm(c, 4, 1099511628211ULL);
    size_t hash_loop = bin_new_label(c);
    size_t hash_final = bin_new_label(c);
    bin_set_label(c, hash_loop);
    bin_cmp_reg(c, 3, 1);
    bin_bcond(c, CC_HS, hash_final);
    bin_ldrb_reg(c, 5, 2, 3);
    bin_eor_reg(c, 0, 0, 5);
    bin_mul_reg(c, 0, 0, 4);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, hash_loop);
    bin_set_label(c, hash_final);
    bin_lsr_imm(c, 1, 0, 33);
    bin_eor_reg(c, 0, 0, 1);
    bin_imm(c, 1, 0xff51afd7ed558ccdULL);
    bin_mul_reg(c, 0, 0, 1);
    bin_lsr_imm(c, 1, 0, 33);
    bin_eor_reg(c, 0, 0, 1);
    bin_imm(c, 1, 0xc4ceb9fe1a85ec53ULL);
    bin_mul_reg(c, 0, 0, 1);
    bin_lsr_imm(c, 1, 0, 33);
    bin_eor_reg(c, 0, 0, 1);
    bin_ret(c);

    /* map_slot(x0 map, x1 key) -> x0 slot, x1 found. Linear
       probing, first tombstone is reused for an absent key. */
    bin_set_label(c, heap[HEAP_MAP_SLOT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 8);
    bin_sub_imm(c, 2, 2, 1);              /* mask */
    bin_str_off(c, 2, 31, 16);
    bin_mov_reg(c, 0, 1);
    bin_bl(c, heap[HEAP_MAP_HASH]);
    bin_ldr_off(c, 2, 31, 16);
    bin_and_reg(c, 0, 0, 2);
    bin_str_off(c, 0, 31, 24);            /* index */
    bin_imm(c, 0, UINT64_MAX);
    bin_str_off(c, 0, 31, 32);            /* reusable */
    size_t slot_loop = bin_new_label(c);
    size_t slot_absent = bin_new_label(c);
    size_t slot_done = bin_new_label(c);
    bin_set_label(c, slot_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 24);
    bin_lsl_imm(c, 2, 1, 4);
    bin_add_imm(c, 2, 2, 32);
    bin_add_reg(c, 2, 0, 2);              /* entry */
    bin_str_off(c, 2, 31, 40);
    bin_ldr_off(c, 3, 2, 0);              /* entry key */
    bin_cbz(c, 3, slot_absent);
    bin_cmp_imm(c, 3, 1);
    size_t slot_live = bin_new_label(c);
    bin_bcond(c, CC_NE, slot_live);
    bin_ldr_off(c, 4, 31, 32);
    bin_cmp_imm0(c, 4);
    size_t slot_next = bin_new_label(c);
    bin_bcond(c, CC_GE, slot_next);
    bin_str_off(c, 1, 31, 32);
    bin_b(c, slot_next);
    bin_set_label(c, slot_live);
    bin_mov_reg(c, 0, 3);
    bin_ldr_off(c, 1, 31, 8);
    bin_bl(c, heap[HEAP_STR_EQ]);
    bin_cbz(c, 0, slot_next);
    bin_ldr_off(c, 0, 31, 24);
    bin_movz(c, 1, 1, 0);
    bin_b(c, slot_done);
    bin_set_label(c, slot_next);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_imm(c, 1, 1, 1);
    bin_ldr_off(c, 2, 31, 16);
    bin_and_reg(c, 1, 1, 2);
    bin_str_off(c, 1, 31, 24);
    bin_b(c, slot_loop);
    bin_set_label(c, slot_absent);
    bin_ldr_off(c, 0, 31, 32);            /* reusable */
    bin_cmp_imm0(c, 0);
    size_t slot_absent_done = bin_new_label(c);
    bin_bcond(c, CC_GE, slot_absent_done);
    bin_ldr_off(c, 0, 31, 24);
    bin_set_label(c, slot_absent_done);
    bin_movz(c, 1, 0, 0);
    bin_set_label(c, slot_done);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* map_grow(x0 old) -> new map with twice the capacity.
       Live keys move without copying, tombstones vanish. */
    bin_set_label(c, heap[HEAP_MAP_GROW]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, 8);
    bin_lsl_imm(c, 1, 1, 1);              /* new capacity */
    bin_str_off(c, 1, 31, 24);
    bin_lsl_imm(c, 0, 1, 4);
    bin_add_imm(c, 0, 0, 32);
    bin_str_off(c, 0, 31, 32);
    bin_bl(c, heap[HEAP_ALLOC_SOFT]);
    bin_str_off(c, 0, 31, 8);             /* new map */
    bin_ldr_off(c, 1, 31, 32);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 8);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 1, 0);              /* count */
    bin_str_off(c, 2, 0, 0);
    bin_str_off(c, 2, 0, 16);             /* used = count */
    bin_ldr_off(c, 2, 31, 24);
    bin_str_off(c, 2, 0, 8);
    bin_movz(c, 2, T_MAP, 0);
    bin_str_off(c, 2, 0, 24);
    bin_movz(c, 1, 0, 0);
    bin_str_off(c, 1, 31, 16);            /* index */
    size_t grow_loop = bin_new_label(c);
    bin_set_label(c, grow_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 0, 8);              /* old capacity */
    bin_cmp_reg(c, 1, 2);
    size_t grow_done = bin_new_label(c);
    bin_bcond(c, CC_HS, grow_done);
    bin_lsl_imm(c, 2, 1, 4);
    bin_add_imm(c, 2, 2, 32);
    bin_add_reg(c, 2, 0, 2);              /* old entry */
    bin_ldr_off(c, 3, 2, 0);              /* key */
    bin_cmp_imm(c, 3, 1);
    size_t grow_next = bin_new_label(c);
    bin_bcond(c, CC_LS, grow_next);
    bin_str_off(c, 3, 31, 40);
    bin_ldr_off(c, 4, 2, 8);
    bin_str_off(c, 4, 31, 48);            /* value */
    bin_ldr_off(c, 0, 31, 8);
    bin_mov_reg(c, 1, 3);
    bin_bl(c, heap[HEAP_MAP_SLOT]);
    bin_ldr_off(c, 2, 31, 8);
    bin_lsl_imm(c, 0, 0, 4);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 2, 0);              /* new entry */
    bin_ldr_off(c, 3, 31, 40);
    bin_str_off(c, 3, 0, 0);
    bin_ldr_off(c, 4, 31, 48);
    bin_str_off(c, 4, 0, 8);
    bin_set_label(c, grow_next);
    bin_ldr_off(c, 1, 31, 16);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 16);
    bin_b(c, grow_loop);
    bin_set_label(c, grow_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 8);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* map_put(x0 map, x1 key, x2 value) -> x0 found, x1 map.
       Growth happens before lookup at 70 percent used, even for
       a replacement, matching the interpreter order. */
    bin_set_label(c, heap[HEAP_MAP_PUT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_ldr_off(c, 3, 0, 16);             /* used */
    bin_add_imm(c, 3, 3, 1);
    bin_lsl_imm(c, 4, 3, 3);
    bin_lsl_imm(c, 5, 3, 1);
    bin_add_reg(c, 3, 4, 5);              /* (used + 1) * 10 */
    bin_ldr_off(c, 4, 0, 8);              /* capacity */
    bin_lsl_imm(c, 5, 4, 3);
    bin_sub_reg(c, 4, 5, 4);              /* capacity * 7 */
    bin_cmp_reg(c, 3, 4);
    size_t put_slot = bin_new_label(c);
    bin_bcond(c, CC_LO, put_slot);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_MAP_GROW]);
    bin_str_off(c, 0, 31, 0);
    bin_set_label(c, put_slot);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_bl(c, heap[HEAP_MAP_SLOT]);
    bin_str_off(c, 0, 31, 24);            /* slot */
    bin_str_off(c, 1, 31, 32);            /* found */
    bin_ldr_off(c, 2, 31, 0);
    bin_lsl_imm(c, 0, 0, 4);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 2, 0);              /* entry */
    bin_str_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 32);
    size_t put_replace = bin_new_label(c);
    size_t put_key = bin_new_label(c);
    bin_cbnz(c, 1, put_replace);
    bin_ldr_off(c, 3, 0, 0);              /* old key marker */
    bin_cbnz(c, 3, put_key);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 3, 2, 16);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 2, 16);             /* used */
    bin_set_label(c, put_key);
    bin_ldr_off(c, 0, 31, 8);
    bin_movz(c, 1, T_STRING, 0);
    bin_bl(c, heap[HEAP_CLONE_SOFT]);
    bin_ldr_off(c, 2, 31, 40);
    bin_str_off(c, 0, 2, 0);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 3, 2, 0);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 2, 0);              /* count */
    size_t put_store = bin_new_label(c);
    bin_b(c, put_store);
    bin_set_label(c, put_replace);
    bin_set_label(c, put_store);
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 2, 31, 16);
    bin_str_off(c, 2, 0, 8);
    bin_ldr_off(c, 0, 31, 32);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* map_get(x0 map, x1 key) -> x0 value, x1 found */
    bin_set_label(c, heap[HEAP_MAP_GET]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_MAP_SLOT]);
    bin_str_off(c, 1, 31, 8);             /* found */
    size_t map_get_absent = bin_new_label(c);
    bin_cbz(c, 1, map_get_absent);
    bin_ldr_off(c, 2, 31, 0);
    bin_lsl_imm(c, 0, 0, 4);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 2, 0);
    bin_ldr_off(c, 0, 0, 8);
    size_t map_get_done = bin_new_label(c);
    bin_b(c, map_get_done);
    bin_set_label(c, map_get_absent);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, map_get_done);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* map_remove(x0 map, x1 key) -> found. The key is freed and
       the slot becomes a tombstone. */
    bin_set_label(c, heap[HEAP_MAP_REMOVE]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_MAP_SLOT]);
    bin_str_off(c, 1, 31, 8);             /* found */
    size_t map_remove_done = bin_new_label(c);
    bin_cbz(c, 1, map_remove_done);
    bin_ldr_off(c, 2, 31, 0);
    bin_lsl_imm(c, 0, 0, 4);
    bin_add_imm(c, 0, 0, 32);
    bin_add_reg(c, 0, 2, 0);              /* entry */
    bin_str_off(c, 0, 31, 16);
    bin_ldr_off(c, 0, 0, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 16);
    bin_movz(c, 2, 1, 0);
    bin_str_off(c, 2, 0, 0);              /* tombstone */
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 3, 2, 0);
    bin_sub_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 2, 0);              /* count */
    bin_set_label(c, map_remove_done);
    bin_ldr_off(c, 0, 31, 8);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);
}


/* ------------------------------------------------------------------ */
/* Native input, files, clock, and random (iteration 16), written   */
/* in emitted instructions like the heap runtime. Helpers take      */
/* arguments in x0-x1, return in x0 with a second result in x1,     */
/* clobber x0-x15, and preserve x19-x22 and x29.                    */
/*                                                                    */
/* Confinement design: a native binary has no runner and no grant,  */
/* so file access is confined to the current directory subtree,     */
/* always. The walk is component by component with openat and       */
/* O_NOFOLLOW on every component, directories included, so a        */
/* symlink anywhere in the path is refused, even one pointing       */
/* inside the tree. That is stricter than the interpreter, which    */
/* allows a symlink whose target resolves inside its allow-dir,     */
/* and it removes the interpreter check-then-open race: the         */
/* directory file descriptor pins each step. Absolute paths,        */
/* parent components, embedded NULs, empty paths, and a trailing    */
/* slash are refused. Hard links inside the tree still reach the    */
/* linked file, exactly as under the interpreter.                   */
/*                                                                    */
/* A reader is [handle][buffer][pos][len] with an 8192 byte         */
/* buffer. The stdin reader lives in the allocator state page at    */
/* offset 128. A file object is a heap object: header               */
/* [handle][mode][0][kind], then its reader, then the buffer.       */
/* A failed open still returns a linear file object with handle     */
/* -1, which must be closed exactly once, like the interpreter.     */
/* ------------------------------------------------------------------ */

/* Branch to fail when the syscall just made reported an error.
   Linux returns a negative errno in x0. macOS sets the carry
   flag and returns a positive errno in x0. */
static void bin_syscall_fail(BinCode *c, bool macos, size_t fail) {
    if (macos) {
        bin_bcond(c, CC_HS, fail);
    } else {
        bin_cmp_imm0(c, 0);
        bin_bcond(c, CC_LT, fail);
    }
}
/* Branch to retry when the syscall was interrupted. Linux x0 is
   -4. macOS sets carry with x0 equal to 4. Preserves x0. */
static void bin_syscall_eintr(BinCode *c, bool macos, size_t retry) {
    if (macos) {
        size_t done = bin_new_label(c);
        bin_bcond(c, CC_LO, done);
        bin_cmp_imm(c, 0, 4);
        bin_bcond(c, CC_EQ, retry);
        bin_set_label(c, done);
    } else {
        bin_add_imm(c, 9, 0, 4);
        bin_cbz(c, 9, retry);
    }
}

static void bin_emit_io(BinCode *c, bool macos,
                        const size_t *trap_stub, const size_t *heap,
                        size_t *io) {
    /* str_from(x0 src, x1 byte_len, x2 cp_len, x3 mode) -> string.
       Mode 0 counts soft, like the interpreter counting a read
       line without checking the budget. Mode 1 is raw, for the
       temporary string READ_INT parses and frees. */
    bin_set_label(c, io[IO_STR_FROM]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_str_off(c, 3, 31, 24);
    bin_add_imm(c, 0, 1, 33);
    bin_ldr_off(c, 3, 31, 24);
    size_t sf_raw = bin_new_label(c);
    size_t sf_done = bin_new_label(c);
    bin_cbnz(c, 3, sf_raw);
    bin_bl(c, heap[HEAP_ALLOC_SOFT]);
    bin_b(c, sf_done);
    bin_set_label(c, sf_raw);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_set_label(c, sf_done);
    bin_str_off(c, 0, 31, 32);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 8);
    bin_ldr_off(c, 1, 31, 16);
    bin_str_off(c, 1, 0, 16);
    bin_movz(c, 1, T_STRING, 0);
    bin_str_off(c, 1, 0, 24);
    bin_add_imm(c, 0, 0, 32);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 31, 8);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 32);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 2, 0, 32);
    bin_add_reg(c, 2, 2, 1);
    bin_strb_off(c, 31, 2, 0);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* read_reader(x0 reader, x1 mode) -> x0 string, x1 ok.
       Interpreter semantics exactly: strip the newline and one
       trailing carriage return, cap the stored line at the same
       point the interpreter cap breaks (1048575 bytes, the next
       byte consumed and discarded), sanitize invalid UTF-8 to
       the replacement character, empty string and ok false only
       when end of input comes before any byte. */
    bin_set_label(c, io[IO_READ_READER]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 192);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_movz(c, 0, 256, 0);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 16);
    bin_str_off(c, 31, 31, 24);
    bin_movz(c, 0, 256, 0);
    bin_str_off(c, 0, 31, 32);
    bin_str_off(c, 31, 31, 40);
    size_t rr_loop = bin_new_label(c);
    size_t rr_refill = bin_new_label(c);
    size_t rr_have = bin_new_label(c);
    size_t rr_eof = bin_new_label(c);
    size_t rr_store = bin_new_label(c);
    size_t rr_grow = bin_new_label(c);
    size_t rr_break = bin_new_label(c);
    bin_set_label(c, rr_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, 16);
    bin_ldr_off(c, 2, 0, 24);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, rr_refill);
    bin_b(c, rr_have);
    bin_set_label(c, rr_refill);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 0);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 1, 1, 8);
    bin_imm(c, 2, 8192);
    bin_syscall(c, macos, 63, 3);
    bin_syscall_eintr(c, macos, rr_refill);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LE, rr_eof);
    bin_ldr_off(c, 1, 31, 0);
    bin_str_off(c, 0, 1, 24);
    bin_str_off(c, 31, 1, 16);
    bin_set_label(c, rr_have);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, 8);
    bin_ldr_off(c, 2, 0, 16);
    bin_ldrb_reg(c, 3, 1, 2);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 0, 16);
    bin_str_off(c, 3, 31, 80);
    bin_movz(c, 3, 1, 0);
    bin_str_off(c, 3, 31, 40);
    bin_ldr_off(c, 3, 31, 80);
    bin_cmp_imm(c, 3, 10);
    bin_bcond(c, CC_EQ, rr_break);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_imm(c, 1, 1, 1);
    bin_ldr_off(c, 2, 31, 32);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, rr_grow);
    bin_b(c, rr_store);
    bin_set_label(c, rr_grow);
    bin_imm(c, 2, 1048576);
    bin_ldr_off(c, 1, 31, 32);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, rr_break);
    bin_lsl_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 32);
    bin_mov_reg(c, 0, 1);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 112);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 24);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 16);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 112);
    bin_str_off(c, 0, 31, 16);
    bin_set_label(c, rr_store);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 3, 31, 80);
    bin_strb_reg(c, 3, 0, 1);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 24);
    bin_b(c, rr_loop);
    bin_set_label(c, rr_eof);
    bin_ldr_off(c, 3, 31, 40);
    size_t rr_sanitize = bin_new_label(c);
    bin_cbnz(c, 3, rr_sanitize);
    bin_add_imm(c, 0, 31, 120);
    bin_movz(c, 1, 0, 0);
    bin_movz(c, 2, 0, 0);
    bin_ldr_off(c, 3, 31, 8);
    bin_bl(c, io[IO_STR_FROM]);
    bin_str_off(c, 0, 31, 104);
    bin_ldr_off(c, 0, 31, 16);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 104);
    bin_movz(c, 1, 0, 0);
    bin_add_imm(c, 31, 31, 192);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);
    bin_set_label(c, rr_break);
    bin_set_label(c, rr_sanitize);
    bin_ldr_off(c, 1, 31, 24);
    size_t rr_no_cr = bin_new_label(c);
    bin_cbz(c, 1, rr_no_cr);
    bin_sub_imm(c, 1, 1, 1);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_cmp_imm(c, 3, 13);
    size_t rr_cr = bin_new_label(c);
    bin_bcond(c, CC_EQ, rr_cr);
    bin_b(c, rr_no_cr);
    bin_set_label(c, rr_cr);
    bin_str_off(c, 1, 31, 24);
    bin_set_label(c, rr_no_cr);
    bin_ldr_off(c, 0, 31, 24);
    bin_movz(c, 1, 3, 0);
    bin_mul_reg(c, 0, 0, 1);
    bin_add_imm(c, 0, 0, 1);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 48);
    bin_str_off(c, 31, 31, 56);
    bin_str_off(c, 31, 31, 64);
    bin_str_off(c, 31, 31, 72);
    size_t san_loop = bin_new_label(c);
    size_t san_done = bin_new_label(c);
    bin_set_label(c, san_loop);
    bin_ldr_off(c, 1, 31, 72);
    bin_ldr_off(c, 2, 31, 24);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, san_done);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_str_off(c, 3, 31, 80);
    bin_str_off(c, 31, 31, 88);
    bin_str_off(c, 31, 31, 96);
    size_t san_need1 = bin_new_label(c);
    size_t san_need2 = bin_new_label(c);
    size_t san_need3 = bin_new_label(c);
    size_t san_need4 = bin_new_label(c);
    size_t san_check = bin_new_label(c);
    bin_cmp_imm(c, 3, 0x80);
    bin_bcond(c, CC_LO, san_need1);
    bin_movz(c, 4, 0xE0, 0);
    bin_and_reg(c, 4, 3, 4);
    bin_cmp_imm(c, 4, 0xC0);
    bin_bcond(c, CC_EQ, san_need2);
    bin_movz(c, 4, 0xF0, 0);
    bin_and_reg(c, 4, 3, 4);
    bin_cmp_imm(c, 4, 0xE0);
    bin_bcond(c, CC_EQ, san_need3);
    bin_movz(c, 4, 0xF8, 0);
    bin_and_reg(c, 4, 3, 4);
    bin_cmp_imm(c, 4, 0xF0);
    bin_bcond(c, CC_EQ, san_need4);
    bin_b(c, san_check);
    bin_set_label(c, san_need1);
    bin_movz(c, 4, 1, 0);
    bin_str_off(c, 4, 31, 88);
    bin_str_off(c, 3, 31, 96);
    bin_b(c, san_check);
    bin_set_label(c, san_need2);
    bin_movz(c, 4, 2, 0);
    bin_str_off(c, 4, 31, 88);
    bin_and_mask(c, 4, 3, 5);
    bin_str_off(c, 4, 31, 96);
    bin_b(c, san_check);
    bin_set_label(c, san_need3);
    bin_movz(c, 4, 3, 0);
    bin_str_off(c, 4, 31, 88);
    bin_and_mask(c, 4, 3, 4);
    bin_str_off(c, 4, 31, 96);
    bin_b(c, san_check);
    bin_set_label(c, san_need4);
    bin_movz(c, 4, 4, 0);
    bin_str_off(c, 4, 31, 88);
    bin_and_mask(c, 4, 3, 3);
    bin_str_off(c, 4, 31, 96);
    bin_set_label(c, san_check);
    size_t san_invalid = bin_new_label(c);
    size_t san_valid = bin_new_label(c);
    bin_ldr_off(c, 4, 31, 88);
    bin_cbz(c, 4, san_invalid);
    bin_ldr_off(c, 1, 31, 72);
    bin_add_reg(c, 5, 1, 4);
    bin_ldr_off(c, 2, 31, 24);
    bin_cmp_reg(c, 5, 2);
    bin_bcond(c, CC_HI, san_invalid);
    bin_cmp_imm(c, 4, 1);
    bin_bcond(c, CC_EQ, san_valid);
    bin_movz(c, 5, 1, 0);
    bin_str_off(c, 5, 31, 112);
    size_t san_cont = bin_new_label(c);
    size_t san_cont_done = bin_new_label(c);
    bin_set_label(c, san_cont);
    bin_ldr_off(c, 5, 31, 112);
    bin_ldr_off(c, 4, 31, 88);
    bin_cmp_reg(c, 5, 4);
    bin_bcond(c, CC_HS, san_cont_done);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 72);
    bin_add_reg(c, 1, 1, 5);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_movz(c, 6, 0xC0, 0);
    bin_and_reg(c, 6, 3, 6);
    bin_cmp_imm(c, 6, 0x80);
    bin_bcond(c, CC_NE, san_invalid);
    bin_ldr_off(c, 6, 31, 96);
    bin_lsl_imm(c, 6, 6, 6);
    bin_and_mask(c, 3, 3, 6);
    bin_orr_reg(c, 6, 6, 3);
    bin_str_off(c, 6, 31, 96);
    bin_add_imm(c, 5, 5, 1);
    bin_str_off(c, 5, 31, 112);
    bin_b(c, san_cont);
    bin_set_label(c, san_cont_done);
    bin_ldr_off(c, 4, 31, 88);
    bin_movz(c, 5, 0x80, 0);
    size_t san_min = bin_new_label(c);
    bin_cmp_imm(c, 4, 2);
    bin_bcond(c, CC_EQ, san_min);
    bin_imm(c, 5, 0x800);
    bin_cmp_imm(c, 4, 3);
    bin_bcond(c, CC_EQ, san_min);
    bin_imm(c, 5, 0x10000);
    bin_set_label(c, san_min);
    bin_ldr_off(c, 6, 31, 96);
    bin_cmp_reg(c, 6, 5);
    bin_bcond(c, CC_LO, san_invalid);
    bin_imm(c, 5, 0x10FFFF);
    bin_cmp_reg(c, 6, 5);
    bin_bcond(c, CC_HI, san_invalid);
    bin_imm(c, 5, 0xD800);
    bin_sub_reg(c, 5, 6, 5);
    bin_imm(c, 6, 0x7FF);
    bin_cmp_reg(c, 5, 6);
    bin_bcond(c, CC_LS, san_invalid);
    bin_set_label(c, san_valid);
    bin_ldr_off(c, 0, 31, 48);
    bin_ldr_off(c, 1, 31, 56);
    bin_add_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 72);
    bin_add_reg(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 88);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 1, 31, 56);
    bin_ldr_off(c, 2, 31, 88);
    bin_add_reg(c, 1, 1, 2);
    bin_str_off(c, 1, 31, 56);
    bin_ldr_off(c, 1, 31, 72);
    bin_add_reg(c, 1, 1, 2);
    bin_str_off(c, 1, 31, 72);
    size_t san_next = bin_new_label(c);
    bin_b(c, san_next);
    bin_set_label(c, san_invalid);
    bin_ldr_off(c, 0, 31, 48);
    bin_ldr_off(c, 1, 31, 56);
    bin_add_reg(c, 0, 0, 1);
    bin_movz(c, 3, 0xEF, 0);
    bin_strb_off(c, 3, 0, 0);
    bin_movz(c, 3, 0xBF, 0);
    bin_strb_off(c, 3, 0, 1);
    bin_movz(c, 3, 0xBD, 0);
    bin_strb_off(c, 3, 0, 2);
    bin_add_imm(c, 1, 1, 3);
    bin_str_off(c, 1, 31, 56);
    bin_ldr_off(c, 1, 31, 72);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 72);
    bin_set_label(c, san_next);
    bin_ldr_off(c, 1, 31, 64);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 64);
    bin_b(c, san_loop);
    bin_set_label(c, san_done);
    bin_ldr_off(c, 0, 31, 48);
    bin_ldr_off(c, 1, 31, 56);
    bin_ldr_off(c, 2, 31, 64);
    bin_ldr_off(c, 3, 31, 8);
    bin_bl(c, io[IO_STR_FROM]);
    bin_str_off(c, 0, 31, 104);
    bin_ldr_off(c, 0, 31, 16);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 48);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 104);
    bin_movz(c, 1, 1, 0);
    bin_add_imm(c, 31, 31, 192);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* read_stdin(x0 mode) -> string, ok. */
    bin_set_label(c, io[IO_READ_STDIN]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 32);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 22, 136);
    size_t stdin_ready = bin_new_label(c);
    bin_cbnz(c, 1, stdin_ready);
    bin_imm(c, 0, 8192);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 22, 136);
    bin_set_label(c, stdin_ready);
    bin_add_imm(c, 0, 22, 128);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 31, 31, 32);
    bin_ldp_post(c, 29, 30);
    bin_b(c, io[IO_READ_READER]);

    /* read_int() -> x0 value, x1 ok. Same parse as the
       interpreter strtoll over the whole line: leading blanks,
       optional sign, digits, nothing after, overflow clamped. */
    bin_set_label(c, io[IO_READ_INT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 128);
    bin_movz(c, 0, 1, 0);
    bin_bl(c, io[IO_READ_STDIN]);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 31, 31, 8);
    bin_str_off(c, 31, 31, 16);
    bin_str_off(c, 31, 31, 24);
    bin_str_off(c, 31, 31, 32);
    bin_str_off(c, 31, 31, 40);
    size_t ri_skip = bin_new_label(c);
    size_t ri_sign = bin_new_label(c);
    bin_set_label(c, ri_skip);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, ri_sign);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_cmp_imm(c, 3, 32);
    size_t ri_blank = bin_new_label(c);
    bin_bcond(c, CC_EQ, ri_blank);
    bin_sub_imm(c, 4, 3, 9);
    bin_cmp_imm(c, 4, 4);
    bin_bcond(c, CC_HI, ri_sign);
    bin_set_label(c, ri_blank);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 8);
    bin_b(c, ri_skip);
    bin_set_label(c, ri_sign);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    size_t ri_digits = bin_new_label(c);
    bin_bcond(c, CC_HS, ri_digits);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_cmp_imm(c, 3, 45);
    size_t ri_plus = bin_new_label(c);
    bin_bcond(c, CC_NE, ri_plus);
    bin_movz(c, 3, 1, 0);
    bin_str_off(c, 3, 31, 16);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 8);
    bin_b(c, ri_digits);
    bin_set_label(c, ri_plus);
    bin_cmp_imm(c, 3, 43);
    bin_bcond(c, CC_NE, ri_digits);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 8);
    bin_set_label(c, ri_digits);
    size_t ri_loop = bin_new_label(c);
    size_t ri_done = bin_new_label(c);
    bin_set_label(c, ri_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, ri_done);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_sub_imm(c, 3, 3, 48);
    bin_cmp_imm(c, 3, 9);
    bin_bcond(c, CC_HI, ri_done);
    bin_str_off(c, 3, 31, 48);
    bin_ldr_off(c, 4, 31, 32);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 31, 32);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 4, 31, 40);
    size_t ri_next = bin_new_label(c);
    bin_cbnz(c, 4, ri_next);
    bin_ldr_off(c, 5, 31, 16);
    size_t ri_limit = bin_new_label(c);
    bin_cbz(c, 5, ri_limit);
    bin_imm(c, 5, 0x8000000000000000ULL);
    size_t ri_have_limit = bin_new_label(c);
    bin_b(c, ri_have_limit);
    bin_set_label(c, ri_limit);
    bin_imm(c, 5, 0x7FFFFFFFFFFFFFFFULL);
    bin_set_label(c, ri_have_limit);
    bin_str_off(c, 5, 31, 56);
    bin_ldr_off(c, 3, 31, 48);
    bin_sub_reg(c, 6, 5, 3);
    bin_movz(c, 7, 10, 0);
    bin_word(c, 0x9AC00800u | (7u << 16) | (6u << 5) | 6u);
    bin_ldr_off(c, 4, 31, 24);
    bin_cmp_reg(c, 4, 6);
    size_t ri_acc = bin_new_label(c);
    bin_bcond(c, CC_LS, ri_acc);
    bin_movz(c, 4, 1, 0);
    bin_str_off(c, 4, 31, 40);
    bin_b(c, ri_next);
    bin_set_label(c, ri_acc);
    bin_movz(c, 7, 10, 0);
    bin_mul_reg(c, 4, 4, 7);
    bin_ldr_off(c, 3, 31, 48);
    bin_add_reg(c, 4, 4, 3);
    bin_str_off(c, 4, 31, 24);
    bin_set_label(c, ri_next);
    bin_b(c, ri_loop);
    bin_set_label(c, ri_done);
    bin_ldr_off(c, 4, 31, 32);
    size_t ri_bad = bin_new_label(c);
    bin_cbz(c, 4, ri_bad);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_NE, ri_bad);
    bin_ldr_off(c, 4, 31, 40);
    size_t ri_value = bin_new_label(c);
    bin_cbz(c, 4, ri_value);
    bin_ldr_off(c, 5, 31, 56);
    bin_str_off(c, 5, 31, 24);
    bin_set_label(c, ri_value);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 4, 31, 16);
    size_t ri_pos = bin_new_label(c);
    bin_cbz(c, 4, ri_pos);
    bin_word(c, 0xCB0003E0u);
    bin_set_label(c, ri_pos);
    bin_str_off(c, 0, 31, 64);
    bin_movz(c, 0, 1, 0);
    bin_str_off(c, 0, 31, 72);
    size_t ri_free = bin_new_label(c);
    bin_b(c, ri_free);
    bin_set_label(c, ri_bad);
    bin_str_off(c, 31, 31, 64);
    bin_str_off(c, 31, 31, 72);
    bin_set_label(c, ri_free);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 64);
    bin_ldr_off(c, 1, 31, 72);
    bin_add_imm(c, 31, 31, 128);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* file_open(x0 path string, x1 mode) -> x0 file, x1 ok.
       Consumes the path string. Confined component walk. */
    bin_set_label(c, io[IO_FILE_OPEN]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 256);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 31, 31, 24);
    bin_word(c, 0x92800000u);
    bin_str_off(c, 0, 31, 32);
    bin_str_off(c, 31, 31, 40);
    bin_imm(c, 0, 8256);
    bin_bl(c, heap[HEAP_ALLOC_SOFT]);
    bin_str_off(c, 0, 31, 16);
    bin_imm(c, 1, 8256);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 16);
    bin_word(c, 0x92800001u);
    bin_str_off(c, 1, 0, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 8);
    bin_movz(c, 1, T_FILE, 0);
    bin_str_off(c, 1, 0, 24);
    bin_word(c, 0x92800001u);
    bin_str_off(c, 1, 0, 32);
    bin_add_imm(c, 1, 0, 64);
    bin_str_off(c, 1, 0, 40);
    size_t fo_cleanup = bin_new_label(c);
    bin_ldr_off(c, 1, 31, 8);
    bin_cmp_imm(c, 1, 2);
    bin_bcond(c, CC_HI, fo_cleanup);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, 0);
    bin_cbz(c, 2, fo_cleanup);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 3, 0, 31);
    bin_cmp_imm(c, 3, 47);
    bin_bcond(c, CC_EQ, fo_cleanup);
    bin_sub_imm(c, 4, 2, 1);
    bin_ldrb_reg(c, 3, 0, 4);
    bin_cmp_imm(c, 3, 47);
    bin_bcond(c, CC_EQ, fo_cleanup);
    bin_word(c, 0x92800003u);
    bin_str_off(c, 3, 31, 48);
    bin_str_off(c, 31, 31, 56);
    bin_str_off(c, 31, 31, 64);
    size_t fo_scan = bin_new_label(c);
    size_t fo_scan_done = bin_new_label(c);
    bin_set_label(c, fo_scan);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, fo_scan_done);
    bin_str_off(c, 1, 31, 72);
    size_t fo_comp = bin_new_label(c);
    size_t fo_comp_done = bin_new_label(c);
    bin_set_label(c, fo_comp);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, fo_comp_done);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_cbz(c, 3, fo_cleanup);
    bin_cmp_imm(c, 3, 47);
    bin_bcond(c, CC_EQ, fo_comp_done);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 64);
    bin_b(c, fo_comp);
    bin_set_label(c, fo_comp_done);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 72);
    bin_sub_reg(c, 3, 1, 2);
    bin_str_off(c, 3, 31, 80);
    bin_cmp_imm(c, 3, 2);
    size_t fo_not_dotdot = bin_new_label(c);
    bin_bcond(c, CC_NE, fo_not_dotdot);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 4, 0, 2);
    bin_cmp_imm(c, 4, 46);
    bin_bcond(c, CC_NE, fo_not_dotdot);
    bin_add_imm(c, 5, 2, 1);
    bin_ldrb_reg(c, 4, 0, 5);
    bin_cmp_imm(c, 4, 46);
    bin_bcond(c, CC_EQ, fo_cleanup);
    bin_set_label(c, fo_not_dotdot);
    bin_ldr_off(c, 3, 31, 80);
    size_t fo_scan_next = bin_new_label(c);
    bin_cbz(c, 3, fo_scan_next);
    bin_cmp_imm(c, 3, 1);
    size_t fo_meaningful = bin_new_label(c);
    bin_bcond(c, CC_NE, fo_meaningful);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_ldr_off(c, 2, 31, 72);
    bin_ldrb_reg(c, 4, 0, 2);
    bin_cmp_imm(c, 4, 46);
    bin_bcond(c, CC_EQ, fo_scan_next);
    bin_set_label(c, fo_meaningful);
    bin_ldr_off(c, 2, 31, 72);
    bin_str_off(c, 2, 31, 48);
    bin_ldr_off(c, 3, 31, 80);
    bin_str_off(c, 3, 31, 56);
    bin_set_label(c, fo_scan_next);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, fo_scan_done);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 64);
    bin_b(c, fo_scan);
    bin_set_label(c, fo_scan_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 0);
    bin_add_imm(c, 0, 0, 1);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 40);
    int dir_flags = macos ? 0x1100100 : 0xB0000;
    int read_flags = macos ? 0x1000100 : 0xA0000;
    int write_flags = macos ? 0x1000701 : 0xA0241;
    int append_flags = macos ? 0x1000309 : 0xA0441;
    bin_ldr_off(c, 1, 31, 8);
    bin_imm(c, 2, (uint64_t)read_flags);
    size_t fo_flags = bin_new_label(c);
    bin_cbz(c, 1, fo_flags);
    bin_imm(c, 2, (uint64_t)write_flags);
    bin_cmp_imm(c, 1, 1);
    bin_bcond(c, CC_EQ, fo_flags);
    bin_imm(c, 2, (uint64_t)append_flags);
    bin_set_label(c, fo_flags);
    bin_str_off(c, 2, 31, 88);
    bin_ldr_off(c, 3, 31, 48);
    bin_cmp_imm0(c, 3);
    size_t fo_walk = bin_new_label(c);
    size_t fo_opened = bin_new_label(c);
    bin_bcond(c, CC_GE, fo_walk);
    bin_ldr_off(c, 0, 31, 40);
    bin_movz(c, 3, 46, 0);
    bin_strb_off(c, 3, 0, 0);
    bin_strb_off(c, 31, 0, 1);
    bin_word(c, macos ? 0x92800020u : 0x92800C60u);
    bin_ldr_off(c, 1, 31, 40);
    bin_ldr_off(c, 2, 31, 88);
    bin_imm(c, 3, 0666);
    bin_syscall(c, macos, 56, 463);
    bin_syscall_fail(c, macos, fo_cleanup);
    bin_str_off(c, 0, 31, 96);
    bin_b(c, fo_opened);
    bin_set_label(c, fo_walk);
    bin_ldr_off(c, 0, 31, 40);
    bin_movz(c, 3, 46, 0);
    bin_strb_off(c, 3, 0, 0);
    bin_strb_off(c, 31, 0, 1);
    bin_word(c, macos ? 0x92800020u : 0x92800C60u);
    bin_ldr_off(c, 1, 31, 40);
    bin_imm(c, 2, (uint64_t)dir_flags);
    bin_movz(c, 3, 0, 0);
    bin_syscall(c, macos, 56, 463);
    bin_syscall_fail(c, macos, fo_cleanup);
    bin_str_off(c, 0, 31, 32);
    bin_str_off(c, 31, 31, 64);
    size_t fo_walk_loop = bin_new_label(c);
    size_t fo_final = bin_new_label(c);
    bin_set_label(c, fo_walk_loop);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 48);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, fo_final);
    bin_str_off(c, 1, 31, 72);
    size_t fo_wcomp = bin_new_label(c);
    size_t fo_wcomp_done = bin_new_label(c);
    bin_set_label(c, fo_wcomp);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 48);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, fo_wcomp_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 3, 0, 1);
    bin_cmp_imm(c, 3, 47);
    bin_bcond(c, CC_EQ, fo_wcomp_done);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 64);
    bin_b(c, fo_wcomp);
    bin_set_label(c, fo_wcomp_done);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 72);
    bin_sub_reg(c, 3, 1, 2);
    bin_str_off(c, 3, 31, 80);
    size_t fo_walk_next = bin_new_label(c);
    bin_cbz(c, 3, fo_walk_next);
    bin_cmp_imm(c, 3, 1);
    size_t fo_walk_open = bin_new_label(c);
    bin_bcond(c, CC_NE, fo_walk_open);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 0, 0, 32);
    bin_ldrb_reg(c, 4, 0, 2);
    bin_cmp_imm(c, 4, 46);
    bin_bcond(c, CC_EQ, fo_walk_next);
    bin_set_label(c, fo_walk_open);
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 72);
    bin_add_reg(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 80);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 2, 31, 80);
    bin_strb_reg(c, 31, 0, 2);
    bin_ldr_off(c, 0, 31, 32);
    bin_ldr_off(c, 1, 31, 40);
    bin_imm(c, 2, (uint64_t)dir_flags);
    bin_movz(c, 3, 0, 0);
    bin_syscall(c, macos, 56, 463);
    bin_str_off(c, 0, 31, 96);
    size_t fo_walk_fail = bin_new_label(c);
    bin_syscall_fail(c, macos, fo_walk_fail);
    bin_ldr_off(c, 0, 31, 32);
    bin_syscall(c, macos, 57, 6);
    bin_ldr_off(c, 0, 31, 96);
    bin_str_off(c, 0, 31, 32);
    bin_b(c, fo_walk_next);
    bin_set_label(c, fo_walk_fail);
    bin_ldr_off(c, 0, 31, 32);
    bin_syscall(c, macos, 57, 6);
    bin_word(c, 0x92800000u);
    bin_str_off(c, 0, 31, 32);
    bin_b(c, fo_cleanup);
    bin_set_label(c, fo_walk_next);
    bin_ldr_off(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 48);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, fo_final);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 64);
    bin_b(c, fo_walk_loop);
    bin_set_label(c, fo_final);
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 0);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 48);
    bin_add_reg(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 56);
    bin_bl(c, heap[HEAP_MEMCPY]);
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 2, 31, 56);
    bin_strb_reg(c, 31, 0, 2);
    bin_ldr_off(c, 0, 31, 32);
    bin_ldr_off(c, 1, 31, 40);
    bin_ldr_off(c, 2, 31, 88);
    bin_imm(c, 3, 0666);
    bin_syscall(c, macos, 56, 463);
    bin_str_off(c, 0, 31, 96);
    size_t fo_final_fail = bin_new_label(c);
    bin_syscall_fail(c, macos, fo_final_fail);
    bin_ldr_off(c, 0, 31, 32);
    bin_syscall(c, macos, 57, 6);
    bin_word(c, 0x92800000u);
    bin_str_off(c, 0, 31, 32);
    bin_b(c, fo_opened);
    bin_set_label(c, fo_final_fail);
    bin_ldr_off(c, 0, 31, 32);
    bin_syscall(c, macos, 57, 6);
    bin_word(c, 0x92800000u);
    bin_str_off(c, 0, 31, 32);
    bin_b(c, fo_cleanup);
    bin_set_label(c, fo_opened);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 96);
    bin_str_off(c, 1, 0, 0);
    bin_str_off(c, 1, 0, 32);
    bin_movz(c, 1, 1, 0);
    bin_str_off(c, 1, 31, 24);
    bin_set_label(c, fo_cleanup);
    bin_ldr_off(c, 0, 31, 40);
    size_t fo_no_buf = bin_new_label(c);
    bin_cbz(c, 0, fo_no_buf);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, fo_no_buf);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_imm(c, 31, 31, 256);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* file_read(x0 file) -> string, ok. Borrowed file. */
    bin_set_label(c, io[IO_FILE_READ]);
    bin_ldr_off(c, 1, 0, 0);
    bin_cmp_imm0(c, 1);
    size_t fr_ok = bin_new_label(c);
    bin_bcond(c, CC_GE, fr_ok);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 32);
    bin_add_imm(c, 0, 31, 16);
    bin_movz(c, 1, 0, 0);
    bin_movz(c, 2, 0, 0);
    bin_movz(c, 3, 0, 0);
    bin_bl(c, io[IO_STR_FROM]);
    bin_movz(c, 1, 0, 0);
    bin_add_imm(c, 31, 31, 32);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);
    bin_set_label(c, fr_ok);
    bin_add_imm(c, 0, 0, 32);
    bin_movz(c, 1, 0, 0);
    bin_b(c, io[IO_READ_READER]);

    /* file_write(x0 file, x1 string) -> ok. Borrows both. */
    bin_set_label(c, io[IO_FILE_WRITE]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 31, 31, 16);
    bin_ldr_off(c, 2, 0, 0);
    bin_cmp_imm0(c, 2);
    size_t fw_loop = bin_new_label(c);
    size_t fw_false = bin_new_label(c);
    bin_bcond(c, CC_LT, fw_false);
    bin_set_label(c, fw_loop);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 1, 0);
    bin_ldr_off(c, 3, 31, 16);
    bin_cmp_reg(c, 3, 2);
    size_t fw_true = bin_new_label(c);
    bin_bcond(c, CC_HS, fw_true);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_imm(c, 1, 1, 32);
    bin_add_reg(c, 1, 1, 3);
    bin_sub_reg(c, 2, 2, 3);
    bin_syscall(c, macos, 64, 4);
    bin_syscall_eintr(c, macos, fw_loop);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LE, fw_false);
    bin_ldr_off(c, 3, 31, 16);
    bin_add_reg(c, 3, 3, 0);
    bin_str_off(c, 3, 31, 16);
    bin_b(c, fw_loop);
    bin_set_label(c, fw_true);
    bin_movz(c, 0, 1, 0);
    size_t fw_done = bin_new_label(c);
    bin_b(c, fw_done);
    bin_set_label(c, fw_false);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, fw_done);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* file_close(x0 file) -> ok. Consumes the linear file. */
    bin_set_label(c, io[IO_FILE_CLOSE]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 48);
    bin_str_off(c, 0, 31, 0);
    bin_movz(c, 1, 1, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 0, 0, 0);
    bin_cmp_imm0(c, 0);
    size_t fc_free = bin_new_label(c);
    bin_bcond(c, CC_LT, fc_free);
    bin_syscall(c, macos, 57, 6);
    size_t fc_ok = bin_new_label(c);
    if (macos) {
        bin_bcond(c, CC_LO, fc_ok);
    } else {
        bin_cbz(c, 0, fc_ok);
    }
    bin_str_off(c, 31, 31, 8);
    bin_set_label(c, fc_ok);
    bin_set_label(c, fc_free);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 8);
    bin_add_imm(c, 31, 31, 48);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* drop_file(x0 file): close if open, then free. */
    bin_set_label(c, io[IO_DROP_FILE]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 32);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 0);
    bin_cmp_imm0(c, 0);
    size_t df_free = bin_new_label(c);
    bin_bcond(c, CC_LT, df_free);
    bin_syscall(c, macos, 57, 6);
    bin_set_label(c, df_free);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_add_imm(c, 31, 31, 32);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* clock() -> monotonic milliseconds. Linux clock_gettime
       with CLOCK_MONOTONIC. macOS has no clock_gettime syscall,
       so read the ARM counter registers directly. The epoch
       differs from the interpreter; the dictionary only
       promises monotonic milliseconds. */
    bin_set_label(c, io[IO_CLOCK]);
    if (macos) {
        bin_word(c, 0xD53BE040u);
        bin_word(c, 0xD53BE001u);
        size_t ck_zero = bin_new_label(c);
        bin_cbz(c, 1, ck_zero);
        bin_word(c, 0x9AC10802u);
        bin_word(c, 0x9B018043u);
        bin_imm(c, 4, 1000);
        bin_mul_reg(c, 2, 2, 4);
        bin_mul_reg(c, 3, 3, 4);
        bin_word(c, 0x9AC10863u);
        bin_add_reg(c, 0, 2, 3);
        bin_ret(c);
        bin_set_label(c, ck_zero);
        bin_movz(c, 0, 0, 0);
        bin_ret(c);
    } else {
        bin_sub_imm(c, 31, 31, 32);
        bin_movz(c, 0, 1, 0);
        bin_mov_reg(c, 1, 31);
        bin_syscall(c, macos, 113, 0);
        bin_ldr_off(c, 0, 31, 0);
        bin_imm(c, 2, 1000);
        bin_mul_reg(c, 0, 0, 2);
        bin_ldr_off(c, 1, 31, 8);
        bin_imm(c, 2, 1000000);
        bin_word(c, 0x9AC20821u);
        bin_add_reg(c, 0, 0, 1);
        bin_add_imm(c, 31, 31, 32);
        bin_ret(c);
    }

    /* random(x0 bound) -> value in [0, bound). Seeded from the
       operating system on every call: getrandom on Linux,
       getentropy on macOS. The interpreter is deterministic by
       design so demos reproduce; native values differ run to
       run. That difference is documented, never silent. */
    bin_set_label(c, io[IO_RANDOM]);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LE, trap_stub[TRAP_RANDOM_BOUND]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 31, 31, 8);
    size_t rnd_loop = bin_new_label(c);
    size_t rnd_fallback = bin_new_label(c);
    size_t rnd_value = bin_new_label(c);
    bin_set_label(c, rnd_loop);
    bin_ldr_off(c, 1, 31, 8);
    bin_cmp_imm(c, 1, 8);
    bin_bcond(c, CC_HS, rnd_value);
    bin_add_imm(c, 0, 31, 32);
    bin_add_reg(c, 0, 0, 1);
    bin_movz(c, 2, 8, 0);
    bin_sub_reg(c, 1, 2, 1);
    bin_movz(c, 2, 0, 0);
    bin_syscall(c, macos, 278, 500);
    bin_syscall_eintr(c, macos, rnd_loop);
    if (macos) {
        size_t rnd_ok = bin_new_label(c);
        bin_bcond(c, CC_LO, rnd_ok);
        bin_b(c, rnd_fallback);
        bin_set_label(c, rnd_ok);
        bin_movz(c, 0, 8, 0);
        bin_str_off(c, 0, 31, 8);
        bin_b(c, rnd_value);
    } else {
        bin_cmp_imm0(c, 0);
        bin_bcond(c, CC_LE, rnd_fallback);
        bin_ldr_off(c, 1, 31, 8);
        bin_add_reg(c, 1, 1, 0);
        bin_str_off(c, 1, 31, 8);
        bin_b(c, rnd_loop);
    }
    bin_set_label(c, rnd_fallback);
    bin_word(c, 0x910003E0u);
    bin_eor_reg(c, 0, 0, 22);
    bin_str_off(c, 0, 31, 16);
    bin_syscall(c, macos, 172, 20);
    bin_ldr_off(c, 1, 31, 16);
    bin_eor_reg(c, 0, 0, 1);
    bin_imm(c, 1, 0x9E3779B97F4A7C15ULL);
    bin_mul_reg(c, 0, 0, 1);
    bin_lsl_imm(c, 1, 0, 13);
    bin_eor_reg(c, 0, 0, 1);
    bin_lsr_imm(c, 1, 0, 7);
    bin_eor_reg(c, 0, 0, 1);
    bin_lsl_imm(c, 1, 0, 17);
    bin_eor_reg(c, 0, 0, 1);
    size_t rnd_mod = bin_new_label(c);
    bin_b(c, rnd_mod);
    bin_set_label(c, rnd_value);
    bin_ldr_off(c, 0, 31, 32);
    bin_set_label(c, rnd_mod);
    bin_ldr_off(c, 1, 31, 0);
    bin_word(c, 0x9AC10802u);
    bin_word(c, 0x9B018040u);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);
}

/* Native graphics runtime, written in emitted instructions.
   Framebuffer layout reuses the heap header: [pixels][width]
   [height][kind 10], then red, green, blue bytes per pixel.
   Drawing clips exactly like the interpreter: coordinates
   clamp to a fixed window first, then clip to the framebuffer,
   so hostile coordinates cannot write outside the allocation
   or loop without bound. Saving a PPM goes through the same
   confined file open as FILE_OPEN, so native saves stay inside
   the current directory subtree. No window yet. */
enum { GFX_NEW = 0, GFX_PUT, GFX_CLEAR, GFX_RECT, GFX_LINE,
       GFX_DISC, GFX_GET, GFX_SAVE, GFX_BLIT, GFX_COUNT };

static void bin_gfx_clamp(BinCode *c, int reg) {
    size_t ok_lo = bin_new_label(c);
    size_t ok_hi = bin_new_label(c);
    bin_imm(c, 15, (uint64_t)GFX_COORD_MIN);
    bin_cmp_reg(c, reg, 15);
    bin_bcond(c, CC_GE, ok_lo);
    bin_mov_reg(c, reg, 15);
    bin_set_label(c, ok_lo);
    bin_imm(c, 15, (uint64_t)GFX_COORD_MAX);
    bin_cmp_reg(c, reg, 15);
    bin_bcond(c, CC_LE, ok_hi);
    bin_mov_reg(c, reg, 15);
    bin_set_label(c, ok_hi);
}

static void bin_emit_gfx(BinCode *c, bool macos,
                         const size_t *heap, const size_t *io,
                         size_t *gfx) {
    /* new(x0 width, x1 height) -> x0 framebuffer, x1 ok.
       Refused sizes return a zero dummy, like the interpreter. */
    bin_set_label(c, gfx[GFX_NEW]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 31, 31, 16);           /* ok */
    size_t new_dummy = bin_new_label(c);
    size_t new_alloc = bin_new_label(c);
    bin_cmp_imm(c, 0, 1);
    bin_bcond(c, CC_LT, new_dummy);
    bin_cmp_imm(c, 1, 1);
    bin_bcond(c, CC_LT, new_dummy);
    bin_imm(c, 2, MAX_FRAMEBUFFER_DIM);
    bin_cmp_reg(c, 0, 2);
    bin_bcond(c, CC_GT, new_dummy);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_GT, new_dummy);
    bin_mul_reg(c, 3, 0, 1);
    bin_imm(c, 2, MAX_FRAMEBUFFER_PIXELS);
    bin_cmp_reg(c, 3, 2);
    bin_bcond(c, CC_GT, new_dummy);
    bin_movz(c, 2, 1, 0);
    bin_str_off(c, 2, 31, 16);
    bin_b(c, new_alloc);
    bin_set_label(c, new_dummy);
    bin_str_off(c, 31, 31, 0);
    bin_str_off(c, 31, 31, 8);
    bin_set_label(c, new_alloc);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_mul_reg(c, 2, 0, 1);
    bin_str_off(c, 2, 31, 24);            /* pixels */
    bin_movz(c, 3, 3, 0);
    bin_mul_reg(c, 0, 2, 3);
    bin_add_imm(c, 0, 0, 32);
    bin_str_off(c, 0, 31, 32);            /* size */
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 32);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 1, 0, 0);
    bin_ldr_off(c, 1, 31, 0);
    bin_str_off(c, 1, 0, 8);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 16);
    bin_movz(c, 1, T_FRAMEBUFFER, 0);
    bin_str_off(c, 1, 0, 24);
    bin_ldr_off(c, 1, 31, 16);
    bin_add_imm(c, 31, 31, 64);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* put(x0 fb, x1 x, x2 y, x3 color): clipped pixel write. */
    bin_set_label(c, gfx[GFX_PUT]);
    size_t put_done = bin_new_label(c);
    bin_cmp_imm0(c, 1);
    bin_bcond(c, CC_LT, put_done);
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LT, put_done);
    bin_ldr_off(c, 4, 0, 8);              /* width */
    bin_cmp_reg(c, 1, 4);
    bin_bcond(c, CC_GE, put_done);
    bin_ldr_off(c, 5, 0, 16);             /* height */
    bin_cmp_reg(c, 2, 5);
    bin_bcond(c, CC_GE, put_done);
    bin_mul_reg(c, 6, 2, 4);
    bin_add_reg(c, 6, 6, 1);
    bin_movz(c, 7, 3, 0);
    bin_mul_reg(c, 6, 6, 7);
    bin_add_imm(c, 6, 6, 32);
    bin_add_reg(c, 6, 0, 6);              /* pixel pointer */
    bin_lsr_imm(c, 7, 3, 16);
    bin_strb_off(c, 7, 6, 0);
    bin_lsr_imm(c, 7, 3, 8);
    bin_strb_off(c, 7, 6, 1);
    bin_strb_off(c, 3, 6, 2);
    bin_set_label(c, put_done);
    bin_ret(c);

    /* clear(x0 fb, x1 color) */
    bin_set_label(c, gfx[GFX_CLEAR]);
    bin_ldr_off(c, 2, 0, 0);              /* pixels */
    bin_add_imm(c, 3, 0, 32);
    bin_movz(c, 4, 0, 0);
    size_t clear_loop = bin_new_label(c);
    size_t clear_done = bin_new_label(c);
    bin_set_label(c, clear_loop);
    bin_cmp_reg(c, 4, 2);
    bin_bcond(c, CC_HS, clear_done);
    bin_lsr_imm(c, 5, 1, 16);
    bin_strb_off(c, 5, 3, 0);
    bin_lsr_imm(c, 5, 1, 8);
    bin_strb_off(c, 5, 3, 1);
    bin_strb_off(c, 1, 3, 2);
    bin_add_imm(c, 3, 3, 3);
    bin_add_imm(c, 4, 4, 1);
    bin_b(c, clear_loop);
    bin_set_label(c, clear_done);
    bin_ret(c);

    /* rect(x0 fb, x1 x, x2 y, x3 w, x4 h, x5 color) */
    bin_set_label(c, gfx[GFX_RECT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 128);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_str_off(c, 3, 31, 24);
    bin_str_off(c, 4, 31, 32);
    bin_str_off(c, 5, 31, 40);
    size_t rect_done = bin_new_label(c);
    bin_cmp_imm0(c, 3);
    bin_bcond(c, CC_LE, rect_done);
    bin_cmp_imm0(c, 4);
    bin_bcond(c, CC_LE, rect_done);
    bin_ldr_off(c, 1, 31, 8);
    bin_gfx_clamp(c, 1);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 31, 16);
    bin_gfx_clamp(c, 2);
    bin_str_off(c, 2, 31, 16);
    /* w and h cap at 24576, like the interpreter. */
    bin_ldr_off(c, 3, 31, 24);
    bin_imm(c, 15, 24576);
    bin_cmp_reg(c, 3, 15);
    size_t rect_w_ok = bin_new_label(c);
    bin_bcond(c, CC_LE, rect_w_ok);
    bin_mov_reg(c, 3, 15);
    bin_str_off(c, 3, 31, 24);
    bin_set_label(c, rect_w_ok);
    bin_ldr_off(c, 4, 31, 32);
    bin_cmp_reg(c, 4, 15);
    size_t rect_h_ok = bin_new_label(c);
    bin_bcond(c, CC_LE, rect_h_ok);
    bin_mov_reg(c, 4, 15);
    bin_str_off(c, 4, 31, 32);
    bin_set_label(c, rect_h_ok);
    /* x0 = max(x,0) at 48, y0 at 56, x1 at 64, y1 at 72 */
    bin_ldr_off(c, 1, 31, 8);
    bin_cmp_imm0(c, 1);
    size_t rect_x0 = bin_new_label(c);
    bin_bcond(c, CC_GE, rect_x0);
    bin_movz(c, 1, 0, 0);
    bin_set_label(c, rect_x0);
    bin_str_off(c, 1, 31, 48);
    bin_ldr_off(c, 2, 31, 16);
    bin_cmp_imm0(c, 2);
    size_t rect_y0 = bin_new_label(c);
    bin_bcond(c, CC_GE, rect_y0);
    bin_movz(c, 2, 0, 0);
    bin_set_label(c, rect_y0);
    bin_str_off(c, 2, 31, 56);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 31, 24);
    bin_add_reg(c, 1, 1, 3);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, 8);
    bin_cmp_reg(c, 1, 4);
    size_t rect_x1 = bin_new_label(c);
    bin_bcond(c, CC_LE, rect_x1);
    bin_mov_reg(c, 1, 4);
    bin_set_label(c, rect_x1);
    bin_str_off(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 16);
    bin_ldr_off(c, 4, 31, 32);
    bin_add_reg(c, 2, 2, 4);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 5, 0, 16);
    bin_cmp_reg(c, 2, 5);
    size_t rect_y1 = bin_new_label(c);
    bin_bcond(c, CC_LE, rect_y1);
    bin_mov_reg(c, 2, 5);
    bin_set_label(c, rect_y1);
    bin_str_off(c, 2, 31, 72);
    bin_ldr_off(c, 2, 31, 56);
    bin_str_off(c, 2, 31, 80);            /* yy */
    size_t rect_y_loop = bin_new_label(c);
    size_t rect_x_loop = bin_new_label(c);
    bin_set_label(c, rect_y_loop);
    bin_ldr_off(c, 2, 31, 80);
    bin_ldr_off(c, 5, 31, 72);
    bin_cmp_reg(c, 2, 5);
    bin_bcond(c, CC_GE, rect_done);
    bin_ldr_off(c, 1, 31, 48);
    bin_str_off(c, 1, 31, 88);            /* xx */
    bin_set_label(c, rect_x_loop);
    bin_ldr_off(c, 1, 31, 88);
    bin_ldr_off(c, 4, 31, 64);
    bin_cmp_reg(c, 1, 4);
    size_t rect_x_done = bin_new_label(c);
    bin_bcond(c, CC_GE, rect_x_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 31, 80);
    bin_ldr_off(c, 3, 31, 40);
    bin_bl(c, gfx[GFX_PUT]);
    bin_ldr_off(c, 1, 31, 88);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 88);
    bin_b(c, rect_x_loop);
    bin_set_label(c, rect_x_done);
    bin_ldr_off(c, 2, 31, 80);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 31, 80);
    bin_b(c, rect_y_loop);
    bin_set_label(c, rect_done);
    bin_add_imm(c, 31, 31, 128);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* line(x0 fb, x1 x0, x2 y0, x3 x1, x4 y1, x5 color):
       Bresenham, same integer steps as the interpreter. */
    bin_set_label(c, gfx[GFX_LINE]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 128);
    bin_str_off(c, 0, 31, 0);
    bin_gfx_clamp(c, 1);
    bin_str_off(c, 1, 31, 8);
    bin_gfx_clamp(c, 2);
    bin_str_off(c, 2, 31, 16);
    bin_gfx_clamp(c, 3);
    bin_str_off(c, 3, 31, 24);
    bin_gfx_clamp(c, 4);
    bin_str_off(c, 4, 31, 32);
    bin_str_off(c, 5, 31, 40);
    /* dx = abs(x1-x0) at 48, sx at 56, dy = -abs(y1-y0) at 64,
       sy at 72, err at 80 */
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 8);
    bin_sub_reg(c, 3, 1, 2);
    bin_cmp_imm0(c, 3);
    size_t line_dx = bin_new_label(c);
    bin_bcond(c, CC_GE, line_dx);
    bin_word(c, 0xCB0003E0u | (3u << 16) | 3u);
    bin_set_label(c, line_dx);
    bin_str_off(c, 3, 31, 48);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 31, 24);
    bin_cmp_reg(c, 1, 2);
    bin_movz(c, 3, 1, 0);
    size_t line_sx = bin_new_label(c);
    bin_bcond(c, CC_LT, line_sx);
    bin_word(c, 0x92800000u | 3u);
    bin_set_label(c, line_sx);
    bin_str_off(c, 3, 31, 56);
    bin_ldr_off(c, 1, 31, 32);
    bin_ldr_off(c, 2, 31, 16);
    bin_sub_reg(c, 3, 1, 2);
    bin_cmp_imm0(c, 3);
    size_t line_dy = bin_new_label(c);
    bin_bcond(c, CC_GE, line_dy);
    bin_word(c, 0xCB0003E0u | (3u << 16) | 3u);
    bin_set_label(c, line_dy);
    bin_word(c, 0xCB0003E0u | (3u << 16) | 3u);
    bin_str_off(c, 3, 31, 64);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 32);
    bin_cmp_reg(c, 1, 2);
    bin_movz(c, 3, 1, 0);
    size_t line_sy = bin_new_label(c);
    bin_bcond(c, CC_LT, line_sy);
    bin_word(c, 0x92800000u | 3u);
    bin_set_label(c, line_sy);
    bin_str_off(c, 3, 31, 72);
    bin_ldr_off(c, 3, 31, 48);
    bin_ldr_off(c, 4, 31, 64);
    bin_add_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 80);
    size_t line_loop = bin_new_label(c);
    size_t line_done = bin_new_label(c);
    bin_set_label(c, line_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 31, 16);
    bin_ldr_off(c, 3, 31, 40);
    bin_bl(c, gfx[GFX_PUT]);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 31, 24);
    bin_cmp_reg(c, 1, 3);
    size_t line_step = bin_new_label(c);
    bin_bcond(c, CC_NE, line_step);
    bin_ldr_off(c, 2, 31, 16);
    bin_ldr_off(c, 4, 31, 32);
    bin_cmp_reg(c, 2, 4);
    bin_bcond(c, CC_EQ, line_done);
    bin_set_label(c, line_step);
    bin_ldr_off(c, 5, 31, 80);
    bin_lsl_imm(c, 5, 5, 1);              /* e2 */
    bin_str_off(c, 5, 31, 88);
    bin_ldr_off(c, 4, 31, 64);
    bin_cmp_reg(c, 5, 4);
    size_t line_no_x = bin_new_label(c);
    bin_bcond(c, CC_LT, line_no_x);
    bin_ldr_off(c, 6, 31, 80);
    bin_add_reg(c, 6, 6, 4);
    bin_str_off(c, 6, 31, 80);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 31, 56);
    bin_add_reg(c, 1, 1, 3);
    bin_str_off(c, 1, 31, 8);
    bin_set_label(c, line_no_x);
    bin_ldr_off(c, 5, 31, 88);
    bin_ldr_off(c, 3, 31, 48);
    bin_cmp_reg(c, 5, 3);
    bin_bcond(c, CC_GT, line_loop);
    bin_ldr_off(c, 6, 31, 80);
    bin_add_reg(c, 6, 6, 3);
    bin_str_off(c, 6, 31, 80);
    bin_ldr_off(c, 2, 31, 16);
    bin_ldr_off(c, 4, 31, 72);
    bin_add_reg(c, 2, 2, 4);
    bin_str_off(c, 2, 31, 16);
    bin_b(c, line_loop);
    bin_set_label(c, line_done);
    bin_add_imm(c, 31, 31, 128);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* disc(x0 fb, x1 cx, x2 cy, x3 r, x4 color) */
    bin_set_label(c, gfx[GFX_DISC]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 128);
    bin_str_off(c, 0, 31, 0);
    bin_gfx_clamp(c, 1);
    bin_str_off(c, 1, 31, 8);
    bin_gfx_clamp(c, 2);
    bin_str_off(c, 2, 31, 16);
    bin_str_off(c, 3, 31, 24);
    bin_str_off(c, 4, 31, 32);
    size_t disc_done = bin_new_label(c);
    bin_cmp_imm0(c, 3);
    bin_bcond(c, CC_LT, disc_done);
    bin_imm(c, 15, 8192);
    bin_cmp_reg(c, 3, 15);
    size_t disc_r_ok = bin_new_label(c);
    bin_bcond(c, CC_LE, disc_r_ok);
    bin_mov_reg(c, 3, 15);
    bin_str_off(c, 3, 31, 24);
    bin_set_label(c, disc_r_ok);
    /* x0 at 40, y0 48, x1 56, y1 64, yy 72, xx 80 */
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 31, 24);
    bin_sub_reg(c, 1, 1, 3);
    bin_cmp_imm0(c, 1);
    size_t disc_x0 = bin_new_label(c);
    bin_bcond(c, CC_GE, disc_x0);
    bin_movz(c, 1, 0, 0);
    bin_set_label(c, disc_x0);
    bin_str_off(c, 1, 31, 40);
    bin_ldr_off(c, 2, 31, 16);
    bin_sub_reg(c, 2, 2, 3);
    bin_cmp_imm0(c, 2);
    size_t disc_y0 = bin_new_label(c);
    bin_bcond(c, CC_GE, disc_y0);
    bin_movz(c, 2, 0, 0);
    bin_set_label(c, disc_y0);
    bin_str_off(c, 2, 31, 48);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_reg(c, 1, 1, 3);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, 8);
    bin_sub_imm(c, 4, 4, 1);
    bin_cmp_reg(c, 1, 4);
    size_t disc_x1 = bin_new_label(c);
    bin_bcond(c, CC_LE, disc_x1);
    bin_mov_reg(c, 1, 4);
    bin_set_label(c, disc_x1);
    bin_str_off(c, 1, 31, 56);
    bin_ldr_off(c, 2, 31, 16);
    bin_add_reg(c, 2, 2, 3);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 5, 0, 16);
    bin_sub_imm(c, 5, 5, 1);
    bin_cmp_reg(c, 2, 5);
    size_t disc_y1 = bin_new_label(c);
    bin_bcond(c, CC_LE, disc_y1);
    bin_mov_reg(c, 2, 5);
    bin_set_label(c, disc_y1);
    bin_str_off(c, 2, 31, 64);
    bin_ldr_off(c, 2, 31, 48);
    bin_str_off(c, 2, 31, 72);
    size_t disc_y_loop = bin_new_label(c);
    size_t disc_x_loop = bin_new_label(c);
    bin_set_label(c, disc_y_loop);
    bin_ldr_off(c, 2, 31, 72);
    bin_ldr_off(c, 5, 31, 64);
    bin_cmp_reg(c, 2, 5);
    bin_bcond(c, CC_GT, disc_done);
    bin_ldr_off(c, 1, 31, 40);
    bin_str_off(c, 1, 31, 80);
    bin_set_label(c, disc_x_loop);
    bin_ldr_off(c, 1, 31, 80);
    bin_ldr_off(c, 4, 31, 56);
    bin_cmp_reg(c, 1, 4);
    size_t disc_x_done = bin_new_label(c);
    bin_bcond(c, CC_GT, disc_x_done);
    bin_ldr_off(c, 3, 31, 8);
    bin_sub_reg(c, 3, 1, 3);
    bin_mul_reg(c, 3, 3, 3);
    bin_ldr_off(c, 2, 31, 72);
    bin_ldr_off(c, 5, 31, 16);
    bin_sub_reg(c, 5, 2, 5);
    bin_mul_reg(c, 5, 5, 5);
    bin_add_reg(c, 3, 3, 5);
    bin_ldr_off(c, 6, 31, 24);
    bin_mul_reg(c, 6, 6, 6);
    bin_cmp_reg(c, 3, 6);
    size_t disc_next = bin_new_label(c);
    bin_bcond(c, CC_GT, disc_next);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 80);
    bin_ldr_off(c, 2, 31, 72);
    bin_ldr_off(c, 3, 31, 32);
    bin_bl(c, gfx[GFX_PUT]);
    bin_set_label(c, disc_next);
    bin_ldr_off(c, 1, 31, 80);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 80);
    bin_b(c, disc_x_loop);
    bin_set_label(c, disc_x_done);
    bin_ldr_off(c, 2, 31, 72);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 31, 72);
    bin_b(c, disc_y_loop);
    bin_set_label(c, disc_done);
    bin_add_imm(c, 31, 31, 128);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* get(x0 fb, x1 x, x2 y) -> color or -1 outside */
    bin_set_label(c, gfx[GFX_GET]);
    size_t get_out = bin_new_label(c);
    bin_cmp_imm0(c, 1);
    bin_bcond(c, CC_LT, get_out);
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LT, get_out);
    bin_ldr_off(c, 4, 0, 8);
    bin_cmp_reg(c, 1, 4);
    bin_bcond(c, CC_GE, get_out);
    bin_ldr_off(c, 5, 0, 16);
    bin_cmp_reg(c, 2, 5);
    bin_bcond(c, CC_GE, get_out);
    bin_mul_reg(c, 6, 2, 4);
    bin_add_reg(c, 6, 6, 1);
    bin_movz(c, 7, 3, 0);
    bin_mul_reg(c, 6, 6, 7);
    bin_add_imm(c, 6, 6, 32);
    bin_add_reg(c, 6, 0, 6);
    bin_ldrb_off(c, 0, 6, 0);
    bin_lsl_imm(c, 0, 0, 16);
    bin_ldrb_off(c, 7, 6, 1);
    bin_lsl_imm(c, 7, 7, 8);
    bin_orr_reg(c, 0, 0, 7);
    bin_ldrb_off(c, 7, 6, 2);
    bin_orr_reg(c, 0, 0, 7);
    bin_ret(c);
    bin_set_label(c, get_out);
    bin_word(c, 0x92800000u | 0u);        /* mov x0, #-1 */
    bin_ret(c);

    /* blit(x0 dst, x1 src, x2 dx, x3 dy): borrow source. */
    bin_set_label(c, gfx[GFX_BLIT]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 96);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_gfx_clamp(c, 2);
    bin_str_off(c, 2, 31, 16);
    bin_gfx_clamp(c, 3);
    bin_str_off(c, 3, 31, 24);
    bin_str_off(c, 31, 31, 32);           /* yy */
    size_t blit_y = bin_new_label(c);
    size_t blit_x = bin_new_label(c);
    size_t blit_done = bin_new_label(c);
    bin_set_label(c, blit_y);
    bin_ldr_off(c, 2, 31, 32);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 1, 16);
    bin_cmp_reg(c, 2, 3);
    bin_bcond(c, CC_GE, blit_done);
    bin_str_off(c, 31, 31, 40);           /* xx */
    bin_set_label(c, blit_x);
    bin_ldr_off(c, 4, 31, 40);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 1, 8);
    bin_cmp_reg(c, 4, 3);
    size_t blit_x_done = bin_new_label(c);
    bin_bcond(c, CC_GE, blit_x_done);
    /* color from source pixel */
    bin_ldr_off(c, 2, 31, 32);
    bin_mul_reg(c, 5, 2, 3);
    bin_add_reg(c, 5, 5, 4);
    bin_movz(c, 6, 3, 0);
    bin_mul_reg(c, 5, 5, 6);
    bin_add_imm(c, 5, 5, 32);
    bin_add_reg(c, 5, 1, 5);
    bin_ldrb_off(c, 6, 5, 0);
    bin_lsl_imm(c, 6, 6, 16);
    bin_ldrb_off(c, 7, 5, 1);
    bin_lsl_imm(c, 7, 7, 8);
    bin_orr_reg(c, 6, 6, 7);
    bin_ldrb_off(c, 7, 5, 2);
    bin_orr_reg(c, 3, 6, 7);             /* color */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 4, 31, 40);
    bin_add_reg(c, 1, 1, 4);
    bin_ldr_off(c, 2, 31, 24);
    bin_ldr_off(c, 4, 31, 32);
    bin_add_reg(c, 2, 2, 4);
    bin_bl(c, gfx[GFX_PUT]);
    bin_ldr_off(c, 4, 31, 40);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 31, 40);
    bin_b(c, blit_x);
    bin_set_label(c, blit_x_done);
    bin_ldr_off(c, 2, 31, 32);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 31, 32);
    bin_b(c, blit_y);
    bin_set_label(c, blit_done);
    bin_add_imm(c, 31, 31, 96);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);

    /* save(x0 fb, x1 path string) -> ok. Opens through the
       confined file open, writes the PPM header and pixels,
       closes exactly once. Dummy framebuffers fail. */
    bin_set_label(c, gfx[GFX_SAVE]);
    bin_stp_pre(c, 29, 30);
    bin_mov_reg(c, 29, 31);
    bin_sub_imm(c, 31, 31, 192);
    bin_str_off(c, 0, 31, 0);             /* fb */
    bin_str_off(c, 1, 31, 8);             /* path */
    bin_str_off(c, 31, 31, 16);           /* ok */
    bin_ldr_off(c, 2, 0, 8);
    size_t save_done = bin_new_label(c);
    bin_cbz(c, 2, save_done);
    bin_mov_reg(c, 0, 1);
    bin_movz(c, 1, 1, 0);                 /* write mode */
    bin_bl(c, io[IO_FILE_OPEN]);
    bin_str_off(c, 0, 31, 24);            /* file */
    size_t save_close = bin_new_label(c);
    bin_cbz(c, 1, save_close);
    /* header at sp+96: P6\n<w> <h>\n255\n */
    bin_add_imm(c, 2, 31, 96);
    bin_movz(c, 3, 'P', 0);
    bin_strb_off(c, 3, 2, 0);
    bin_movz(c, 3, '6', 0);
    bin_strb_off(c, 3, 2, 1);
    bin_movz(c, 3, 10, 0);
    bin_strb_off(c, 3, 2, 2);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 8);
    bin_add_imm(c, 1, 31, 99);
    bin_bl(c, heap[HEAP_INT_FORMAT]);
    bin_add_imm(c, 2, 31, 99);
    bin_add_reg(c, 2, 2, 0);
    bin_movz(c, 3, 32, 0);
    bin_strb_off(c, 3, 2, 0);
    bin_add_imm(c, 2, 2, 1);
    bin_str_off(c, 2, 31, 32);            /* cursor */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 16);
    bin_ldr_off(c, 1, 31, 32);
    bin_bl(c, heap[HEAP_INT_FORMAT]);
    bin_ldr_off(c, 2, 31, 32);
    bin_add_reg(c, 2, 2, 0);
    bin_movz(c, 3, 10, 0);
    bin_strb_off(c, 3, 2, 0);
    bin_movz(c, 3, '2', 0);
    bin_strb_off(c, 3, 2, 1);
    bin_movz(c, 3, '5', 0);
    bin_strb_off(c, 3, 2, 2);
    bin_strb_off(c, 3, 2, 3);
    bin_movz(c, 3, 10, 0);
    bin_strb_off(c, 3, 2, 4);
    bin_add_imm(c, 2, 2, 5);
    bin_add_imm(c, 3, 31, 96);
    bin_sub_reg(c, 2, 2, 3);
    bin_str_off(c, 2, 31, 40);            /* header length */
    /* write header, then pixels: locals 48 buf, 56 len, 64 off */
    bin_add_imm(c, 2, 31, 96);
    bin_str_off(c, 2, 31, 48);
    bin_ldr_off(c, 2, 31, 40);
    bin_str_off(c, 2, 31, 56);
    bin_movz(c, 2, 0, 0);
    bin_str_off(c, 2, 31, 64);            /* phase */
    size_t save_write = bin_new_label(c);
    size_t save_next = bin_new_label(c);
    size_t save_fail = bin_new_label(c);
    bin_set_label(c, save_write);
    bin_str_off(c, 31, 31, 72);           /* offset */
    size_t save_loop = bin_new_label(c);
    bin_set_label(c, save_loop);
    bin_ldr_off(c, 2, 31, 72);
    bin_ldr_off(c, 3, 31, 56);
    bin_cmp_reg(c, 2, 3);
    bin_bcond(c, CC_HS, save_next);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 0, 0, 0);              /* fd */
    bin_ldr_off(c, 1, 31, 48);
    bin_add_reg(c, 1, 1, 2);
    bin_sub_reg(c, 2, 3, 2);
    bin_syscall(c, macos, 64, 4);         /* write */
    bin_syscall_eintr(c, macos, save_loop);
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LE, save_fail);
    bin_ldr_off(c, 2, 31, 72);
    bin_add_reg(c, 2, 2, 0);
    bin_str_off(c, 2, 31, 72);
    bin_b(c, save_loop);
    bin_set_label(c, save_next);
    bin_ldr_off(c, 2, 31, 64);
    size_t save_ok = bin_new_label(c);
    bin_cbnz(c, 2, save_ok);
    bin_movz(c, 2, 1, 0);
    bin_str_off(c, 2, 31, 64);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 2, 0, 32);
    bin_str_off(c, 2, 31, 48);
    bin_ldr_off(c, 2, 0, 0);
    bin_movz(c, 3, 3, 0);
    bin_mul_reg(c, 2, 2, 3);
    bin_str_off(c, 2, 31, 56);
    bin_b(c, save_write);
    bin_set_label(c, save_ok);
    bin_movz(c, 2, 1, 0);
    bin_str_off(c, 2, 31, 16);
    bin_b(c, save_close);
    bin_set_label(c, save_fail);
    bin_set_label(c, save_close);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, io[IO_FILE_CLOSE]);
    bin_ldr_off(c, 2, 31, 16);
    bin_and_reg(c, 0, 0, 2);
    bin_str_off(c, 0, 31, 16);
    bin_set_label(c, save_done);
    bin_ldr_off(c, 0, 31, 16);
    bin_add_imm(c, 31, 31, 192);
    bin_ldp_post(c, 29, 30);
    bin_ret(c);
}



/* ------------------------------------------------------------------ */
/* Native Mac window binding (iteration 19).                          */
/*                                                                    */
/* A window-using macos-arm64 binary is the only Mach-O Machina       */
/* writes with a library binding: LC_LOAD_DYLIB libSystem, a __DATA   */
/* segment holding two GOT slots and the window globals, and an       */
/* LC_DYLD_INFO_ONLY bind stream that binds exactly _dlopen and       */
/* _dlsym. The emitted runtime below mirrors the interpreter window   */
/* code: it dlopens AppKit, CoreGraphics, and libobjc from fixed      */
/* system paths, resolves every symbol with a check, builds a         */
/* runtime NSView subclass whose drawRect is emitted code, pumps      */
/* events, queues keys with the same mapping, and returns a dummy     */
/* window with ok false on any failure. It never crashes on a         */
/* missing framework or symbol.                                       */
/*                                                                    */
/* ABI care: objc_msgSend is called with the exact argument shape     */
/* of each message. NSRect travels in d0-d3, BOOL is a signed char    */
/* in the low byte of its register, keyCode is an unsigned short.     */
/* Every helper keeps the stack 16-byte aligned at external calls     */
/* and preserves x19-x22, x29, and the value stack; an outside call   */
/* clobbers caller-saved registers only.                              */
/*                                                                    */
/* The window value is a heap object: [width][height][dummy][kind     */
/* 11], then ns_window, ns_view, closed, and the RGBX pixel buffer    */
/* inline. Dropping it closes exactly once, including inside a        */
/* record, through the heap drop dispatch.                            */
/* ------------------------------------------------------------------ */

/* __DATA globals offsets. The first two slots are the GOT entries
   dyld binds; the rest start zero and hold resolved pointers,
   classes, the app, the delegate, the one open window, and the
   64-key queue. */
enum { WG_GOT_DLOPEN = 0, WG_GOT_DLSYM = 8, WG_TRIED = 16,
       WG_OK = 24, WG_GET_CLASS = 32, WG_SEL = 40, WG_MSG = 48,
       WG_ALLOC_PAIR = 56, WG_ADD_METHOD = 64,
       WG_REGISTER_PAIR = 72, WG_CG_SPACE = 80,
       WG_CG_PROVIDER = 88, WG_CG_IMAGE = 96,
       WG_CG_IMAGE_REL = 104, WG_CG_PROVIDER_REL = 112,
       WG_CG_SPACE_REL = 120, WG_CG_DRAW = 128, WG_USLEEP = 136,
       WG_CLS_APP = 144, WG_CLS_WIN = 152, WG_CLS_VIEW = 160,
       WG_CLS_OBJ = 168, WG_CLS_STR = 176, WG_CLS_DATE = 184,
       WG_CLS_GCTX = 192, WG_CLS_POOL = 200, WG_CLS_MVIEW = 208,
       WG_CLS_MDELEGATE = 216, WG_APP = 224, WG_DELEGATE = 232,
       WG_LAUNCHED = 240, WG_OPEN_WIN = 248, WG_KEY_HEAD = 256,
       WG_KEY_TAIL = 264, WG_KEYS = 272,
       WG_GLOBALS_SIZE = 272 + 64 * 8 };

/* Read-only strings for the window runtime, appended to the data
   labels only for window-using Mac binaries, so non-window Mac
   programs keep their exact byte layout. */
enum { WS_PATH_APPKIT = 0, WS_PATH_CG, WS_PATH_OBJC,
       WS_SYM_GET_CLASS, WS_SYM_SEL, WS_SYM_MSG_SEND,
       WS_SYM_ALLOC_PAIR, WS_SYM_ADD_METHOD, WS_SYM_REGISTER_PAIR,
       WS_SYM_CG_SPACE, WS_SYM_CG_PROVIDER, WS_SYM_CG_IMAGE,
       WS_SYM_CG_IMAGE_REL, WS_SYM_CG_PROVIDER_REL,
       WS_SYM_CG_SPACE_REL, WS_SYM_CG_DRAW, WS_SYM_USLEEP,
       WS_CLS_NSAPP, WS_CLS_NSWIN, WS_CLS_NSVIEW, WS_CLS_NSOBJ,
       WS_CLS_NSSTR, WS_CLS_NSDATE, WS_CLS_NSGCTX, WS_CLS_NSPOOL,
       WS_CLS_MVIEW, WS_CLS_MDELEGATE,
       WS_SEL_DRAWRECT, WS_SEL_SHOULD_CLOSE, WS_SEL_SHARED_APP,
       WS_SEL_SET_POLICY, WS_SEL_FINISH_LAUNCH, WS_SEL_ACTIVATE,
       WS_SEL_ALLOC, WS_SEL_INIT, WS_SEL_DRAIN, WS_SEL_STRING_UTF8,
       WS_SEL_DISTANT_PAST, WS_SEL_NEXT_EVENT, WS_SEL_TYPE,
       WS_SEL_KEYCODE, WS_SEL_SEND_EVENT, WS_SEL_INIT_RECT,
       WS_SEL_SET_RELEASED, WS_SEL_SET_TITLE, WS_SEL_SET_DELEGATE,
       WS_SEL_INIT_FRAME, WS_SEL_SET_CONTENT, WS_SEL_RELEASE,
       WS_SEL_MAKE_KEY, WS_SEL_ORDER_OUT, WS_SEL_IS_VISIBLE,
       WS_SEL_IS_MINI, WS_SEL_BOUNDS, WS_SEL_CURRENT_CONTEXT,
       WS_SEL_CGCONTEXT, WS_SEL_SET_NEEDS_DISPLAY,
       WS_SEL_DISPLAY_IF_NEEDED,
       WS_RUNLOOP_MODE, WS_TYPE_DRAWRECT, WS_TYPE_SHOULD_CLOSE,
       WS_COUNT };
static const char *const win_strings[WS_COUNT] = {
    "/System/Library/Frameworks/AppKit.framework/AppKit",
    "/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics",
    "/usr/lib/libobjc.A.dylib",
    "objc_getClass", "sel_registerName", "objc_msgSend",
    "objc_allocateClassPair", "class_addMethod",
    "objc_registerClassPair",
    "CGColorSpaceCreateDeviceRGB", "CGDataProviderCreateWithData",
    "CGImageCreate", "CGImageRelease", "CGDataProviderRelease",
    "CGColorSpaceRelease", "CGContextDrawImage", "usleep",
    "NSApplication", "NSWindow", "NSView", "NSObject", "NSString",
    "NSDate", "NSGraphicsContext", "NSAutoreleasePool",
    "MachinaWindowView", "MachinaWindowDelegate",
    "drawRect:", "windowShouldClose:", "sharedApplication",
    "setActivationPolicy:", "finishLaunching",
    "activateIgnoringOtherApps:", "alloc", "init", "drain",
    "stringWithUTF8String:", "distantPast",
    "nextEventMatchingMask:untilDate:inMode:dequeue:", "type",
    "keyCode", "sendEvent:",
    "initWithContentRect:styleMask:backing:defer:",
    "setReleasedWhenClosed:", "setTitle:", "setDelegate:",
    "initWithFrame:", "setContentView:", "release",
    "makeKeyAndOrderFront:", "orderOut:", "isVisible",
    "isMiniaturized", "bounds", "currentContext", "CGContext",
    "setNeedsDisplay:", "displayIfNeeded",
    "kCFRunLoopDefaultMode",
    "v@:{CGRect={CGPoint=dd}{CGSize=dd}}", "c@:@"
};

/* Read-only strings for the Linux window runtime, appended
   only for window-using Linux binaries. */
enum { LS_PATH = 0, LS_WM_PROTOCOLS, LS_WM_DELETE, LS_DISPLAY,
       LS_COUNT };
static const char *const linux_win_strings[LS_COUNT] = {
    "/tmp/.X11-unix/X", "WM_PROTOCOLS", "WM_DELETE_WINDOW",
    "DISPLAY="
};

static void bin_emit_window(BinCode *c, const size_t *heap,
                            const size_t *win, size_t win_str_base) {
#define WSTR(rd, idx) bin_adr_data(c, rd, win_str_base + (idx))
#define WLOAD(rd, off) do { bin_adrp_globals(c, 16); \
    bin_ldr_off(c, rd, 16, off); } while (0)
#define WSTORE(rs, off) do { bin_adrp_globals(c, 16); \
    bin_str_off(c, rs, 16, off); } while (0)
#define WCALL(off) do { bin_adrp_globals(c, 16); \
    bin_ldr_off(c, 16, 16, off); bin_blr(c, 16); } while (0)
#define WFRAME(n) do { bin_stp_pre(c, 29, 30); \
    bin_mov_reg(c, 29, 31); bin_sub_imm(c, 31, 31, n); } while (0)
#define WRET(n) do { bin_add_imm(c, 31, 31, n); \
    bin_ldp_post(c, 29, 30); bin_ret(c); } while (0)

    /* sel(x0 name) -> selector. */
    bin_set_label(c, win[WIN_SEL]);
    WFRAME(16);
    WCALL(WG_SEL);
    WRET(16);

    /* msg_id(x0 object, x1 selector name) -> id. The void form is
       the same code; callers ignore the result. */
    bin_set_label(c, win[WIN_MSG_ID]);
    bin_set_label(c, win[WIN_MSG_VOID]);
    WFRAME(32);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 0, 31, 8);
    bin_bl(c, win[WIN_SEL]);
    bin_mov_reg(c, 1, 0);
    bin_ldr_off(c, 0, 31, 0);
    WCALL(WG_MSG);
    WRET(32);

    /* msg_void_id(x0 object, x1 selector name, x2 argument) -> id.
       A BOOL argument rides in the low byte of x2, same shape. */
    bin_set_label(c, win[WIN_MSG_VOID_ID]);
    bin_set_label(c, win[WIN_MSG_VOID_BOOL]);
    WFRAME(32);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_ldr_off(c, 0, 31, 8);
    bin_bl(c, win[WIN_SEL]);
    bin_mov_reg(c, 1, 0);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 31, 16);
    WCALL(WG_MSG);
    WRET(32);

    /* msg_bool(x0 object, x1 selector name) -> 0 or 1. BOOL is a
       signed char, so sign-extend before testing. */
    bin_set_label(c, win[WIN_MSG_BOOL]);
    WFRAME(16);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_sxtb(c, 0, 0);
    bin_cmp_imm0(c, 0);
    bin_cset(c, 0, CC_NE);
    WRET(16);

    /* string(x0 utf8) -> NSString. */
    bin_set_label(c, win[WIN_STRING]);
    WFRAME(32);
    bin_str_off(c, 0, 31, 0);
    WLOAD(0, WG_CLS_STR);
    WSTR(1, WS_SEL_STRING_UTF8);
    bin_ldr_off(c, 2, 31, 0);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    WRET(32);

    /* pool_new() -> NSAutoreleasePool or null. */
    bin_set_label(c, win[WIN_POOL_NEW]);
    WFRAME(32);
    WLOAD(0, WG_CLS_POOL);
    WSTR(1, WS_SEL_ALLOC);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_str_off(c, 0, 31, 0);
    size_t pool_done = bin_new_label(c);
    bin_cbz(c, 0, pool_done);
    WSTR(1, WS_SEL_INIT);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_str_off(c, 0, 31, 0);
    bin_set_label(c, pool_done);
    bin_ldr_off(c, 0, 31, 0);
    WRET(32);

    /* pool_drain(x0 pool). Null is a no-op. */
    bin_set_label(c, win[WIN_POOL_DRAIN]);
    size_t drain_done = bin_new_label(c);
    bin_cbz(c, 0, drain_done);
    WFRAME(16);
    WSTR(1, WS_SEL_DRAIN);
    bin_bl(c, win[WIN_MSG_VOID]);
    WRET(16);
    bin_set_label(c, drain_done);
    bin_ret(c);

    /* enqueue(x0 key): the 64-key ring drops the newest key when
       full, exactly like the interpreter. Leaf, no calls. */
    bin_set_label(c, win[WIN_ENQUEUE]);
    bin_adrp_globals(c, 16);
    bin_ldr_off(c, 1, 16, WG_KEY_HEAD);
    bin_ldr_off(c, 2, 16, WG_KEY_TAIL);
    bin_add_imm(c, 3, 2, 1);
    bin_and_mask(c, 3, 3, 6);
    bin_cmp_reg(c, 3, 1);
    size_t enq_done = bin_new_label(c);
    bin_bcond(c, CC_EQ, enq_done);
    bin_add_imm(c, 4, 16, WG_KEYS);
    bin_lsl_imm(c, 5, 2, 3);
    bin_add_reg(c, 4, 4, 5);
    bin_str_off(c, 0, 4, 0);
    bin_str_off(c, 3, 16, WG_KEY_TAIL);
    bin_set_label(c, enq_done);
    bin_ret(c);

    /* map_key(x0 macOS keyCode) -> Machina key number. Same table
       as the interpreter: escape 27, return 13, tab 9, backspace
       8, space 32, arrows 1001 to 1004, letters and digits as
       lowercase ASCII, anything else 0. */
    bin_set_label(c, win[WIN_MAP_KEY]);
    {
        static const struct { int code; int key; } key_map[] = {
            {53, 27}, {36, 13}, {76, 13}, {48, 9}, {51, 8},
            {49, 32}, {123, 1001}, {124, 1002}, {126, 1003},
            {125, 1004},
            {0, 'a'}, {11, 'b'}, {8, 'c'}, {2, 'd'}, {14, 'e'},
            {3, 'f'}, {5, 'g'}, {4, 'h'}, {34, 'i'}, {38, 'j'},
            {40, 'k'}, {37, 'l'}, {46, 'm'}, {45, 'n'}, {31, 'o'},
            {35, 'p'}, {12, 'q'}, {15, 'r'}, {1, 's'}, {17, 't'},
            {32, 'u'}, {9, 'v'}, {13, 'w'}, {7, 'x'}, {16, 'y'},
            {6, 'z'},
            {18, '1'}, {19, '2'}, {20, '3'}, {21, '4'}, {23, '5'},
            {22, '6'}, {26, '7'}, {28, '8'}, {25, '9'}, {29, '0'}
        };
        for (size_t i = 0; i < sizeof(key_map) / sizeof(key_map[0]);
             i++) {
            size_t next = bin_new_label(c);
            bin_cmp_imm(c, 0, key_map[i].code);
            bin_bcond(c, CC_NE, next);
            bin_imm(c, 0, (uint64_t)key_map[i].key);
            bin_ret(c);
            bin_set_label(c, next);
        }
        bin_movz(c, 0, 0, 0);
        bin_ret(c);
    }

    /* windowShouldClose: (self, _cmd, sender) -> BOOL true. The
       delegate only records the close; present and poll report
       it, and close or drop tears the window down. */
    bin_set_label(c, win[WIN_SHOULD_CLOSE]);
    WLOAD(1, WG_OPEN_WIN);
    size_t should_done = bin_new_label(c);
    bin_cbz(c, 1, should_done);
    bin_movz(c, 2, 1, 0);
    bin_str_off(c, 2, 1, 56);             /* closed */
    bin_set_label(c, should_done);
    bin_movz(c, 0, 1, 0);
    bin_ret(c);

    /* drawRect: (self, _cmd, dirty NSRect in d0-d3). Draws the
       open window pixel buffer as a CGImage into the view bounds,
       row 0 at the top, scaled by AppKit including Retina. */
    bin_set_label(c, win[WIN_DRAW_RECT]);
    WFRAME(192);
    bin_str_off(c, 0, 31, 32);            /* self */
    bin_str_off(c, 31, 31, 112);
    bin_str_off(c, 31, 31, 120);
    bin_str_off(c, 31, 31, 128);
    bin_str_off(c, 31, 31, 136);
    bin_str_d_off(c, 0, 31, 48);          /* dirty rect */
    bin_str_d_off(c, 1, 31, 56);
    bin_str_d_off(c, 2, 31, 64);
    bin_str_d_off(c, 3, 31, 72);
    size_t draw_done = bin_new_label(c);
    WLOAD(1, WG_OPEN_WIN);
    bin_str_off(c, 1, 31, 40);            /* win */
    bin_cbz(c, 1, draw_done);
    bin_ldr_off(c, 2, 1, 16);             /* dummy */
    bin_cbnz(c, 2, draw_done);
    bin_ldr_off(c, 2, 1, 0);              /* width */
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LE, draw_done);
    bin_ldr_off(c, 2, 1, 8);              /* height */
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LE, draw_done);
    /* bounds = [self bounds], returned in d0-d3. */
    WSTR(0, WS_SEL_BOUNDS);
    bin_bl(c, win[WIN_SEL]);
    bin_mov_reg(c, 1, 0);
    bin_ldr_off(c, 0, 31, 32);
    WCALL(WG_MSG);
    bin_str_d_off(c, 0, 31, 80);          /* bounds */
    bin_str_d_off(c, 1, 31, 88);
    bin_str_d_off(c, 2, 31, 96);
    bin_str_d_off(c, 3, 31, 104);
    size_t draw_bounds_ok = bin_new_label(c);
    size_t draw_bounds_fallback = bin_new_label(c);
    bin_fcmp_d_zero(c, 2);
    bin_bcond(c, CC_LE, draw_bounds_fallback);
    bin_fcmp_d_zero(c, 3);
    bin_bcond(c, CC_GT, draw_bounds_ok);
    bin_set_label(c, draw_bounds_fallback);
    /* Empty bounds: fall back to the dirty rect. */
    bin_ldr_d_off(c, 0, 31, 48);
    bin_ldr_d_off(c, 1, 31, 56);
    bin_ldr_d_off(c, 2, 31, 64);
    bin_ldr_d_off(c, 3, 31, 72);
    bin_str_d_off(c, 0, 31, 80);
    bin_str_d_off(c, 1, 31, 88);
    bin_str_d_off(c, 2, 31, 96);
    bin_str_d_off(c, 3, 31, 104);
    bin_set_label(c, draw_bounds_ok);
    bin_ldr_d_off(c, 2, 31, 96);
    bin_fcmp_d_zero(c, 2);
    bin_bcond(c, CC_LE, draw_done);
    bin_ldr_d_off(c, 3, 31, 104);
    bin_fcmp_d_zero(c, 3);
    bin_bcond(c, CC_LE, draw_done);
    /* cg = [[NSGraphicsContext currentContext] CGContext] */
    WLOAD(0, WG_CLS_GCTX);
    WSTR(1, WS_SEL_CURRENT_CONTEXT);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cbz(c, 0, draw_done);
    WSTR(1, WS_SEL_CGCONTEXT);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cbz(c, 0, draw_done);
    bin_str_off(c, 0, 31, 112);           /* cg */
    WCALL(WG_CG_SPACE);
    bin_str_off(c, 0, 31, 120);           /* space */
    bin_movz(c, 0, 0, 0);
    bin_ldr_off(c, 1, 31, 40);
    bin_add_imm(c, 1, 1, 64);             /* pixels */
    bin_ldr_off(c, 2, 31, 40);
    bin_ldr_off(c, 3, 2, 8);
    bin_ldr_off(c, 2, 2, 0);
    bin_mul_reg(c, 2, 2, 3);
    bin_lsl_imm(c, 2, 2, 2);              /* width*height*4 */
    bin_movz(c, 3, 0, 0);
    WCALL(WG_CG_PROVIDER);
    bin_str_off(c, 0, 31, 128);           /* provider */
    size_t draw_release = bin_new_label(c);
    bin_ldr_off(c, 1, 31, 120);
    bin_cbz(c, 1, draw_release);
    bin_cbz(c, 0, draw_release);
    /* CGImageCreate(width, height, 8, 32, width*4, space,
       kCGImageAlphaNoneSkipLast=5, provider, NULL, true, 0).
       The last three arguments ride on the stack. */
    bin_ldr_off(c, 9, 31, 40);
    bin_ldr_off(c, 0, 9, 0);
    bin_ldr_off(c, 1, 9, 8);
    bin_movz(c, 2, 8, 0);
    bin_movz(c, 3, 32, 0);
    bin_lsl_imm(c, 4, 0, 2);
    bin_ldr_off(c, 5, 31, 120);
    bin_movz(c, 6, 5, 0);
    bin_ldr_off(c, 7, 31, 128);
    bin_str_off(c, 31, 31, 0);
    bin_movz(c, 9, 1, 0);
    bin_str_off(c, 9, 31, 8);
    bin_str_off(c, 31, 31, 16);
    WCALL(WG_CG_IMAGE);
    bin_str_off(c, 0, 31, 136);           /* image */
    bin_cbz(c, 0, draw_release);
    bin_ldr_off(c, 0, 31, 112);
    bin_ldr_d_off(c, 0, 31, 80);
    bin_ldr_d_off(c, 1, 31, 88);
    bin_ldr_d_off(c, 2, 31, 96);
    bin_ldr_d_off(c, 3, 31, 104);
    bin_ldr_off(c, 2, 31, 136);
    WCALL(WG_CG_DRAW);
    bin_set_label(c, draw_release);
    bin_ldr_off(c, 0, 31, 136);
    size_t draw_rel_provider = bin_new_label(c);
    bin_cbz(c, 0, draw_rel_provider);
    WCALL(WG_CG_IMAGE_REL);
    bin_set_label(c, draw_rel_provider);
    bin_ldr_off(c, 0, 31, 128);
    size_t draw_rel_space = bin_new_label(c);
    bin_cbz(c, 0, draw_rel_space);
    WCALL(WG_CG_PROVIDER_REL);
    bin_set_label(c, draw_rel_space);
    bin_ldr_off(c, 0, 31, 120);
    bin_cbz(c, 0, draw_done);
    WCALL(WG_CG_SPACE_REL);
    bin_set_label(c, draw_done);
    WRET(192);

    /* load_api() -> ok. dlopens the three frameworks from fixed
       system paths and resolves every symbol and class with a
       check. Any failure returns false and open gives a dummy. */
    bin_set_label(c, win[WIN_LOAD_API]);
    WFRAME(96);
    size_t api_done = bin_new_label(c);
    size_t api_fail = bin_new_label(c);
    WLOAD(1, WG_TRIED);
    size_t api_load = bin_new_label(c);
    bin_cbz(c, 1, api_load);
    WLOAD(0, WG_OK);
    bin_b(c, api_done);
    bin_set_label(c, api_load);
    bin_movz(c, 1, 1, 0);
    WSTORE(1, WG_TRIED);
    /* dlopen(path, RTLD_NOW|RTLD_GLOBAL = 2|8) for each. */
    {
        static const int paths[3] = {
            WS_PATH_APPKIT, WS_PATH_CG, WS_PATH_OBJC
        };
        for (int i = 0; i < 3; i++) {
            WSTR(0, paths[i]);
            bin_movz(c, 1, 10, 0);
            WCALL(WG_GOT_DLOPEN);
            bin_str_off(c, 0, 31, i * 8);
            bin_cbz(c, 0, api_fail);
        }
    }
    /* Resolve symbols: handle local 16 is libobjc, 8 is
       CoreGraphics. */
    {
        static const struct { int handle; int str; int global; }
        syms[] = {
            {16, WS_SYM_GET_CLASS, WG_GET_CLASS},
            {16, WS_SYM_SEL, WG_SEL},
            {16, WS_SYM_MSG_SEND, WG_MSG},
            {16, WS_SYM_ALLOC_PAIR, WG_ALLOC_PAIR},
            {16, WS_SYM_ADD_METHOD, WG_ADD_METHOD},
            {16, WS_SYM_REGISTER_PAIR, WG_REGISTER_PAIR},
            {8, WS_SYM_CG_SPACE, WG_CG_SPACE},
            {8, WS_SYM_CG_PROVIDER, WG_CG_PROVIDER},
            {8, WS_SYM_CG_IMAGE, WG_CG_IMAGE},
            {8, WS_SYM_CG_IMAGE_REL, WG_CG_IMAGE_REL},
            {8, WS_SYM_CG_PROVIDER_REL, WG_CG_PROVIDER_REL},
            {8, WS_SYM_CG_SPACE_REL, WG_CG_SPACE_REL},
            {8, WS_SYM_CG_DRAW, WG_CG_DRAW}
        };
        for (size_t i = 0; i < sizeof(syms) / sizeof(syms[0]); i++) {
            bin_ldr_off(c, 0, 31, syms[i].handle);
            WSTR(1, syms[i].str);
            WCALL(WG_GOT_DLSYM);
            WSTORE(0, syms[i].global);
            bin_cbz(c, 0, api_fail);
        }
    }
    {
        static const struct { int str; int global; } classes[] = {
            {WS_CLS_NSAPP, WG_CLS_APP}, {WS_CLS_NSWIN, WG_CLS_WIN},
            {WS_CLS_NSVIEW, WG_CLS_VIEW}, {WS_CLS_NSOBJ, WG_CLS_OBJ},
            {WS_CLS_NSSTR, WG_CLS_STR}, {WS_CLS_NSDATE, WG_CLS_DATE},
            {WS_CLS_NSGCTX, WG_CLS_GCTX},
            {WS_CLS_NSPOOL, WG_CLS_POOL}
        };
        for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]);
             i++) {
            WSTR(0, classes[i].str);
            WCALL(WG_GET_CLASS);
            WSTORE(0, classes[i].global);
            bin_cbz(c, 0, api_fail);
        }
    }
    /* Runtime subclasses, created once and reused. The method
       implementations are emitted code in this binary; adr takes
       their address position-independently. */
    {
        static const struct {
            int name; int super_global; int class_global;
            int sel; int imp; int type;
        } subs[2] = {
            {WS_CLS_MVIEW, WG_CLS_VIEW, WG_CLS_MVIEW,
             WS_SEL_DRAWRECT, WIN_DRAW_RECT, WS_TYPE_DRAWRECT},
            {WS_CLS_MDELEGATE, WG_CLS_OBJ, WG_CLS_MDELEGATE,
             WS_SEL_SHOULD_CLOSE, WIN_SHOULD_CLOSE,
             WS_TYPE_SHOULD_CLOSE}
        };
        for (int i = 0; i < 2; i++) {
            size_t have = bin_new_label(c);
            size_t create = bin_new_label(c);
            WSTR(0, subs[i].name);
            WCALL(WG_GET_CLASS);
            bin_str_off(c, 0, 31, 24);
            bin_cbz(c, 0, create);
            bin_b(c, have);
            bin_set_label(c, create);
            WLOAD(0, subs[i].super_global);
            WSTR(1, subs[i].name);
            bin_movz(c, 2, 0, 0);
            WCALL(WG_ALLOC_PAIR);
            bin_str_off(c, 0, 31, 24);
            bin_cbz(c, 0, api_fail);
            WSTR(0, subs[i].sel);
            bin_bl(c, win[WIN_SEL]);
            bin_mov_reg(c, 1, 0);
            bin_ldr_off(c, 0, 31, 24);
            bin_adr_code(c, 2, win[subs[i].imp]);
            WSTR(3, subs[i].type);
            WCALL(WG_ADD_METHOD);
            /* class_addMethod returns BOOL, a signed char. */
            bin_word(c, 0x12001C00u);     /* and w0, w0, #0xff */
            bin_cbz(c, 0, api_fail);
            bin_ldr_off(c, 0, 31, 24);
            WCALL(WG_REGISTER_PAIR);
            bin_set_label(c, have);
            bin_ldr_off(c, 1, 31, 24);
            WSTORE(1, subs[i].class_global);
        }
    }
    bin_movz(c, 1, 1, 0);
    WSTORE(1, WG_OK);
    bin_movz(c, 0, 1, 0);
    bin_b(c, api_done);
    bin_set_label(c, api_fail);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, api_done);
    WRET(96);

    /* pump(x0 win): drain pending AppKit events without blocking.
       Key-down events queue their mapped key and are consumed;
       every other event goes to the application. */
    bin_set_label(c, win[WIN_PUMP]);
    WFRAME(96);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 31, 31, 8);            /* pool */
    size_t pump_done = bin_new_label(c);
    WLOAD(1, WG_APP);
    bin_cbz(c, 1, pump_done);
    bin_bl(c, win[WIN_POOL_NEW]);
    bin_str_off(c, 0, 31, 8);             /* pool */
    WSTR(0, WS_RUNLOOP_MODE);
    bin_bl(c, win[WIN_STRING]);
    bin_str_off(c, 0, 31, 16);            /* mode */
    bin_str_off(c, 31, 31, 32);           /* i */
    size_t pump_loop = bin_new_label(c);
    bin_set_label(c, pump_loop);
    bin_ldr_off(c, 1, 31, 32);
    bin_cmp_imm(c, 1, 64);
    bin_bcond(c, CC_HS, pump_done);
    WLOAD(0, WG_CLS_DATE);
    WSTR(1, WS_SEL_DISTANT_PAST);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_str_off(c, 0, 31, 40);            /* past */
    WSTR(0, WS_SEL_NEXT_EVENT);
    bin_bl(c, win[WIN_SEL]);
    bin_mov_reg(c, 1, 0);
    WLOAD(0, WG_APP);
    bin_word(c, 0x92800002u);             /* mov x2, #-1: any mask */
    bin_ldr_off(c, 3, 31, 40);
    bin_ldr_off(c, 4, 31, 16);
    bin_movz(c, 5, 1, 0);                 /* dequeue */
    WCALL(WG_MSG);
    bin_str_off(c, 0, 31, 24);            /* event */
    bin_cbz(c, 0, pump_done);
    WSTR(1, WS_SEL_TYPE);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cmp_imm(c, 0, 10);                /* keyDown */
    size_t pump_send = bin_new_label(c);
    bin_bcond(c, CC_NE, pump_send);
    bin_ldr_off(c, 0, 31, 24);
    WSTR(1, WS_SEL_KEYCODE);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_uxth(c, 0, 0);
    bin_bl(c, win[WIN_MAP_KEY]);
    bin_bl(c, win[WIN_ENQUEUE]);
    size_t pump_next = bin_new_label(c);
    bin_b(c, pump_next);
    bin_set_label(c, pump_send);
    WLOAD(0, WG_APP);
    WSTR(1, WS_SEL_SEND_EVENT);
    bin_ldr_off(c, 2, 31, 24);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_set_label(c, pump_next);
    bin_ldr_off(c, 1, 31, 32);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 32);
    bin_b(c, pump_loop);
    bin_set_label(c, pump_done);
    bin_ldr_off(c, 0, 31, 8);
    bin_bl(c, win[WIN_POOL_DRAIN]);
    WRET(96);

    /* refresh(x0 win): the user closing the window also shows as
       neither visible nor miniaturized. */
    bin_set_label(c, win[WIN_REFRESH]);
    WFRAME(64);
    bin_str_off(c, 0, 31, 0);
    size_t refresh_done = bin_new_label(c);
    bin_cbz(c, 0, refresh_done);
    bin_ldr_off(c, 1, 0, 32);             /* ns_window */
    bin_cbz(c, 1, refresh_done);
    bin_ldr_off(c, 1, 0, 56);             /* closed */
    bin_cbnz(c, 1, refresh_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 32);
    WSTR(1, WS_SEL_IS_VISIBLE);
    bin_bl(c, win[WIN_MSG_BOOL]);
    bin_str_off(c, 0, 31, 8);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 32);
    WSTR(1, WS_SEL_IS_MINI);
    bin_bl(c, win[WIN_MSG_BOOL]);
    bin_ldr_off(c, 1, 31, 8);
    bin_orr_reg(c, 0, 0, 1);
    bin_cbnz(c, 0, refresh_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_movz(c, 1, 1, 0);
    bin_str_off(c, 1, 0, 56);
    bin_set_label(c, refresh_done);
    WRET(64);

    /* destroy_ns(x0 win): tear down the AppKit window exactly
       once. The heap object itself is freed by the caller. */
    bin_set_label(c, win[WIN_DESTROY_NS]);
    WFRAME(64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 31, 31, 8);            /* pool */
    size_t destroy_done = bin_new_label(c);
    bin_cbz(c, 0, destroy_done);
    bin_ldr_off(c, 1, 0, 32);
    bin_cbz(c, 1, destroy_done);
    bin_str_off(c, 1, 31, 16);            /* ns */
    bin_bl(c, win[WIN_POOL_NEW]);
    bin_str_off(c, 0, 31, 8);
    bin_ldr_off(c, 0, 31, 0);
    bin_str_off(c, 31, 0, 32);
    bin_str_off(c, 31, 0, 40);
    WLOAD(1, WG_OPEN_WIN);
    bin_cmp_reg(c, 1, 0);
    size_t destroy_keep = bin_new_label(c);
    bin_bcond(c, CC_NE, destroy_keep);
    bin_movz(c, 1, 0, 0);
    WSTORE(1, WG_OPEN_WIN);
    bin_set_label(c, destroy_keep);
    bin_ldr_off(c, 0, 31, 16);
    WSTR(1, WS_SEL_SET_DELEGATE);
    bin_movz(c, 2, 0, 0);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_ldr_off(c, 0, 31, 16);
    WSTR(1, WS_SEL_ORDER_OUT);
    bin_movz(c, 2, 0, 0);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_ldr_off(c, 0, 31, 16);
    WSTR(1, WS_SEL_RELEASE);
    bin_bl(c, win[WIN_MSG_VOID]);
    bin_set_label(c, destroy_done);
    bin_ldr_off(c, 0, 31, 8);
    bin_bl(c, win[WIN_POOL_DRAIN]);
    WRET(64);

    /* drop(x0 window): close exactly once, then free. Reached
       from the heap drop dispatch, records included. */
    bin_set_label(c, win[WIN_DROP]);
    WFRAME(32);
    bin_str_off(c, 0, 31, 0);
    size_t drop_done = bin_new_label(c);
    bin_cbz(c, 0, drop_done);
    bin_bl(c, win[WIN_DESTROY_NS]);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, drop_done);
    WRET(32);

    /* close(x0 window) -> true. Closing a dummy succeeds. */
    bin_set_label(c, win[WIN_CLOSE]);
    WFRAME(16);
    bin_bl(c, win[WIN_DROP]);
    bin_movz(c, 0, 1, 0);
    WRET(16);

    /* open(x0 title string, x1 width, x2 height) -> x0 window,
       x1 ok. One window at a time; a refused size, a second
       window, or any AppKit failure returns a dummy and false.
       The allocation counts once, like the interpreter. */
    bin_set_label(c, win[WIN_OPEN]);
    WFRAME(192);
    bin_str_off(c, 0, 31, 0);             /* title */
    bin_str_off(c, 1, 31, 8);             /* width */
    bin_str_off(c, 2, 31, 16);            /* height */
    bin_str_off(c, 31, 31, 32);           /* pool */
    bin_str_off(c, 31, 31, 56);           /* ok */
    size_t open_dummy_alloc = bin_new_label(c);
    size_t open_fail = bin_new_label(c);
    size_t open_dummyize = bin_new_label(c);
    size_t open_done = bin_new_label(c);
    WLOAD(3, WG_OPEN_WIN);
    bin_cbnz(c, 3, open_dummy_alloc);
    bin_cmp_imm(c, 1, 64);
    bin_bcond(c, CC_LT, open_dummy_alloc);
    bin_imm(c, 3, 4096);
    bin_cmp_reg(c, 1, 3);
    bin_bcond(c, CC_GT, open_dummy_alloc);
    bin_cmp_imm(c, 2, 64);
    bin_bcond(c, CC_LT, open_dummy_alloc);
    bin_cmp_reg(c, 2, 3);
    bin_bcond(c, CC_GT, open_dummy_alloc);
    bin_mul_reg(c, 3, 1, 2);
    bin_imm(c, 4, 16777216);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_GT, open_dummy_alloc);
    bin_lsl_imm(c, 3, 3, 2);
    bin_add_imm(c, 3, 3, 64);             /* size */
    bin_str_off(c, 3, 31, 64);
    bin_mov_reg(c, 0, 3);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);            /* win */
    bin_ldr_off(c, 1, 31, 64);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 0);
    bin_ldr_off(c, 1, 31, 16);
    bin_str_off(c, 1, 0, 8);
    bin_movz(c, 1, T_WINDOW, 0);
    bin_str_off(c, 1, 0, 24);
    bin_bl(c, win[WIN_LOAD_API]);
    bin_cbz(c, 0, open_fail);
    bin_bl(c, win[WIN_POOL_NEW]);
    bin_str_off(c, 0, 31, 32);
    WLOAD(1, WG_APP);
    size_t open_have_app = bin_new_label(c);
    bin_cbnz(c, 1, open_have_app);
    WLOAD(0, WG_CLS_APP);
    WSTR(1, WS_SEL_SHARED_APP);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cbz(c, 0, open_fail);
    WSTORE(0, WG_APP);
    WLOAD(0, WG_APP);
    WSTR(1, WS_SEL_SET_POLICY);
    bin_movz(c, 2, 0, 0);                 /* regular app */
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_set_label(c, open_have_app);
    WLOAD(1, WG_LAUNCHED);
    size_t open_launched = bin_new_label(c);
    bin_cbnz(c, 1, open_launched);
    WLOAD(0, WG_APP);
    WSTR(1, WS_SEL_FINISH_LAUNCH);
    bin_bl(c, win[WIN_MSG_VOID]);
    bin_movz(c, 1, 1, 0);
    WSTORE(1, WG_LAUNCHED);
    bin_set_label(c, open_launched);
    WLOAD(0, WG_APP);
    WSTR(1, WS_SEL_ACTIVATE);
    bin_movz(c, 2, 1, 0);
    bin_bl(c, win[WIN_MSG_VOID_BOOL]);
    WLOAD(0, WG_CLS_WIN);
    WSTR(1, WS_SEL_ALLOC);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cbz(c, 0, open_fail);
    bin_str_off(c, 0, 31, 40);            /* ns */
    /* initWithContentRect: origin 100,100, size width x height,
       styleMask 15, backing 2, defer NO. NSRect in d0-d3. */
    WSTR(0, WS_SEL_INIT_RECT);
    bin_bl(c, win[WIN_SEL]);
    bin_mov_reg(c, 1, 0);
    bin_ldr_off(c, 0, 31, 40);
    bin_movz(c, 9, 100, 0);
    bin_scvtf(c, 0, 9);
    bin_scvtf(c, 1, 9);
    bin_ldr_off(c, 9, 31, 8);
    bin_scvtf(c, 2, 9);
    bin_ldr_off(c, 9, 31, 16);
    bin_scvtf(c, 3, 9);
    bin_movz(c, 2, 15, 0);
    bin_movz(c, 3, 2, 0);
    bin_movz(c, 4, 0, 0);
    WCALL(WG_MSG);
    bin_str_off(c, 0, 31, 40);
    bin_cbz(c, 0, open_fail);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 0, 1, 32);             /* win ns_window */
    WSTR(1, WS_SEL_SET_RELEASED);
    bin_movz(c, 2, 0, 0);
    bin_bl(c, win[WIN_MSG_VOID_BOOL]);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 0, 0, 32);             /* title bytes */
    bin_bl(c, win[WIN_STRING]);
    bin_mov_reg(c, 2, 0);
    bin_ldr_off(c, 0, 31, 40);
    WSTR(1, WS_SEL_SET_TITLE);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    WLOAD(1, WG_DELEGATE);
    size_t open_have_delegate = bin_new_label(c);
    bin_cbnz(c, 1, open_have_delegate);
    WLOAD(0, WG_CLS_MDELEGATE);
    WSTR(1, WS_SEL_ALLOC);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cbz(c, 0, open_have_delegate);
    WSTR(1, WS_SEL_INIT);
    bin_bl(c, win[WIN_MSG_ID]);
    WSTORE(0, WG_DELEGATE);
    bin_set_label(c, open_have_delegate);
    WLOAD(2, WG_DELEGATE);
    size_t open_skip_delegate = bin_new_label(c);
    bin_cbz(c, 2, open_skip_delegate);
    bin_ldr_off(c, 0, 31, 40);
    WSTR(1, WS_SEL_SET_DELEGATE);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_set_label(c, open_skip_delegate);
    WLOAD(0, WG_CLS_MVIEW);
    WSTR(1, WS_SEL_ALLOC);
    bin_bl(c, win[WIN_MSG_ID]);
    bin_cbz(c, 0, open_fail);
    bin_str_off(c, 0, 31, 48);            /* view */
    WSTR(0, WS_SEL_INIT_FRAME);
    bin_bl(c, win[WIN_SEL]);
    bin_mov_reg(c, 1, 0);
    bin_ldr_off(c, 0, 31, 48);
    bin_movz(c, 9, 0, 0);
    bin_scvtf(c, 0, 9);
    bin_scvtf(c, 1, 9);
    bin_ldr_off(c, 9, 31, 8);
    bin_scvtf(c, 2, 9);
    bin_ldr_off(c, 9, 31, 16);
    bin_scvtf(c, 3, 9);
    WCALL(WG_MSG);
    bin_str_off(c, 0, 31, 48);
    bin_cbz(c, 0, open_fail);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 0, 1, 40);             /* win ns_view */
    bin_mov_reg(c, 2, 0);
    bin_ldr_off(c, 0, 31, 40);
    WSTR(1, WS_SEL_SET_CONTENT);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_ldr_off(c, 0, 31, 48);
    WSTR(1, WS_SEL_RELEASE);
    bin_bl(c, win[WIN_MSG_VOID]);
    bin_ldr_off(c, 1, 31, 24);
    WSTORE(1, WG_OPEN_WIN);
    bin_ldr_off(c, 0, 31, 40);
    WSTR(1, WS_SEL_MAKE_KEY);
    bin_movz(c, 2, 0, 0);
    bin_bl(c, win[WIN_MSG_VOID_ID]);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 0, 0, 56);             /* closed */
    bin_cmp_imm0(c, 0);
    bin_cset(c, 0, CC_EQ);
    bin_str_off(c, 0, 31, 56);            /* ok */
    bin_cbnz(c, 0, open_done);
    bin_b(c, open_fail);
    bin_set_label(c, open_fail);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, win[WIN_DESTROY_NS]);
    bin_set_label(c, open_dummyize);
    bin_ldr_off(c, 0, 31, 24);
    bin_str_off(c, 31, 0, 0);
    bin_str_off(c, 31, 0, 8);
    bin_movz(c, 1, 1, 0);
    bin_str_off(c, 1, 0, 16);             /* dummy */
    bin_str_off(c, 1, 0, 56);             /* closed */
    bin_movz(c, 1, T_WINDOW, 0);
    bin_str_off(c, 1, 0, 24);
    bin_str_off(c, 31, 0, 32);
    bin_str_off(c, 31, 0, 40);
    bin_str_off(c, 31, 31, 56);           /* ok false */
    bin_b(c, open_done);
    bin_set_label(c, open_dummy_alloc);
    bin_movz(c, 0, 64, 0);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);
    bin_movz(c, 1, 64, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_b(c, open_dummyize);
    bin_set_label(c, open_done);
    bin_ldr_off(c, 0, 31, 32);
    bin_bl(c, win[WIN_POOL_DRAIN]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 56);
    WRET(192);

    /* present(x0 win, x1 framebuffer) -> ok. Pumps events, copies
       the picture scaled nearest-neighbor into the window buffer,
       asks the view to display, pumps again. False for a dummy,
       a closed window, or the user closing it. */
    bin_set_label(c, win[WIN_PRESENT]);
    WFRAME(128);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 31, 31, 32);           /* pool */
    size_t present_false = bin_new_label(c);
    bin_cbz(c, 0, present_false);
    bin_ldr_off(c, 2, 0, 16);
    bin_cbnz(c, 2, present_false);
    bin_ldr_off(c, 2, 0, 56);
    bin_cbnz(c, 2, present_false);
    bin_cbz(c, 1, present_false);
    bin_ldr_off(c, 2, 1, 8);              /* fb width */
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LE, present_false);
    bin_ldr_off(c, 2, 1, 16);             /* fb height */
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LE, present_false);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, win[WIN_REFRESH]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, 56);
    bin_cbnz(c, 2, present_false);
    bin_str_off(c, 31, 31, 16);           /* y */
    size_t present_y = bin_new_label(c);
    size_t present_copy_done = bin_new_label(c);
    bin_set_label(c, present_y);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 8);              /* win height */
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, present_copy_done);
    /* sy = y * fb_height / win_height */
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 16);
    bin_mul_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 1, 1, 8);
    bin_sdiv_reg(c, 0, 0, 1);
    bin_str_off(c, 0, 31, 40);            /* sy */
    bin_str_off(c, 31, 31, 24);           /* x */
    size_t present_x = bin_new_label(c);
    size_t present_x_done = bin_new_label(c);
    bin_set_label(c, present_x);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 0);              /* win width */
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, present_x_done);
    /* sx = x * fb_width / win_width */
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 8);
    bin_mul_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 1, 1, 0);
    bin_sdiv_reg(c, 0, 0, 1);
    bin_str_off(c, 0, 31, 48);            /* sx */
    /* src = fb + 32 + (sy * fb_width + sx) * 3 */
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 8);
    bin_mul_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 48);
    bin_add_reg(c, 0, 0, 1);
    bin_movz(c, 2, 3, 0);
    bin_mul_reg(c, 0, 0, 2);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_reg(c, 0, 0, 1);
    bin_add_imm(c, 0, 0, 32);
    /* dst = win + 64 + (y * win_width + x) * 4 */
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 0);
    bin_mul_reg(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 24);
    bin_add_reg(c, 1, 1, 2);
    bin_lsl_imm(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 0);
    bin_add_reg(c, 1, 1, 2);
    bin_add_imm(c, 1, 1, 64);
    bin_ldrb_off(c, 2, 0, 0);
    bin_strb_off(c, 2, 1, 0);
    bin_ldrb_off(c, 2, 0, 1);
    bin_strb_off(c, 2, 1, 1);
    bin_ldrb_off(c, 2, 0, 2);
    bin_strb_off(c, 2, 1, 2);
    bin_movz(c, 2, 255, 0);
    bin_strb_off(c, 2, 1, 3);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 24);
    bin_b(c, present_x);
    bin_set_label(c, present_x_done);
    bin_ldr_off(c, 1, 31, 16);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 16);
    bin_b(c, present_y);
    bin_set_label(c, present_copy_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 40);             /* ns_view */
    size_t present_pump = bin_new_label(c);
    bin_cbz(c, 0, present_pump);
    bin_str_off(c, 0, 31, 56);            /* view */
    bin_bl(c, win[WIN_POOL_NEW]);
    bin_str_off(c, 0, 31, 32);
    bin_ldr_off(c, 0, 31, 56);
    WSTR(1, WS_SEL_SET_NEEDS_DISPLAY);
    bin_movz(c, 2, 1, 0);
    bin_bl(c, win[WIN_MSG_VOID_BOOL]);
    bin_ldr_off(c, 0, 31, 56);
    WSTR(1, WS_SEL_DISPLAY_IF_NEEDED);
    bin_bl(c, win[WIN_MSG_VOID]);
    bin_ldr_off(c, 0, 31, 32);
    bin_bl(c, win[WIN_POOL_DRAIN]);
    bin_set_label(c, present_pump);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, 56);
    bin_cmp_imm0(c, 0);
    bin_cset(c, 0, CC_EQ);
    size_t present_done = bin_new_label(c);
    bin_b(c, present_done);
    bin_set_label(c, present_false);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, present_done);
    WRET(128);

    /* poll(x0 win) -> x0 key, x1 ok. Non-blocking; -1 and false
       when no key waits, or the window is a dummy or closed. */
    bin_set_label(c, win[WIN_POLL]);
    WFRAME(64);
    bin_str_off(c, 0, 31, 0);
    size_t poll_false = bin_new_label(c);
    bin_cbz(c, 0, poll_false);
    bin_ldr_off(c, 2, 0, 16);
    bin_cbnz(c, 2, poll_false);
    bin_ldr_off(c, 2, 0, 56);
    bin_cbnz(c, 2, poll_false);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, win[WIN_REFRESH]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, 56);
    bin_cbnz(c, 2, poll_false);
    bin_adrp_globals(c, 16);
    bin_ldr_off(c, 1, 16, WG_KEY_HEAD);
    bin_ldr_off(c, 2, 16, WG_KEY_TAIL);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_EQ, poll_false);
    bin_add_imm(c, 3, 16, WG_KEYS);
    bin_lsl_imm(c, 4, 1, 3);
    bin_add_reg(c, 3, 3, 4);
    bin_ldr_off(c, 0, 3, 0);
    bin_str_off(c, 0, 31, 8);             /* key */
    bin_add_imm(c, 1, 1, 1);
    bin_and_mask(c, 1, 1, 6);
    bin_str_off(c, 1, 16, WG_KEY_HEAD);
    bin_ldr_off(c, 0, 31, 8);
    bin_movz(c, 1, 1, 0);
    size_t poll_done = bin_new_label(c);
    bin_b(c, poll_done);
    bin_set_label(c, poll_false);
    bin_word(c, 0x92800000u);             /* mov x0, #-1 */
    bin_movz(c, 1, 0, 0);
    bin_set_label(c, poll_done);
    WRET(64);

    /* sleep(x0 milliseconds), clamped 0 to 60000, through usleep
       resolved from libSystem. If resolution fails the sleep is
       skipped rather than crashing; pacing only. */
    bin_set_label(c, win[WIN_SLEEP]);
    WFRAME(48);
    bin_cmp_imm0(c, 0);
    size_t sleep_clamp_hi = bin_new_label(c);
    bin_bcond(c, CC_GE, sleep_clamp_hi);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, sleep_clamp_hi);
    bin_imm(c, 1, 60000);
    bin_cmp_reg(c, 0, 1);
    size_t sleep_store = bin_new_label(c);
    bin_bcond(c, CC_LE, sleep_store);
    bin_mov_reg(c, 0, 1);
    bin_set_label(c, sleep_store);
    bin_str_off(c, 0, 31, 0);
    size_t sleep_done = bin_new_label(c);
    bin_cbz(c, 0, sleep_done);
    WLOAD(1, WG_USLEEP);
    size_t sleep_have = bin_new_label(c);
    bin_cbnz(c, 1, sleep_have);
    bin_word(c, 0x92800020u);             /* mov x0, #-2 RTLD_DEFAULT */
    WSTR(1, WS_SYM_USLEEP);
    WCALL(WG_GOT_DLSYM);
    WSTORE(0, WG_USLEEP);
    bin_cbz(c, 0, sleep_done);
    bin_set_label(c, sleep_have);
    bin_ldr_off(c, 0, 31, 0);
    bin_imm(c, 1, 1000);
    bin_mul_reg(c, 0, 0, 1);
    WCALL(WG_USLEEP);
    bin_set_label(c, sleep_done);
    WRET(48);

#undef WSTR
#undef WLOAD
#undef WSTORE
#undef WCALL
#undef WFRAME
#undef WRET
}


/* Linux window runtime, emitted ARM64 (iteration 21). The X11
   wire protocol spoken directly over the Unix socket with raw
   syscalls: socket, connect, sendto, recvfrom, ppoll, close,
   nanosleep. No library, no PT_INTERP, the ELF stays static.
   It mirrors the interpreter X11 client: same DISPLAY forms,
   no authentication (a server that demands a cookie gives a
   dummy), LSBFirst 24 or 32 bpp only, PutImage tiles under the
   server maximum request length, nearest-neighbor present to
   the window current size, WM_DELETE_WINDOW close, keyboard
   mapping from the server with a fixed evdev fallback.
   Window object: [0 width][8 height][16 dummy][24 kind]
   [32 fd][40 x window][48 gc][56 closed][64 root][72 visual]
   [80 depth][88 bpp][96 scanline pad][104 red mask]
   [112 green mask][120 blue mask][128 rid base][136 rid mask]
   [144 next id][152 WM_PROTOCOLS][160 WM_DELETE_WINDOW]
   [168 max request][176 min keycode][184 max keycode]
   [192 keysyms per][200 keysyms][208 current width]
   [216 current height][224 image][232 image cap][240 events]
   [248 events length][256 events cap][264 sequence], pixels
   RGBX at 320. Globals live in the allocator state page at
   x22+256: open window, key head, key tail, 64-key ring.
   x23 holds the envp pointer captured at entry, for DISPLAY. */
enum { LXW_FD = 32, LXW_WINDOW = 40, LXW_GC = 48,
       LXW_CLOSED = 56, LXW_ROOT = 64, LXW_VISUAL = 72,
       LXW_DEPTH = 80, LXW_BPP = 88, LXW_PAD = 96,
       LXW_RED = 104, LXW_GREEN = 112, LXW_BLUE = 120,
       LXW_RID_BASE = 128, LXW_RID_MASK = 136,
       LXW_NEXT_ID = 144, LXW_WM_PROTO = 152,
       LXW_WM_DELETE = 160, LXW_MAX_REQ = 168,
       LXW_MIN_KEY = 176, LXW_MAX_KEY = 184,
       LXW_PER_KEY = 192, LXW_KEYSYMS = 200,
       LXW_CUR_W = 208, LXW_CUR_H = 216, LXW_IMAGE = 224,
       LXW_IMAGE_CAP = 232, LXW_EVENTS = 240,
       LXW_EVENTS_LEN = 248, LXW_EVENTS_CAP = 256,
       LXW_SEQUENCE = 264, LXW_PIXELS = 320 };
enum { LG_OPEN = 256, LG_HEAD = 264, LG_TAIL = 272,
       LG_KEYS = 280 };

static void bin_emit_window_linux(BinCode *c, const size_t *heap,
                                  const size_t *win,
                                  size_t win_str_base) {
#define LSTR(rd, idx) bin_adr_data(c, rd, win_str_base + (idx))
#define LFRAME(n) do { bin_stp_pre(c, 29, 30); \
    bin_mov_reg(c, 29, 31); bin_sub_imm(c, 31, 31, n); } while (0)
#define LRET(n) do { bin_add_imm(c, 31, 31, n); \
    bin_ldp_post(c, 29, 30); bin_ret(c); } while (0)
    /* Mac-only labels point at a plain return; nothing on Linux
       calls them, but every label stays set. */
    size_t stub = bin_new_label(c);
    bin_set_label(c, stub);
    bin_ret(c);
    const int mac_only[] = {
        WIN_SEL, WIN_MSG_ID, WIN_MSG_VOID, WIN_MSG_VOID_ID,
        WIN_MSG_VOID_BOOL, WIN_MSG_BOOL, WIN_STRING,
        WIN_POOL_NEW, WIN_POOL_DRAIN, WIN_LOAD_API,
        WIN_DRAW_RECT, WIN_SHOULD_CLOSE
    };
    for (size_t i = 0; i < sizeof(mac_only) / sizeof(int); i++) {
        bin_set_label(c, win[mac_only[i]]);
        bin_b(c, stub);
    }

    /* enqueue(x0 key): 64-key ring in the state page, drops the
       newest when full, like the interpreter. Leaf. */
    bin_set_label(c, win[WIN_ENQUEUE]);
    bin_ldr_off(c, 1, 22, LG_HEAD);
    bin_ldr_off(c, 2, 22, LG_TAIL);
    bin_add_imm(c, 3, 2, 1);
    bin_and_mask(c, 3, 3, 6);
    bin_cmp_reg(c, 3, 1);
    size_t enq_done = bin_new_label(c);
    bin_bcond(c, CC_EQ, enq_done);
    bin_add_imm(c, 4, 22, LG_KEYS);
    bin_lsl_imm(c, 5, 2, 3);
    bin_add_reg(c, 4, 4, 5);
    bin_str_off(c, 0, 4, 0);
    bin_str_off(c, 3, 22, LG_TAIL);
    bin_set_label(c, enq_done);
    bin_ret(c);

    /* x_wait(x0 win, x1 events) -> bool: ppoll, 2 second cap,
       so a stuck server gives a dummy, never a hang. */
    bin_set_label(c, win[WIN_X_WAIT]);
    LFRAME(48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    /* pollfd at sp+16: fd, events, revents. timespec sp+32. */
    bin_ldr_off(c, 2, 0, LXW_FD);
    bin_str_w_off(c, 2, 31, 16);
    bin_strh_off(c, 1, 31, 20);
    bin_strh_off(c, 31, 31, 22);
    bin_movz(c, 2, 2, 0);
    bin_str_off(c, 2, 31, 32);
    bin_str_off(c, 31, 31, 40);
    size_t wait_retry = bin_new_label(c);
    bin_set_label(c, wait_retry);
    bin_add_imm(c, 0, 31, 16);
    bin_movz(c, 1, 1, 0);
    bin_add_imm(c, 2, 31, 32);
    bin_movz(c, 3, 0, 0);
    bin_movz(c, 4, 8, 0);
    bin_syscall(c, false, 73, 0);          /* ppoll */
    bin_cmp_imm0(c, 0);
    size_t wait_no = bin_new_label(c);
    bin_bcond(c, CC_LE, wait_no);
    bin_ldrh_off(c, 1, 31, 22);            /* revents */
    bin_ldr_off(c, 2, 31, 8);
    bin_and_reg(c, 1, 1, 2);
    bin_cmp_imm0(c, 1);
    bin_cset(c, 0, CC_NE);
    size_t wait_done = bin_new_label(c);
    bin_b(c, wait_done);
    bin_set_label(c, wait_no);
    bin_word(c, 0x92800000u | 1u);         /* mov x1, #-1 */
    bin_cmp_reg(c, 0, 1);
    size_t wait_fail = bin_new_label(c);
    bin_bcond(c, CC_NE, wait_fail);
    /* errno is not visible from a raw syscall return beyond
       -errno; -4 is EINTR, retry only that. */
    bin_imm(c, 1, (uint64_t)-4);
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_EQ, wait_retry);
    bin_set_label(c, wait_fail);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, wait_done);
    LRET(48);

    /* x_send(x0 win, x1 buf, x2 len) -> bool. MSG_NOSIGNAL so a
       dead server is a false answer, never a SIGPIPE death. */
    bin_set_label(c, win[WIN_X_SEND]);
    LFRAME(48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_str_off(c, 31, 31, 24);            /* sent */
    size_t send_loop = bin_new_label(c);
    size_t send_done = bin_new_label(c);
    bin_set_label(c, send_loop);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 16);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, send_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_movz(c, 1, 4, 0);                  /* POLLOUT */
    bin_bl(c, win[WIN_X_WAIT]);
    bin_cbz(c, 0, send_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_FD);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 31, 24);
    bin_add_reg(c, 1, 1, 3);
    bin_ldr_off(c, 2, 31, 16);
    bin_sub_reg(c, 2, 2, 3);
    bin_imm(c, 3, 0x4000);                 /* MSG_NOSIGNAL */
    bin_movz(c, 4, 0, 0);
    bin_movz(c, 5, 0, 0);
    bin_syscall(c, false, 206, 0);         /* sendto */
    bin_cmp_imm0(c, 0);
    size_t send_got = bin_new_label(c);
    bin_bcond(c, CC_GT, send_got);
    bin_imm(c, 1, (uint64_t)-4);           /* EINTR */
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_EQ, send_loop);
    bin_imm(c, 1, (uint64_t)-11);          /* EAGAIN */
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_EQ, send_loop);
    bin_movz(c, 0, 0, 0);
    bin_str_off(c, 0, 31, 32);             /* result */
    size_t send_out = bin_new_label(c);
    bin_b(c, send_out);
    bin_set_label(c, send_got);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_reg(c, 1, 1, 0);
    bin_str_off(c, 1, 31, 24);
    bin_b(c, send_loop);
    bin_set_label(c, send_done);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 16);
    bin_cmp_reg(c, 1, 2);
    bin_cset(c, 0, CC_HS);
    bin_str_off(c, 0, 31, 32);
    bin_set_label(c, send_out);
    bin_ldr_off(c, 0, 31, 32);
    LRET(48);

    /* x_recv_exact(x0 win, x1 buf, x2 len) -> bool. */
    bin_set_label(c, win[WIN_X_RECV]);
    LFRAME(48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_str_off(c, 31, 31, 24);            /* got */
    size_t recv_loop = bin_new_label(c);
    size_t recv_done = bin_new_label(c);
    bin_set_label(c, recv_loop);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 16);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, recv_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_movz(c, 1, 1, 0);                  /* POLLIN */
    bin_bl(c, win[WIN_X_WAIT]);
    bin_cbz(c, 0, recv_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_FD);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 3, 31, 24);
    bin_add_reg(c, 1, 1, 3);
    bin_ldr_off(c, 2, 31, 16);
    bin_sub_reg(c, 2, 2, 3);
    bin_movz(c, 3, 0, 0);
    bin_movz(c, 4, 0, 0);
    bin_movz(c, 5, 0, 0);
    bin_syscall(c, false, 207, 0);         /* recvfrom */
    bin_cmp_imm0(c, 0);
    size_t recv_got = bin_new_label(c);
    bin_bcond(c, CC_GT, recv_got);
    bin_imm(c, 1, (uint64_t)-4);
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_EQ, recv_loop);
    bin_imm(c, 1, (uint64_t)-11);
    bin_cmp_reg(c, 0, 1);
    bin_bcond(c, CC_EQ, recv_loop);
    bin_movz(c, 0, 0, 0);
    bin_str_off(c, 0, 31, 32);
    size_t recv_out = bin_new_label(c);
    bin_b(c, recv_out);
    bin_set_label(c, recv_got);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_reg(c, 1, 1, 0);
    bin_str_off(c, 1, 31, 24);
    bin_b(c, recv_loop);
    bin_set_label(c, recv_done);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 16);
    bin_cmp_reg(c, 1, 2);
    bin_cset(c, 0, CC_HS);
    bin_str_off(c, 0, 31, 32);
    bin_set_label(c, recv_out);
    bin_ldr_off(c, 0, 31, 32);
    LRET(48);

    /* x_request(x0 win, x1 buf, x2 len) -> bool: count the
       sequence, then send. */
    bin_set_label(c, win[WIN_X_REQUEST]);
    LFRAME(32);
    bin_str_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_SEQUENCE);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 0, LXW_SEQUENCE);
    bin_bl(c, win[WIN_X_SEND]);
    LRET(32);

    /* x_map_keysym(x0 sym) -> key number. Leaf chain. */
    bin_set_label(c, win[WIN_X_MAP_SYM]);
    {
        static const struct { uint32_t sym; int key; } table[] = {
            {0xff1b, 27}, {0xff0d, 13}, {0xff8d, 13},
            {0xff09, 9}, {0xff08, 8}, {0xff51, 1001},
            {0xff53, 1002}, {0xff52, 1003}, {0xff54, 1004},
            {' ', 32}
        };
        size_t done = bin_new_label(c);
        for (size_t i = 0; i < sizeof(table) / sizeof(table[0]);
             i++) {
            bin_imm(c, 1, table[i].sym);
            bin_cmp_reg(c, 0, 1);
            size_t next = bin_new_label(c);
            bin_bcond(c, CC_NE, next);
            bin_movz(c, 0, (uint64_t)table[i].key, 0);
            bin_b(c, done);
            bin_set_label(c, next);
        }
        /* a-z, A-Z to lowercase, 0-9 as themselves. */
        size_t lower = bin_new_label(c);
        bin_cmp_imm(c, 0, 'a');
        bin_bcond(c, CC_LO, lower);
        bin_cmp_imm(c, 0, 'z');
        bin_bcond(c, CC_LS, done);
        bin_set_label(c, lower);
        size_t digits = bin_new_label(c);
        bin_cmp_imm(c, 0, 'A');
        bin_bcond(c, CC_LO, digits);
        bin_cmp_imm(c, 0, 'Z');
        size_t not_upper = bin_new_label(c);
        bin_bcond(c, CC_HI, not_upper);
        bin_add_imm(c, 0, 0, 32);
        bin_b(c, done);
        bin_set_label(c, not_upper);
        bin_set_label(c, digits);
        bin_cmp_imm(c, 0, '0');
        size_t zero = bin_new_label(c);
        bin_bcond(c, CC_LO, zero);
        bin_cmp_imm(c, 0, '9');
        bin_bcond(c, CC_LS, done);
        bin_set_label(c, zero);
        bin_movz(c, 0, 0, 0);
        bin_set_label(c, done);
        bin_ret(c);
    }

    /* x_map_key(x0 win, x1 keycode) -> key number. Server
       keyboard mapping first, fixed evdev table as fallback. */
    bin_set_label(c, win[WIN_X_MAP_KEY]);
    LFRAME(32);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 0, LXW_KEYSYMS);
    size_t map_fixed = bin_new_label(c);
    bin_cbz(c, 2, map_fixed);
    bin_ldr_off(c, 2, 0, LXW_MIN_KEY);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_LO, map_fixed);
    bin_ldr_off(c, 2, 0, LXW_MAX_KEY);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HI, map_fixed);
    bin_ldr_off(c, 2, 0, LXW_PER_KEY);
    bin_cbz(c, 2, map_fixed);
    bin_ldr_off(c, 3, 0, LXW_MIN_KEY);
    bin_sub_reg(c, 1, 1, 3);
    bin_mul_reg(c, 1, 1, 2);
    bin_ldr_off(c, 2, 0, LXW_KEYSYMS);
    bin_lsl_imm(c, 1, 1, 2);
    bin_add_reg(c, 2, 2, 1);
    bin_ldr_w_reg(c, 0, 2);                /* keysym */
    bin_cbz(c, 0, map_fixed);
    bin_bl(c, win[WIN_X_MAP_SYM]);
    size_t map_done = bin_new_label(c);
    bin_b(c, map_done);
    bin_set_label(c, map_fixed);
    {
        static const struct { int code; int key; } table[] = {
            {9, 27}, {22, 8}, {23, 9}, {36, 13}, {65, 32},
            {113, 1001}, {114, 1002}, {111, 1003}, {116, 1004},
            {10, '1'}, {11, '2'}, {12, '3'}, {13, '4'},
            {14, '5'}, {15, '6'}, {16, '7'}, {17, '8'},
            {18, '9'}, {19, '0'},
            {24, 'q'}, {25, 'w'}, {26, 'e'}, {27, 'r'},
            {28, 't'}, {29, 'y'}, {30, 'u'}, {31, 'i'},
            {32, 'o'}, {33, 'p'},
            {38, 'a'}, {39, 's'}, {40, 'd'}, {41, 'f'},
            {42, 'g'}, {43, 'h'}, {44, 'j'}, {45, 'k'},
            {46, 'l'},
            {52, 'z'}, {53, 'x'}, {54, 'c'}, {55, 'v'},
            {56, 'b'}, {57, 'n'}, {58, 'm'}
        };
        bin_ldr_off(c, 1, 31, 8);
        for (size_t i = 0; i < sizeof(table) / sizeof(table[0]);
             i++) {
            bin_cmp_imm(c, 1, table[i].code);
            size_t next = bin_new_label(c);
            bin_bcond(c, CC_NE, next);
            bin_movz(c, 0, (uint64_t)table[i].key, 0);
            bin_b(c, map_done);
            bin_set_label(c, next);
        }
        bin_movz(c, 0, 0, 0);
    }
    bin_set_label(c, map_done);
    LRET(32);

    /* x_handle_event(x0 win, x1 msg): KeyPress queues a key,
       Expose redraws, ConfigureNotify tracks size,
       ClientMessage WM_DELETE and DestroyNotify set closed. */
    bin_set_label(c, win[WIN_X_HANDLE]);
    LFRAME(48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_ldrb_off(c, 2, 1, 0);
    bin_and_mask(c, 2, 2, 7);              /* code & 0x7f */
    size_t handle_done = bin_new_label(c);
    bin_cmp_imm(c, 2, 2);                  /* KeyPress */
    size_t not_key = bin_new_label(c);
    bin_bcond(c, CC_NE, not_key);
    bin_ldrb_off(c, 1, 1, 1);              /* keycode */
    bin_bl(c, win[WIN_X_MAP_KEY]);
    bin_bl(c, win[WIN_ENQUEUE]);
    bin_b(c, handle_done);
    bin_set_label(c, not_key);
    bin_cmp_imm(c, 2, 12);                 /* Expose */
    size_t not_expose = bin_new_label(c);
    bin_bcond(c, CC_NE, not_expose);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldrh_off(c, 3, 1, 16);             /* count */
    bin_cbnz(c, 3, handle_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_CLOSED);
    bin_cbnz(c, 3, handle_done);
    bin_bl(c, win[WIN_X_PRESENT_IMAGE]);
    bin_b(c, handle_done);
    bin_set_label(c, not_expose);
    bin_cmp_imm(c, 2, 17);                 /* DestroyNotify */
    size_t not_destroy = bin_new_label(c);
    bin_bcond(c, CC_NE, not_destroy);
    bin_ldr_off(c, 0, 31, 0);
    bin_movz(c, 3, 1, 0);
    bin_str_off(c, 3, 0, LXW_CLOSED);
    bin_b(c, handle_done);
    bin_set_label(c, not_destroy);
    bin_cmp_imm(c, 2, 22);                 /* ConfigureNotify */
    size_t not_configure = bin_new_label(c);
    bin_bcond(c, CC_NE, not_configure);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldrh_off(c, 3, 1, 20);             /* width */
    bin_cbz(c, 3, handle_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_str_off(c, 3, 0, LXW_CUR_W);
    bin_ldrh_off(c, 3, 1, 22);             /* height */
    bin_cbz(c, 3, handle_done);
    bin_str_off(c, 3, 0, LXW_CUR_H);
    bin_b(c, handle_done);
    bin_set_label(c, not_configure);
    bin_cmp_imm(c, 2, 33);                 /* ClientMessage */
    bin_bcond(c, CC_NE, handle_done);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_w_off(c, 3, 1, 8);             /* type atom */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, LXW_WM_PROTO);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_NE, handle_done);
    bin_ldr_w_off(c, 3, 1, 12);            /* data atom */
    bin_ldr_off(c, 4, 0, LXW_WM_DELETE);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_NE, handle_done);
    bin_movz(c, 3, 1, 0);
    bin_str_off(c, 3, 0, LXW_CLOSED);
    bin_set_label(c, handle_done);
    LRET(48);

    /* x_read_message(x0 win, x1 length-out) -> buffer or 0.
       One 32 byte message plus any reply body, raw allocation,
       caller frees. */
    bin_set_label(c, win[WIN_X_READ_MSG]);
    LFRAME(64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 31, 31, 16);            /* buffer */
    bin_movz(c, 0, 32, 0);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 16);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 16);
    bin_movz(c, 2, 32, 0);
    bin_bl(c, win[WIN_X_RECV]);
    size_t read_fail = bin_new_label(c);
    bin_cbz(c, 0, read_fail);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldrb_off(c, 2, 1, 0);
    bin_cmp_imm(c, 2, 1);                  /* reply */
    size_t read_plain = bin_new_label(c);
    bin_bcond(c, CC_NE, read_plain);
    bin_ldr_w_off(c, 2, 1, 4);             /* extra units */
    bin_lsl_imm(c, 2, 2, 2);
    bin_add_imm(c, 2, 2, 32);
    bin_str_off(c, 2, 31, 24);             /* total */
    bin_imm(c, 3, 64u * 1024u * 1024u);
    bin_cmp_reg(c, 2, 3);
    bin_bcond(c, CC_HI, read_fail);
    bin_cmp_imm(c, 2, 32);
    bin_bcond(c, CC_EQ, read_plain);
    /* Grow: raw alloc new, copy 32, free old, read the rest. */
    bin_mov_reg(c, 0, 2);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 32);             /* new buffer */
    bin_movz(c, 3, 0, 0);
    size_t read_copy = bin_new_label(c);
    size_t read_copy_done = bin_new_label(c);
    bin_set_label(c, read_copy);
    bin_cmp_imm(c, 3, 32);
    bin_bcond(c, CC_HS, read_copy_done);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldrb_reg(c, 4, 1, 3);
    bin_ldr_off(c, 1, 31, 32);
    bin_strb_reg(c, 4, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, read_copy);
    bin_set_label(c, read_copy_done);
    bin_ldr_off(c, 0, 31, 16);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 32);
    bin_str_off(c, 0, 31, 16);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 16);
    bin_add_imm(c, 1, 1, 32);
    bin_ldr_off(c, 2, 31, 24);
    bin_sub_imm(c, 2, 2, 32);
    bin_bl(c, win[WIN_X_RECV]);
    bin_cbz(c, 0, read_fail);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 31, 24);
    bin_str_off(c, 2, 1, 0);
    bin_ldr_off(c, 0, 31, 16);
    size_t read_done = bin_new_label(c);
    bin_b(c, read_done);
    bin_set_label(c, read_plain);
    bin_ldr_off(c, 1, 31, 8);
    bin_movz(c, 2, 32, 0);
    bin_str_off(c, 2, 1, 0);
    bin_ldr_off(c, 0, 31, 16);
    bin_b(c, read_done);
    bin_set_label(c, read_fail);
    bin_ldr_off(c, 0, 31, 16);
    size_t read_fail_free = bin_new_label(c);
    bin_cbz(c, 0, read_fail_free);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, read_fail_free);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, read_done);
    LRET(64);

    /* x_wait_reply(x0 win, x1 length-out) -> reply or 0.
       Events on the way are handled; an error gives 0. */
    bin_set_label(c, win[WIN_X_WAIT_REPLY]);
    LFRAME(64);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    size_t wait_reply_loop = bin_new_label(c);
    bin_set_label(c, wait_reply_loop);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 31, 16);             /* length slot */
    bin_bl(c, win[WIN_X_READ_MSG]);
    bin_str_off(c, 0, 31, 24);             /* message */
    size_t wait_reply_done = bin_new_label(c);
    bin_cbz(c, 0, wait_reply_done);
    bin_ldrb_off(c, 2, 0, 0);
    bin_cmp_imm(c, 2, 1);
    size_t wait_reply_not = bin_new_label(c);
    bin_bcond(c, CC_NE, wait_reply_not);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 2, 31, 16);
    bin_str_off(c, 2, 1, 0);
    bin_ldr_off(c, 0, 31, 24);
    bin_b(c, wait_reply_done);
    bin_set_label(c, wait_reply_not);
    size_t wait_reply_error = bin_new_label(c);
    bin_cbz(c, 2, wait_reply_error);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 24);
    bin_bl(c, win[WIN_X_HANDLE]);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, heap[HEAP_FREE]);
    bin_b(c, wait_reply_loop);
    bin_set_label(c, wait_reply_error);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, heap[HEAP_FREE]);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, wait_reply_done);
    LRET(64);

    /* x_intern(x0 win, x1 name, x2 name length) -> atom or 0. */
    bin_set_label(c, win[WIN_X_INTERN]);
    LFRAME(128);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    /* Request at sp+32, zeroed 64 bytes. */
    bin_add_imm(c, 0, 31, 32);
    bin_movz(c, 1, 64, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 16, 0);                 /* InternAtom */
    bin_strb_off(c, 3, 31, 32);
    bin_ldr_off(c, 2, 31, 16);
    bin_add_imm(c, 3, 2, 3);
    bin_lsr_imm(c, 3, 3, 2);
    bin_lsl_imm(c, 3, 3, 2);
    bin_str_off(c, 3, 31, 24);             /* padded length */
    bin_add_imm(c, 3, 3, 8);
    bin_lsr_imm(c, 3, 3, 2);
    bin_strh_off(c, 3, 31, 34);            /* request length */
    bin_ldr_off(c, 2, 31, 16);
    bin_strh_off(c, 2, 31, 36);            /* name length */
    bin_movz(c, 3, 0, 0);
    size_t intern_copy = bin_new_label(c);
    size_t intern_copy_done = bin_new_label(c);
    bin_set_label(c, intern_copy);
    bin_ldr_off(c, 2, 31, 16);
    bin_cmp_reg(c, 3, 2);
    bin_bcond(c, CC_HS, intern_copy_done);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldrb_reg(c, 4, 1, 3);
    bin_add_imm(c, 1, 31, 40);
    bin_strb_reg(c, 4, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, intern_copy);
    bin_set_label(c, intern_copy_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 31, 32);
    bin_ldr_off(c, 2, 31, 24);
    bin_add_imm(c, 2, 2, 8);
    bin_bl(c, win[WIN_X_REQUEST]);
    size_t intern_zero = bin_new_label(c);
    bin_cbz(c, 0, intern_zero);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 31, 24);             /* length slot */
    bin_bl(c, win[WIN_X_WAIT_REPLY]);
    bin_cbz(c, 0, intern_zero);
    bin_str_off(c, 0, 31, 24);             /* reply */
    bin_ldr_w_off(c, 0, 0, 8);             /* atom */
    bin_str_off(c, 0, 31, 16);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, heap[HEAP_FREE]);
    bin_ldr_off(c, 0, 31, 16);
    size_t intern_done = bin_new_label(c);
    bin_b(c, intern_done);
    bin_set_label(c, intern_zero);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, intern_done);
    LRET(128);

    /* x_change_prop(x0 win, x1 property, x2 type, x3 format,
       x4 data, x5 items, x6 byte length) -> bool. Data at most
       1024 bytes, the title cap. */
    bin_set_label(c, win[WIN_X_CHANGE_PROP]);
    LFRAME(1200);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_str_off(c, 2, 31, 16);
    bin_str_off(c, 3, 31, 24);
    bin_str_off(c, 4, 31, 32);
    bin_str_off(c, 5, 31, 40);
    bin_str_off(c, 6, 31, 48);
    bin_add_imm(c, 0, 31, 64);
    bin_imm(c, 1, 1136);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 18, 0);                 /* ChangeProperty */
    bin_strb_off(c, 3, 31, 64);
    bin_ldr_off(c, 2, 31, 48);
    bin_add_imm(c, 3, 2, 3);
    bin_lsr_imm(c, 3, 3, 2);
    bin_lsl_imm(c, 3, 3, 2);
    bin_str_off(c, 3, 31, 56);             /* padded */
    bin_add_imm(c, 3, 3, 24);
    bin_lsr_imm(c, 3, 3, 2);
    bin_strh_off(c, 3, 31, 66);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    bin_str_w_off(c, 3, 31, 68);
    bin_ldr_off(c, 3, 31, 8);
    bin_str_w_off(c, 3, 31, 72);
    bin_ldr_off(c, 3, 31, 16);
    bin_str_w_off(c, 3, 31, 76);
    bin_ldr_off(c, 3, 31, 24);
    bin_strb_off(c, 3, 31, 80);            /* format */
    bin_ldr_off(c, 3, 31, 40);
    bin_str_w_off(c, 3, 31, 84);           /* items */
    bin_movz(c, 3, 0, 0);
    size_t prop_copy = bin_new_label(c);
    size_t prop_copy_done = bin_new_label(c);
    bin_set_label(c, prop_copy);
    bin_ldr_off(c, 2, 31, 48);
    bin_cmp_reg(c, 3, 2);
    bin_bcond(c, CC_HS, prop_copy_done);
    bin_ldr_off(c, 1, 31, 32);
    bin_ldrb_reg(c, 4, 1, 3);
    bin_add_imm(c, 1, 31, 88);
    bin_strb_reg(c, 4, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, prop_copy);
    bin_set_label(c, prop_copy_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 31, 64);
    bin_ldr_off(c, 2, 31, 56);
    bin_add_imm(c, 2, 2, 24);
    bin_bl(c, win[WIN_X_REQUEST]);
    LRET(1200);

    /* x_pump(x0 win): read what is waiting without blocking,
       handle complete messages, keep any partial tail. */
    bin_set_label(c, win[WIN_PUMP]);
    LFRAME(160);
    bin_str_off(c, 0, 31, 0);
    size_t pump_read = bin_new_label(c);
    size_t pump_parse = bin_new_label(c);
    bin_set_label(c, pump_read);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_FD);
    bin_cmp_imm0(c, 3);
    bin_bcond(c, CC_LT, pump_parse);
    /* ppoll with a zero timeout, inline. */
    bin_str_w_off(c, 3, 31, 16);
    bin_movz(c, 3, 1, 0);
    bin_strh_off(c, 3, 31, 20);
    bin_strh_off(c, 31, 31, 22);
    bin_str_off(c, 31, 31, 32);
    bin_str_off(c, 31, 31, 40);
    bin_add_imm(c, 0, 31, 16);
    bin_movz(c, 1, 1, 0);
    bin_add_imm(c, 2, 31, 32);
    bin_movz(c, 3, 0, 0);
    bin_movz(c, 4, 8, 0);
    bin_syscall(c, false, 73, 0);          /* ppoll */
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LE, pump_parse);
    bin_ldrh_off(c, 3, 31, 22);
    bin_and_mask(c, 3, 3, 1);              /* POLLIN */
    bin_cbz(c, 3, pump_parse);
    /* Grow the event buffer when less than 8192 is free. */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, LXW_EVENTS_LEN);
    bin_add_imm(c, 1, 1, 8192);
    bin_ldr_off(c, 2, 0, LXW_EVENTS_CAP);
    bin_cmp_reg(c, 1, 2);
    size_t pump_have_room = bin_new_label(c);
    bin_bcond(c, CC_LS, pump_have_room);
    bin_ldr_off(c, 2, 0, LXW_EVENTS_CAP);
    size_t pump_grow_double = bin_new_label(c);
    bin_cbnz(c, 2, pump_grow_double);
    bin_movz(c, 2, 8192, 0);
    bin_set_label(c, pump_grow_double);
    size_t pump_grow_loop = bin_new_label(c);
    bin_set_label(c, pump_grow_loop);
    bin_cmp_reg(c, 2, 1);
    size_t pump_grow_done = bin_new_label(c);
    bin_bcond(c, CC_HS, pump_grow_done);
    bin_lsl_imm(c, 2, 2, 1);
    bin_b(c, pump_grow_loop);
    bin_set_label(c, pump_grow_done);
    bin_str_off(c, 2, 31, 48);             /* new cap */
    bin_mov_reg(c, 0, 2);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 56);             /* new buffer */
    bin_movz(c, 3, 0, 0);
    size_t pump_copy = bin_new_label(c);
    size_t pump_copy_done = bin_new_label(c);
    bin_set_label(c, pump_copy);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, LXW_EVENTS_LEN);
    bin_cmp_reg(c, 3, 1);
    bin_bcond(c, CC_HS, pump_copy_done);
    bin_ldr_off(c, 1, 0, LXW_EVENTS);
    bin_ldrb_reg(c, 4, 1, 3);
    bin_ldr_off(c, 1, 31, 56);
    bin_strb_reg(c, 4, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, pump_copy);
    bin_set_label(c, pump_copy_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_EVENTS);
    size_t pump_free_old = bin_new_label(c);
    bin_cbz(c, 0, pump_free_old);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, pump_free_old);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 31, 56);
    bin_str_off(c, 1, 0, LXW_EVENTS);
    bin_ldr_off(c, 1, 31, 48);
    bin_str_off(c, 1, 0, LXW_EVENTS_CAP);
    bin_set_label(c, pump_have_room);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_FD);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 1, LXW_EVENTS);
    bin_ldr_off(c, 3, 1, LXW_EVENTS_LEN);
    bin_add_reg(c, 1, 2, 3);
    bin_movz(c, 2, 8192, 0);
    bin_imm(c, 3, 0x40);                   /* MSG_DONTWAIT */
    bin_movz(c, 4, 0, 0);
    bin_movz(c, 5, 0, 0);
    bin_syscall(c, false, 207, 0);         /* recvfrom */
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LE, pump_parse);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 2, 1, LXW_EVENTS_LEN);
    bin_add_reg(c, 2, 2, 0);
    bin_str_off(c, 2, 1, LXW_EVENTS_LEN);
    bin_imm(c, 3, 1024u * 1024u);
    bin_cmp_reg(c, 2, 3);
    bin_bcond(c, CC_HI, pump_parse);
    bin_b(c, pump_read);
    bin_set_label(c, pump_parse);
    bin_str_off(c, 31, 31, 64);            /* at */
    size_t pump_msg = bin_new_label(c);
    size_t pump_shift = bin_new_label(c);
    bin_set_label(c, pump_msg);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, LXW_EVENTS_LEN);
    bin_ldr_off(c, 2, 31, 64);
    bin_sub_reg(c, 1, 1, 2);
    bin_cmp_imm(c, 1, 32);
    bin_bcond(c, CC_LO, pump_shift);
    bin_ldr_off(c, 3, 0, LXW_EVENTS);
    bin_add_reg(c, 3, 3, 2);               /* message */
    bin_str_off(c, 3, 31, 72);
    bin_ldrb_off(c, 4, 3, 0);
    bin_cmp_imm(c, 4, 1);                  /* reply */
    size_t pump_not_reply = bin_new_label(c);
    bin_bcond(c, CC_NE, pump_not_reply);
    bin_ldr_w_off(c, 4, 3, 4);
    bin_lsl_imm(c, 4, 4, 2);
    bin_add_imm(c, 4, 4, 32);
    bin_str_off(c, 4, 31, 80);             /* total */
    bin_imm(c, 5, 64u * 1024u * 1024u);
    bin_cmp_reg(c, 4, 5);
    size_t pump_drop_all = bin_new_label(c);
    bin_bcond(c, CC_HI, pump_drop_all);
    bin_cmp_reg(c, 1, 4);
    bin_bcond(c, CC_LO, pump_shift);
    size_t pump_advance = bin_new_label(c);
    bin_b(c, pump_advance);
    bin_set_label(c, pump_not_reply);
    bin_movz(c, 4, 32, 0);
    bin_str_off(c, 4, 31, 80);
    bin_cbz(c, 4, pump_advance);
    bin_ldrb_off(c, 4, 3, 0);
    bin_cbz(c, 4, pump_advance);           /* error: skip */
    /* Copy the event out: an Expose redraw sends, never reads,
       and the buffer may move under us only through growth in
       a nested pump, which never happens here. Copy anyway,
       cheap and safe. */
    bin_movz(c, 3, 0, 0);
    size_t pump_ev_copy = bin_new_label(c);
    size_t pump_ev_done = bin_new_label(c);
    bin_set_label(c, pump_ev_copy);
    bin_cmp_imm(c, 3, 32);
    bin_bcond(c, CC_HS, pump_ev_done);
    bin_ldr_off(c, 1, 31, 72);
    bin_ldrb_reg(c, 4, 1, 3);
    bin_add_imm(c, 1, 31, 96);
    bin_strb_reg(c, 4, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, pump_ev_copy);
    bin_set_label(c, pump_ev_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 31, 96);
    bin_bl(c, win[WIN_X_HANDLE]);
    bin_set_label(c, pump_advance);
    bin_ldr_off(c, 2, 31, 64);
    bin_ldr_off(c, 4, 31, 80);
    bin_add_reg(c, 2, 2, 4);
    bin_str_off(c, 2, 31, 64);
    bin_b(c, pump_msg);
    bin_set_label(c, pump_drop_all);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, LXW_EVENTS_LEN);
    bin_str_off(c, 2, 31, 64);
    bin_set_label(c, pump_shift);
    bin_ldr_off(c, 2, 31, 64);
    size_t pump_done = bin_new_label(c);
    bin_cbz(c, 2, pump_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, LXW_EVENTS_LEN);
    bin_sub_reg(c, 1, 1, 2);
    bin_str_off(c, 1, 0, LXW_EVENTS_LEN);
    bin_movz(c, 3, 0, 0);
    size_t pump_move = bin_new_label(c);
    size_t pump_move_done = bin_new_label(c);
    bin_set_label(c, pump_move);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, LXW_EVENTS_LEN);
    bin_cmp_reg(c, 3, 1);
    bin_bcond(c, CC_HS, pump_move_done);
    bin_ldr_off(c, 1, 0, LXW_EVENTS);
    bin_ldr_off(c, 2, 31, 64);
    bin_add_reg(c, 4, 3, 2);
    bin_ldrb_reg(c, 5, 1, 4);
    bin_strb_reg(c, 5, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, pump_move);
    bin_set_label(c, pump_move_done);
    bin_set_label(c, pump_done);
    LRET(160);

    /* x_component(x0 value, x1 mask) -> scaled, shifted part. */
    bin_set_label(c, win[WIN_X_COMPONENT]);
    LFRAME(48);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    bin_movz(c, 2, 0, 0);                  /* shift */
    bin_mov_reg(c, 3, 1);
    size_t comp_shift = bin_new_label(c);
    size_t comp_shift_done = bin_new_label(c);
    bin_set_label(c, comp_shift);
    bin_cbz(c, 3, comp_shift_done);
    bin_and_mask(c, 4, 3, 1);
    bin_cbnz(c, 4, comp_shift_done);
    bin_lsr_imm(c, 3, 3, 1);
    bin_add_imm(c, 2, 2, 1);
    bin_b(c, comp_shift);
    bin_set_label(c, comp_shift_done);
    bin_str_off(c, 2, 31, 16);
    bin_movz(c, 2, 0, 0);                  /* bits */
    bin_ldr_off(c, 3, 31, 8);
    size_t comp_bits = bin_new_label(c);
    size_t comp_bits_done = bin_new_label(c);
    bin_set_label(c, comp_bits);
    bin_cbz(c, 3, comp_bits_done);
    bin_and_mask(c, 4, 3, 1);
    bin_add_reg(c, 2, 2, 4);
    bin_lsr_imm(c, 3, 3, 1);
    bin_b(c, comp_bits);
    bin_set_label(c, comp_bits_done);
    bin_movz(c, 3, 1, 0);
    bin_lsl_reg(c, 3, 3, 2);
    bin_sub_imm(c, 3, 3, 1);               /* top */
    bin_str_off(c, 3, 31, 24);
    bin_ldr_off(c, 0, 31, 0);
    bin_mul_reg(c, 0, 0, 3);
    bin_add_imm(c, 0, 0, 127);
    bin_movz(c, 3, 255, 0);
    bin_udiv_reg(c, 0, 0, 3);              /* scaled */
    bin_ldr_off(c, 2, 31, 16);
    bin_lsl_reg(c, 0, 0, 2);
    bin_ldr_off(c, 1, 31, 8);
    bin_and_reg(c, 0, 0, 1);
    LRET(48);

    /* x_present_image(x0 win) -> bool. Send the window pixels
       scaled nearest-neighbor to the current size, in PutImage
       tiles under the server maximum request length. */
    bin_set_label(c, win[WIN_X_PRESENT_IMAGE]);
    LFRAME(256);
    bin_str_off(c, 0, 31, 0);
    size_t img_false = bin_new_label(c);
    bin_ldr_off(c, 3, 0, LXW_FD);
    bin_cmp_imm0(c, 3);
    bin_bcond(c, CC_LT, img_false);
    /* dst size: current, clamped 1..4096, opened size fallback. */
    bin_ldr_off(c, 3, 0, LXW_CUR_W);
    bin_cmp_imm(c, 3, 1);
    size_t img_w_ok = bin_new_label(c);
    bin_bcond(c, CC_GE, img_w_ok);
    bin_ldr_off(c, 3, 0, 0);
    bin_set_label(c, img_w_ok);
    bin_imm(c, 4, 4096);
    bin_cmp_reg(c, 3, 4);
    size_t img_w_clamped = bin_new_label(c);
    bin_bcond(c, CC_LE, img_w_clamped);
    bin_mov_reg(c, 3, 4);
    bin_set_label(c, img_w_clamped);
    bin_str_off(c, 3, 31, 8);              /* dst width */
    bin_ldr_off(c, 3, 0, LXW_CUR_H);
    bin_cmp_imm(c, 3, 1);
    size_t img_h_ok = bin_new_label(c);
    bin_bcond(c, CC_GE, img_h_ok);
    bin_ldr_off(c, 3, 0, 8);
    bin_set_label(c, img_h_ok);
    bin_imm(c, 4, 4096);
    bin_cmp_reg(c, 3, 4);
    size_t img_h_clamped = bin_new_label(c);
    bin_bcond(c, CC_LE, img_h_clamped);
    bin_mov_reg(c, 3, 4);
    bin_set_label(c, img_h_clamped);
    bin_str_off(c, 3, 31, 16);             /* dst height */
    bin_ldr_off(c, 3, 0, LXW_BPP);
    bin_lsr_imm(c, 3, 3, 3);
    bin_str_off(c, 3, 31, 24);             /* bytes per pixel */
    bin_ldr_off(c, 3, 0, LXW_MAX_REQ);
    bin_lsl_imm(c, 3, 3, 2);
    bin_imm(c, 4, 4096);
    bin_cmp_reg(c, 3, 4);
    size_t img_max_ok = bin_new_label(c);
    bin_bcond(c, CC_HS, img_max_ok);
    bin_imm(c, 3, 65536);
    bin_set_label(c, img_max_ok);
    bin_str_off(c, 3, 31, 32);             /* max bytes */
    /* tile width: dst width, narrowed when one row is too big. */
    bin_ldr_off(c, 3, 31, 8);
    bin_str_off(c, 3, 31, 40);             /* tile width */
    bin_ldr_off(c, 4, 31, 24);
    bin_mul_reg(c, 3, 3, 4);
    bin_add_imm(c, 3, 3, 3);
    bin_lsr_imm(c, 3, 3, 2);
    bin_lsl_imm(c, 3, 3, 2);               /* stride */
    bin_str_off(c, 3, 31, 48);
    bin_add_imm(c, 3, 3, 24);
    bin_ldr_off(c, 4, 31, 32);
    bin_cmp_reg(c, 3, 4);
    size_t img_tile_w_ok = bin_new_label(c);
    bin_bcond(c, CC_LS, img_tile_w_ok);
    bin_ldr_off(c, 3, 31, 32);
    bin_sub_imm(c, 3, 3, 24);
    bin_ldr_off(c, 4, 31, 24);
    bin_udiv_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 40);
    bin_cbz(c, 3, img_false);
    bin_mul_reg(c, 3, 3, 4);
    bin_add_imm(c, 3, 3, 3);
    bin_lsr_imm(c, 3, 3, 2);
    bin_lsl_imm(c, 3, 3, 2);
    bin_str_off(c, 3, 31, 48);
    bin_set_label(c, img_tile_w_ok);
    /* tile height from the request budget. */
    bin_ldr_off(c, 3, 31, 32);
    bin_sub_imm(c, 3, 3, 24);
    bin_ldr_off(c, 4, 31, 48);
    bin_udiv_reg(c, 3, 3, 4);
    size_t img_tile_h_ok = bin_new_label(c);
    bin_cbnz(c, 3, img_tile_h_ok);
    bin_movz(c, 3, 1, 0);
    bin_set_label(c, img_tile_h_ok);
    bin_ldr_off(c, 4, 31, 16);
    bin_cmp_reg(c, 3, 4);
    size_t img_tile_h_clamped = bin_new_label(c);
    bin_bcond(c, CC_LE, img_tile_h_clamped);
    bin_mov_reg(c, 3, 4);
    bin_set_label(c, img_tile_h_clamped);
    bin_str_off(c, 3, 31, 56);             /* tile height */
    /* Image buffer: grow raw when needed. */
    bin_ldr_off(c, 3, 31, 48);
    bin_ldr_off(c, 4, 31, 56);
    bin_mul_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 64);             /* need */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, LXW_IMAGE_CAP);
    bin_cmp_reg(c, 3, 4);
    size_t img_have_buffer = bin_new_label(c);
    bin_bcond(c, CC_LS, img_have_buffer);
    bin_ldr_off(c, 0, 0, LXW_IMAGE);
    size_t img_free_old = bin_new_label(c);
    bin_cbz(c, 0, img_free_old);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, img_free_old);
    bin_ldr_off(c, 0, 31, 64);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_ldr_off(c, 1, 31, 0);
    bin_str_off(c, 0, 1, LXW_IMAGE);
    bin_ldr_off(c, 3, 31, 64);
    bin_str_off(c, 3, 1, LXW_IMAGE_CAP);
    bin_set_label(c, img_have_buffer);
    bin_str_off(c, 31, 31, 72);            /* ty */
    size_t img_ty = bin_new_label(c);
    size_t img_done = bin_new_label(c);
    bin_set_label(c, img_ty);
    bin_ldr_off(c, 3, 31, 72);
    bin_ldr_off(c, 4, 31, 16);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HS, img_done);
    bin_ldr_off(c, 3, 31, 56);
    bin_ldr_off(c, 4, 31, 72);
    bin_add_reg(c, 5, 3, 4);
    bin_ldr_off(c, 4, 31, 16);
    bin_cmp_reg(c, 5, 4);
    size_t img_th_ok = bin_new_label(c);
    bin_bcond(c, CC_LE, img_th_ok);
    bin_ldr_off(c, 4, 31, 16);
    bin_ldr_off(c, 5, 31, 72);
    bin_sub_reg(c, 3, 4, 5);
    bin_set_label(c, img_th_ok);
    bin_str_off(c, 3, 31, 80);             /* th */
    bin_str_off(c, 31, 31, 88);            /* tx */
    size_t img_tx = bin_new_label(c);
    size_t img_tx_done = bin_new_label(c);
    bin_set_label(c, img_tx);
    bin_ldr_off(c, 3, 31, 88);
    bin_ldr_off(c, 4, 31, 8);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HS, img_tx_done);
    bin_ldr_off(c, 3, 31, 40);
    bin_ldr_off(c, 4, 31, 88);
    bin_add_reg(c, 5, 3, 4);
    bin_ldr_off(c, 4, 31, 8);
    bin_cmp_reg(c, 5, 4);
    size_t img_tw_ok = bin_new_label(c);
    bin_bcond(c, CC_LE, img_tw_ok);
    bin_ldr_off(c, 4, 31, 8);
    bin_ldr_off(c, 5, 31, 88);
    bin_sub_reg(c, 3, 4, 5);
    bin_set_label(c, img_tw_ok);
    bin_str_off(c, 3, 31, 96);             /* tw */
    bin_ldr_off(c, 4, 31, 24);
    bin_mul_reg(c, 3, 3, 4);
    bin_add_imm(c, 3, 3, 3);
    bin_lsr_imm(c, 3, 3, 2);
    bin_lsl_imm(c, 3, 3, 2);
    bin_str_off(c, 3, 31, 104);            /* tile stride */
    bin_ldr_off(c, 4, 31, 80);
    bin_mul_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 112);            /* data length */
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_IMAGE);
    bin_ldr_off(c, 1, 31, 112);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_str_off(c, 31, 31, 120);           /* y */
    size_t img_y = bin_new_label(c);
    size_t img_y_done = bin_new_label(c);
    bin_set_label(c, img_y);
    bin_ldr_off(c, 3, 31, 120);
    bin_ldr_off(c, 4, 31, 80);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HS, img_y_done);
    /* sy = (ty + y) * win height / dst height */
    bin_ldr_off(c, 3, 31, 72);
    bin_ldr_off(c, 4, 31, 120);
    bin_add_reg(c, 3, 3, 4);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, 8);
    bin_mul_reg(c, 3, 3, 4);
    bin_ldr_off(c, 4, 31, 16);
    bin_sdiv_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 128);            /* sy */
    bin_str_off(c, 31, 31, 136);           /* x */
    size_t img_x = bin_new_label(c);
    size_t img_x_done = bin_new_label(c);
    bin_set_label(c, img_x);
    bin_ldr_off(c, 3, 31, 136);
    bin_ldr_off(c, 4, 31, 96);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HS, img_x_done);
    /* sx = (tx + x) * win width / dst width */
    bin_ldr_off(c, 3, 31, 88);
    bin_ldr_off(c, 4, 31, 136);
    bin_add_reg(c, 3, 3, 4);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, 0);
    bin_mul_reg(c, 3, 3, 4);
    bin_ldr_off(c, 4, 31, 8);
    bin_sdiv_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 144);            /* sx */
    /* src = win + pixels + (sy * win width + sx) * 4 */
    bin_ldr_off(c, 3, 31, 128);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, 0);
    bin_mul_reg(c, 3, 3, 4);
    bin_ldr_off(c, 4, 31, 144);
    bin_add_reg(c, 3, 3, 4);
    bin_lsl_imm(c, 3, 3, 2);
    bin_add_reg(c, 3, 0, 3);
    bin_imm(c, 4, LXW_PIXELS);
    bin_add_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 152);            /* src */
    bin_str_off(c, 31, 31, 160);           /* pixel */
    /* red, green, blue components. */
    for (int ch = 0; ch < 3; ch++) {
        bin_ldr_off(c, 3, 31, 152);
        bin_ldrb_off(c, 0, 3, ch);
        bin_ldr_off(c, 1, 31, 0);
        bin_ldr_off(c, 1, 1, ch == 0 ? LXW_RED
                             : ch == 1 ? LXW_GREEN : LXW_BLUE);
        bin_bl(c, win[WIN_X_COMPONENT]);
        bin_ldr_off(c, 3, 31, 160);
        bin_orr_reg(c, 3, 3, 0);
        bin_str_off(c, 3, 31, 160);
    }
    /* dst = image + y * tile stride + x * bytes per pixel */
    bin_ldr_off(c, 3, 31, 120);
    bin_ldr_off(c, 4, 31, 104);
    bin_mul_reg(c, 3, 3, 4);
    bin_ldr_off(c, 4, 31, 136);
    bin_ldr_off(c, 5, 31, 24);
    bin_mul_reg(c, 4, 4, 5);
    bin_add_reg(c, 3, 3, 4);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 4, 0, LXW_IMAGE);
    bin_add_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 168);            /* dst */
    bin_str_off(c, 31, 31, 176);           /* byte index */
    size_t img_byte = bin_new_label(c);
    size_t img_byte_done = bin_new_label(c);
    bin_set_label(c, img_byte);
    bin_ldr_off(c, 3, 31, 176);
    bin_ldr_off(c, 4, 31, 24);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HS, img_byte_done);
    bin_ldr_off(c, 5, 31, 160);
    bin_lsl_imm(c, 6, 3, 3);
    bin_lsr_reg(c, 5, 5, 6);
    bin_ldr_off(c, 4, 31, 168);
    bin_strb_reg(c, 5, 4, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 176);
    bin_b(c, img_byte);
    bin_set_label(c, img_byte_done);
    bin_ldr_off(c, 3, 31, 136);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 136);
    bin_b(c, img_x);
    bin_set_label(c, img_x_done);
    bin_ldr_off(c, 3, 31, 120);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 120);
    bin_b(c, img_y);
    bin_set_label(c, img_y_done);
    /* PutImage header at sp+192, 24 bytes. */
    bin_add_imm(c, 0, 31, 192);
    bin_movz(c, 1, 24, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 72, 0);                 /* PutImage */
    bin_strb_off(c, 3, 31, 192);
    bin_movz(c, 3, 2, 0);                  /* ZPixmap */
    bin_strb_off(c, 3, 31, 193);
    bin_ldr_off(c, 3, 31, 112);
    bin_add_imm(c, 3, 3, 24);
    bin_lsr_imm(c, 3, 3, 2);
    bin_strh_off(c, 3, 31, 194);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    bin_str_w_off(c, 3, 31, 196);
    bin_ldr_off(c, 3, 0, LXW_GC);
    bin_str_w_off(c, 3, 31, 200);
    bin_ldr_off(c, 3, 31, 96);
    bin_strh_off(c, 3, 31, 204);
    bin_ldr_off(c, 3, 31, 80);
    bin_strh_off(c, 3, 31, 206);
    bin_ldr_off(c, 3, 31, 88);
    bin_strh_off(c, 3, 31, 208);
    bin_ldr_off(c, 3, 31, 72);
    bin_strh_off(c, 3, 31, 210);
    bin_ldr_off(c, 3, 0, LXW_DEPTH);
    bin_strb_off(c, 3, 31, 213);
    bin_ldr_off(c, 3, 0, LXW_SEQUENCE);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 0, LXW_SEQUENCE);
    bin_ldr_off(c, 0, 31, 0);
    bin_add_imm(c, 1, 31, 192);
    bin_movz(c, 2, 24, 0);
    bin_bl(c, win[WIN_X_SEND]);
    size_t img_send_fail = bin_new_label(c);
    bin_cbz(c, 0, img_send_fail);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 1, 0, LXW_IMAGE);
    bin_ldr_off(c, 2, 31, 112);
    bin_bl(c, win[WIN_X_SEND]);
    bin_cbz(c, 0, img_send_fail);
    bin_ldr_off(c, 3, 31, 88);
    bin_ldr_off(c, 4, 31, 40);
    bin_add_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 88);
    bin_b(c, img_tx);
    bin_set_label(c, img_tx_done);
    bin_ldr_off(c, 3, 31, 72);
    bin_ldr_off(c, 4, 31, 56);
    bin_add_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 72);
    bin_b(c, img_ty);
    bin_set_label(c, img_send_fail);
    bin_ldr_off(c, 0, 31, 0);
    bin_movz(c, 3, 1, 0);
    bin_str_off(c, 3, 0, LXW_CLOSED);
    bin_set_label(c, img_false);
    bin_movz(c, 0, 0, 0);
    size_t img_out = bin_new_label(c);
    bin_b(c, img_out);
    bin_set_label(c, img_done);
    bin_movz(c, 0, 1, 0);
    bin_set_label(c, img_out);
    LRET(256);

    /* destroy(x0 win): DestroyWindow, FreeGC, close socket,
       free buffers. Best effort, exactly once through drop. */
    bin_set_label(c, win[WIN_DESTROY_NS]);
    LFRAME(64);
    bin_str_off(c, 0, 31, 0);
    size_t destroy_done = bin_new_label(c);
    bin_cbz(c, 0, destroy_done);
    bin_ldr_off(c, 3, 0, LXW_FD);
    bin_cmp_imm0(c, 3);
    size_t destroy_free = bin_new_label(c);
    bin_bcond(c, CC_LT, destroy_free);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    size_t destroy_gc = bin_new_label(c);
    bin_cbz(c, 3, destroy_gc);
    bin_add_imm(c, 0, 31, 16);
    bin_movz(c, 1, 8, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 4, 0);                  /* DestroyWindow */
    bin_strb_off(c, 3, 31, 16);
    bin_movz(c, 3, 2, 0);
    bin_strh_off(c, 3, 31, 18);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    bin_str_w_off(c, 3, 31, 20);
    bin_add_imm(c, 1, 31, 16);
    bin_movz(c, 2, 8, 0);
    bin_bl(c, win[WIN_X_REQUEST]);
    bin_set_label(c, destroy_gc);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_GC);
    size_t destroy_close = bin_new_label(c);
    bin_cbz(c, 3, destroy_close);
    bin_add_imm(c, 0, 31, 16);
    bin_movz(c, 1, 8, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 60, 0);                 /* FreeGC */
    bin_strb_off(c, 3, 31, 16);
    bin_movz(c, 3, 2, 0);
    bin_strh_off(c, 3, 31, 18);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 3, 0, LXW_GC);
    bin_str_w_off(c, 3, 31, 20);
    bin_add_imm(c, 1, 31, 16);
    bin_movz(c, 2, 8, 0);
    bin_bl(c, win[WIN_X_REQUEST]);
    bin_set_label(c, destroy_close);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_FD);
    bin_syscall(c, false, 57, 0);          /* close */
    bin_ldr_off(c, 0, 31, 0);
    bin_word(c, 0x92800000u | 3u);         /* mov x3, #-1 */
    bin_str_off(c, 3, 0, LXW_FD);
    bin_set_label(c, destroy_free);
    const int free_offsets[] = {LXW_KEYSYMS, LXW_IMAGE,
                                LXW_EVENTS};
    for (size_t i = 0; i < 3; i++) {
        bin_ldr_off(c, 0, 31, 0);
        bin_ldr_off(c, 0, 0, free_offsets[i]);
        size_t skip = bin_new_label(c);
        bin_cbz(c, 0, skip);
        bin_bl(c, heap[HEAP_FREE]);
        bin_set_label(c, skip);
        bin_ldr_off(c, 0, 31, 0);
        bin_str_off(c, 31, 0, free_offsets[i]);
    }
    bin_ldr_off(c, 3, 22, LG_OPEN);
    bin_ldr_off(c, 0, 31, 0);
    bin_cmp_reg(c, 3, 0);
    bin_bcond(c, CC_NE, destroy_done);
    bin_str_off(c, 31, 22, LG_OPEN);
    bin_set_label(c, destroy_done);
    LRET(64);

    /* drop and close, same shape as the Mac runtime. */
    bin_set_label(c, win[WIN_DROP]);
    LFRAME(32);
    bin_str_off(c, 0, 31, 0);
    size_t drop_done = bin_new_label(c);
    bin_cbz(c, 0, drop_done);
    bin_bl(c, win[WIN_DESTROY_NS]);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, drop_done);
    LRET(32);

    bin_set_label(c, win[WIN_CLOSE]);
    LFRAME(16);
    bin_bl(c, win[WIN_DROP]);
    bin_movz(c, 0, 1, 0);
    LRET(16);

    /* poll(x0 win) -> x0 key, x1 ok. */
    bin_set_label(c, win[WIN_POLL]);
    LFRAME(64);
    bin_str_off(c, 0, 31, 0);
    size_t poll_false = bin_new_label(c);
    bin_cbz(c, 0, poll_false);
    bin_ldr_off(c, 2, 0, 16);
    bin_cbnz(c, 2, poll_false);
    bin_ldr_off(c, 2, 0, LXW_CLOSED);
    bin_cbnz(c, 2, poll_false);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, LXW_CLOSED);
    bin_cbnz(c, 2, poll_false);
    bin_ldr_off(c, 1, 22, LG_HEAD);
    bin_ldr_off(c, 2, 22, LG_TAIL);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_EQ, poll_false);
    bin_add_imm(c, 3, 22, LG_KEYS);
    bin_lsl_imm(c, 4, 1, 3);
    bin_add_reg(c, 3, 3, 4);
    bin_ldr_off(c, 0, 3, 0);
    bin_str_off(c, 0, 31, 8);
    bin_add_imm(c, 1, 1, 1);
    bin_and_mask(c, 1, 1, 6);
    bin_str_off(c, 1, 22, LG_HEAD);
    bin_ldr_off(c, 0, 31, 8);
    bin_movz(c, 1, 1, 0);
    size_t poll_done = bin_new_label(c);
    bin_b(c, poll_done);
    bin_set_label(c, poll_false);
    bin_word(c, 0x92800000u);              /* mov x0, #-1 */
    bin_movz(c, 1, 0, 0);
    bin_set_label(c, poll_done);
    LRET(64);

    /* sleep(x0 milliseconds), clamped, nanosleep syscall. */
    bin_set_label(c, win[WIN_SLEEP]);
    LFRAME(48);
    bin_cmp_imm0(c, 0);
    size_t sleep_hi = bin_new_label(c);
    bin_bcond(c, CC_GE, sleep_hi);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, sleep_hi);
    bin_imm(c, 1, 60000);
    bin_cmp_reg(c, 0, 1);
    size_t sleep_store = bin_new_label(c);
    bin_bcond(c, CC_LE, sleep_store);
    bin_mov_reg(c, 0, 1);
    bin_set_label(c, sleep_store);
    bin_str_off(c, 0, 31, 0);
    size_t sleep_done = bin_new_label(c);
    bin_cbz(c, 0, sleep_done);
    bin_movz(c, 1, 1000, 0);
    bin_udiv_reg(c, 2, 0, 1);              /* seconds */
    bin_str_off(c, 2, 31, 16);
    bin_mul_reg(c, 2, 2, 1);
    bin_sub_reg(c, 2, 0, 2);               /* remainder ms */
    bin_imm(c, 1, 1000000);
    bin_mul_reg(c, 2, 2, 1);
    bin_str_off(c, 2, 31, 24);             /* nanoseconds */
    bin_add_imm(c, 0, 31, 16);
    bin_movz(c, 1, 0, 0);
    bin_syscall(c, false, 101, 0);         /* nanosleep */
    bin_set_label(c, sleep_done);
    LRET(48);

    /* open(x0 title string, x1 width, x2 height) -> x0 window,
       x1 ok. DISPLAY from the envp captured in x23 at entry.
       Any refusal returns a dummy and false; the allocation
       counts once, like the interpreter. */
    bin_set_label(c, win[WIN_OPEN]);
    LFRAME(512);
    bin_str_off(c, 0, 31, 0);              /* title */
    bin_str_off(c, 1, 31, 8);              /* width */
    bin_str_off(c, 2, 31, 16);             /* height */
    bin_str_off(c, 31, 31, 32);            /* ok */
    size_t open_dummy_alloc = bin_new_label(c);
    size_t open_fail = bin_new_label(c);
    size_t open_dummyize = bin_new_label(c);
    size_t open_done = bin_new_label(c);
    bin_ldr_off(c, 3, 22, LG_OPEN);
    bin_cbnz(c, 3, open_dummy_alloc);
    bin_cmp_imm(c, 1, 64);
    bin_bcond(c, CC_LT, open_dummy_alloc);
    bin_imm(c, 3, 4096);
    bin_cmp_reg(c, 1, 3);
    bin_bcond(c, CC_GT, open_dummy_alloc);
    bin_cmp_imm(c, 2, 64);
    bin_bcond(c, CC_LT, open_dummy_alloc);
    bin_cmp_reg(c, 2, 3);
    bin_bcond(c, CC_GT, open_dummy_alloc);
    bin_mul_reg(c, 3, 1, 2);
    bin_imm(c, 4, 16777216);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_GT, open_dummy_alloc);
    bin_lsl_imm(c, 3, 3, 2);
    bin_imm(c, 4, LXW_PIXELS);
    bin_add_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 40);             /* size */
    bin_mov_reg(c, 0, 3);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);             /* win */
    bin_ldr_off(c, 1, 31, 40);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 8);
    bin_str_off(c, 1, 0, 0);
    bin_ldr_off(c, 1, 31, 16);
    bin_str_off(c, 1, 0, 8);
    bin_movz(c, 1, T_WINDOW, 0);
    bin_str_off(c, 1, 0, 24);
    bin_word(c, 0x92800000u | 1u);         /* mov x1, #-1 */
    bin_str_off(c, 1, 0, LXW_FD);
    /* Find DISPLAY in envp (x23). */
    bin_str_off(c, 31, 31, 48);            /* value pointer */
    bin_mov_reg(c, 3, 23);
    bin_str_off(c, 3, 31, 56);             /* env cursor */
    size_t env_loop = bin_new_label(c);
    size_t env_done = bin_new_label(c);
    bin_set_label(c, env_loop);
    bin_ldr_off(c, 3, 31, 56);
    bin_ldr_off(c, 4, 3, 0);
    bin_cbz(c, 4, env_done);
    bin_str_off(c, 4, 31, 64);             /* entry */
    LSTR(5, LS_DISPLAY);                   /* "DISPLAY=" */
    bin_movz(c, 6, 0, 0);
    size_t env_cmp = bin_new_label(c);
    size_t env_cmp_done = bin_new_label(c);
    size_t env_next = bin_new_label(c);
    bin_set_label(c, env_cmp);
    bin_cmp_imm(c, 6, 8);
    bin_bcond(c, CC_HS, env_cmp_done);
    bin_ldrb_reg(c, 7, 4, 6);
    bin_ldrb_reg(c, 8, 5, 6);
    bin_cmp_reg(c, 7, 8);
    bin_bcond(c, CC_NE, env_next);
    bin_add_imm(c, 6, 6, 1);
    bin_b(c, env_cmp);
    bin_set_label(c, env_cmp_done);
    bin_ldr_off(c, 4, 31, 64);
    bin_add_imm(c, 4, 4, 8);
    bin_str_off(c, 4, 31, 48);
    bin_b(c, env_done);
    bin_set_label(c, env_next);
    bin_ldr_off(c, 3, 31, 56);
    bin_add_imm(c, 3, 3, 8);
    bin_str_off(c, 3, 31, 56);
    bin_b(c, env_loop);
    bin_set_label(c, env_done);
    bin_ldr_off(c, 4, 31, 48);
    bin_cbz(c, 4, open_fail);
    /* Parse [host]:number[.screen]. Local hosts only: empty,
       unix, unix/, localhost. Others refuse, like the
       interpreter. */
    bin_movz(c, 3, 0, 0);                  /* colon offset */
    size_t colon_loop = bin_new_label(c);
    size_t colon_found = bin_new_label(c);
    bin_set_label(c, colon_loop);
    bin_ldrb_reg(c, 5, 4, 3);
    bin_cbz(c, 5, open_fail);
    bin_cmp_imm(c, 5, ':');
    bin_bcond(c, CC_EQ, colon_found);
    bin_add_imm(c, 3, 3, 1);
    bin_cmp_imm(c, 3, 256);
    bin_bcond(c, CC_HI, open_fail);
    bin_b(c, colon_loop);
    bin_set_label(c, colon_found);
    bin_str_off(c, 3, 31, 72);             /* host length */
    size_t host_local = bin_new_label(c);
    bin_cbz(c, 3, host_local);
    /* Compare host against "unix", "unix/", "localhost" using
       the DISPLAY= string buffer trick is not available, so
       compare bytes directly. */
    bin_cmp_imm(c, 3, 4);
    size_t host_not4 = bin_new_label(c);
    bin_bcond(c, CC_NE, host_not4);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, 'u');
    bin_bcond(c, CC_NE, open_fail);
    bin_ldrb_off(c, 5, 4, 1);
    bin_cmp_imm(c, 5, 'n');
    bin_bcond(c, CC_NE, open_fail);
    bin_ldrb_off(c, 5, 4, 2);
    bin_cmp_imm(c, 5, 'i');
    bin_bcond(c, CC_NE, open_fail);
    bin_ldrb_off(c, 5, 4, 3);
    bin_cmp_imm(c, 5, 'x');
    bin_bcond(c, CC_NE, open_fail);
    bin_b(c, host_local);
    bin_set_label(c, host_not4);
    bin_cmp_imm(c, 3, 5);
    size_t host_not5 = bin_new_label(c);
    bin_bcond(c, CC_NE, host_not5);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, 'u');
    bin_bcond(c, CC_NE, open_fail);
    bin_ldrb_off(c, 5, 4, 4);
    bin_cmp_imm(c, 5, '/');
    bin_bcond(c, CC_NE, open_fail);
    bin_b(c, host_local);
    bin_set_label(c, host_not5);
    bin_cmp_imm(c, 3, 9);
    bin_bcond(c, CC_NE, open_fail);
    const char *localhost = "localhost";
    for (int i = 0; i < 9; i++) {
        bin_ldrb_off(c, 5, 4, i);
        bin_cmp_imm(c, 5, localhost[i]);
        bin_bcond(c, CC_NE, open_fail);
    }
    bin_set_label(c, host_local);
    /* Digits after the colon. */
    bin_ldr_off(c, 4, 31, 48);
    bin_ldr_off(c, 3, 31, 72);
    bin_add_reg(c, 4, 4, 3);
    bin_add_imm(c, 4, 4, 1);               /* cursor */
    bin_str_off(c, 4, 31, 80);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, '0');
    bin_bcond(c, CC_LO, open_fail);
    bin_cmp_imm(c, 5, '9');
    bin_bcond(c, CC_HI, open_fail);
    bin_str_off(c, 31, 31, 88);            /* display number */
    size_t num_loop = bin_new_label(c);
    size_t num_done = bin_new_label(c);
    bin_set_label(c, num_loop);
    bin_ldr_off(c, 4, 31, 80);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, '0');
    bin_bcond(c, CC_LO, num_done);
    bin_cmp_imm(c, 5, '9');
    bin_bcond(c, CC_HI, num_done);
    bin_ldr_off(c, 6, 31, 88);
    bin_movz(c, 7, 10, 0);
    bin_mul_reg(c, 6, 6, 7);
    bin_sub_imm(c, 5, 5, '0');
    bin_add_reg(c, 6, 6, 5);
    bin_imm(c, 7, 9999);
    bin_cmp_reg(c, 6, 7);
    bin_bcond(c, CC_HI, open_fail);
    bin_str_off(c, 6, 31, 88);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 31, 80);
    bin_b(c, num_loop);
    bin_set_label(c, num_done);
    bin_str_off(c, 31, 31, 96);            /* screen */
    bin_ldr_off(c, 4, 31, 80);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, '.');
    size_t parse_end = bin_new_label(c);
    bin_bcond(c, CC_NE, parse_end);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 31, 80);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, '0');
    bin_bcond(c, CC_LO, open_fail);
    bin_cmp_imm(c, 5, '9');
    bin_bcond(c, CC_HI, open_fail);
    size_t scr_loop = bin_new_label(c);
    size_t scr_done = bin_new_label(c);
    bin_set_label(c, scr_loop);
    bin_ldr_off(c, 4, 31, 80);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cmp_imm(c, 5, '0');
    bin_bcond(c, CC_LO, scr_done);
    bin_cmp_imm(c, 5, '9');
    bin_bcond(c, CC_HI, scr_done);
    bin_ldr_off(c, 6, 31, 96);
    bin_movz(c, 7, 10, 0);
    bin_mul_reg(c, 6, 6, 7);
    bin_sub_imm(c, 5, 5, '0');
    bin_add_reg(c, 6, 6, 5);
    bin_cmp_imm(c, 6, 255);
    bin_bcond(c, CC_HI, open_fail);
    bin_str_off(c, 6, 31, 96);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 31, 80);
    bin_b(c, scr_loop);
    bin_set_label(c, scr_done);
    bin_set_label(c, parse_end);
    bin_ldr_off(c, 4, 31, 80);
    bin_ldrb_off(c, 5, 4, 0);
    bin_cbnz(c, 5, open_fail);
    /* Socket and connect. sockaddr_un at sp+128. */
    bin_add_imm(c, 0, 31, 128);
    bin_movz(c, 1, 128, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 1, 0);                  /* AF_UNIX */
    bin_strh_off(c, 3, 31, 128);
    LSTR(4, LS_PATH);                      /* /tmp/.X11-unix/X */
    bin_movz(c, 3, 0, 0);
    size_t path_copy = bin_new_label(c);
    size_t path_copy_done = bin_new_label(c);
    bin_set_label(c, path_copy);
    bin_ldrb_reg(c, 5, 4, 3);
    bin_cbz(c, 5, path_copy_done);
    bin_add_imm(c, 6, 31, 130);
    bin_strb_reg(c, 5, 6, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, path_copy);
    bin_set_label(c, path_copy_done);
    bin_str_off(c, 3, 31, 104);            /* path length */
    /* Append the display number in decimal. Digits built
       backwards at sp+280, then copied forward. */
    bin_ldr_off(c, 6, 31, 88);
    bin_movz(c, 7, 0, 0);                  /* digit count */
    size_t digits_loop = bin_new_label(c);
    size_t digits_done = bin_new_label(c);
    bin_set_label(c, digits_loop);
    bin_movz(c, 8, 10, 0);
    bin_udiv_reg(c, 9, 6, 8);
    bin_mul_reg(c, 10, 9, 8);
    bin_sub_reg(c, 10, 6, 10);
    bin_add_imm(c, 10, 10, '0');
    bin_add_imm(c, 11, 31, 280);
    bin_strb_reg(c, 10, 11, 7);
    bin_add_imm(c, 7, 7, 1);
    bin_mov_reg(c, 6, 9);
    bin_cbnz(c, 6, digits_loop);
    bin_set_label(c, digits_done);
    bin_str_off(c, 7, 31, 112);
    bin_movz(c, 3, 0, 0);
    size_t digits_copy = bin_new_label(c);
    size_t digits_copy_done = bin_new_label(c);
    bin_set_label(c, digits_copy);
    bin_ldr_off(c, 7, 31, 112);
    bin_cmp_reg(c, 3, 7);
    bin_bcond(c, CC_HS, digits_copy_done);
    bin_sub_reg(c, 8, 7, 3);
    bin_sub_imm(c, 8, 8, 1);
    bin_add_imm(c, 11, 31, 280);
    bin_ldrb_reg(c, 10, 11, 8);
    bin_ldr_off(c, 9, 31, 104);
    bin_add_reg(c, 9, 9, 3);
    bin_add_imm(c, 11, 31, 130);
    bin_strb_reg(c, 10, 11, 9);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, digits_copy);
    bin_set_label(c, digits_copy_done);
    bin_ldr_off(c, 9, 31, 104);
    bin_ldr_off(c, 7, 31, 112);
    bin_add_reg(c, 9, 9, 7);
    bin_str_off(c, 9, 31, 104);
    bin_movz(c, 0, 1, 0);                  /* AF_UNIX */
    bin_movz(c, 1, 1, 0);                  /* SOCK_STREAM */
    bin_movz(c, 2, 0, 0);
    bin_syscall(c, false, 198, 0);         /* socket */
    bin_cmp_imm0(c, 0);
    bin_bcond(c, CC_LT, open_fail);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 0, 1, LXW_FD);
    bin_add_imm(c, 1, 31, 128);
    bin_ldr_off(c, 2, 31, 104);
    bin_add_imm(c, 2, 2, 2);
    bin_syscall(c, false, 203, 0);         /* connect */
    bin_cbnz(c, 0, open_fail);
    /* Handshake: no authentication. A server that demands a
       cookie answers failure or authenticate; both refuse. */
    bin_add_imm(c, 0, 31, 320);
    bin_movz(c, 1, 64, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 'l', 0);
    bin_strb_off(c, 3, 31, 320);
    bin_movz(c, 3, 11, 0);
    bin_strh_off(c, 3, 31, 322);
    bin_ldr_off(c, 0, 31, 24);
    bin_add_imm(c, 1, 31, 320);
    bin_movz(c, 2, 12, 0);
    bin_bl(c, win[WIN_X_SEND]);
    bin_cbz(c, 0, open_fail);
    bin_ldr_off(c, 0, 31, 24);
    bin_add_imm(c, 1, 31, 320);
    bin_movz(c, 2, 8, 0);
    bin_bl(c, win[WIN_X_RECV]);
    bin_cbz(c, 0, open_fail);
    bin_ldrb_off(c, 3, 31, 320);
    bin_cmp_imm(c, 3, 1);
    size_t hs_success = bin_new_label(c);
    bin_bcond(c, CC_EQ, hs_success);
    /* Drain the promised extra, then refuse. */
    bin_ldrh_off(c, 3, 31, 326);
    bin_lsl_imm(c, 3, 3, 2);
    bin_str_off(c, 3, 31, 120);
    size_t hs_drain = bin_new_label(c);
    bin_set_label(c, hs_drain);
    bin_ldr_off(c, 3, 31, 120);
    size_t hs_drained = bin_new_label(c);
    bin_cbz(c, 3, hs_drained);
    bin_imm(c, 4, 64);
    bin_cmp_reg(c, 3, 4);
    size_t hs_drain_chunk = bin_new_label(c);
    bin_bcond(c, CC_LS, hs_drain_chunk);
    bin_mov_reg(c, 3, 4);
    bin_set_label(c, hs_drain_chunk);
    bin_str_off(c, 3, 31, 104);
    bin_ldr_off(c, 0, 31, 24);
    bin_add_imm(c, 1, 31, 320);
    bin_mov_reg(c, 2, 3);
    bin_bl(c, win[WIN_X_RECV]);
    bin_cbz(c, 0, open_fail);
    bin_ldr_off(c, 3, 31, 120);
    bin_ldr_off(c, 4, 31, 104);
    bin_sub_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 31, 120);
    bin_b(c, hs_drain);
    bin_set_label(c, hs_drained);
    bin_b(c, open_fail);
    bin_set_label(c, hs_success);
    bin_ldrh_off(c, 3, 31, 326);
    bin_lsl_imm(c, 3, 3, 2);
    bin_str_off(c, 3, 31, 120);            /* body length */
    bin_cmp_imm(c, 3, 32);
    bin_bcond(c, CC_LO, open_fail);
    bin_imm(c, 4, 16u * 1024u * 1024u);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HI, open_fail);
    bin_mov_reg(c, 0, 3);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_str_off(c, 0, 31, 128 + 128);      /* body at 256 */
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 256);
    bin_ldr_off(c, 2, 31, 120);
    bin_bl(c, win[WIN_X_RECV]);
    size_t open_fail_body = bin_new_label(c);
    bin_cbz(c, 0, open_fail_body);
    /* Parse setup. Locals: 264 formats ptr, 272 screen ptr,
       280 at, 288 screens, 296 formats count. */
    bin_ldr_off(c, 4, 31, 256);
    bin_ldr_w_off(c, 3, 4, 4);
    bin_ldr_off(c, 0, 31, 24);
    bin_str_off(c, 3, 0, LXW_RID_BASE);
    bin_ldr_w_off(c, 3, 4, 8);
    bin_str_off(c, 3, 0, LXW_RID_MASK);
    bin_ldrh_off(c, 3, 4, 18);
    bin_str_off(c, 3, 0, LXW_MAX_REQ);
    bin_ldrb_off(c, 3, 4, 26);
    bin_str_off(c, 3, 0, LXW_MIN_KEY);
    bin_ldrb_off(c, 3, 4, 27);
    bin_str_off(c, 3, 0, LXW_MAX_KEY);
    bin_ldrb_off(c, 3, 4, 22);             /* image byte order */
    bin_cbnz(c, 3, open_fail_body);
    bin_ldrb_off(c, 3, 4, 20);
    bin_str_off(c, 3, 31, 288);            /* screens */
    bin_cbz(c, 3, open_fail_body);
    bin_ldr_off(c, 5, 31, 96);
    bin_cmp_reg(c, 5, 3);
    bin_bcond(c, CC_HS, open_fail_body);
    bin_ldrb_off(c, 3, 4, 21);
    bin_str_off(c, 3, 31, 296);            /* formats */
    bin_ldrh_off(c, 3, 4, 16);             /* vendor length */
    bin_add_imm(c, 3, 3, 3);
    bin_lsr_imm(c, 3, 3, 2);
    bin_lsl_imm(c, 3, 3, 2);
    bin_add_imm(c, 3, 3, 32);
    bin_str_off(c, 3, 31, 280);            /* at */
    bin_add_reg(c, 3, 4, 3);
    bin_str_off(c, 3, 31, 264);            /* format list */
    bin_ldr_off(c, 3, 31, 296);
    bin_lsl_imm(c, 3, 3, 3);
    bin_ldr_off(c, 5, 31, 280);
    bin_add_reg(c, 3, 3, 5);
    bin_ldr_off(c, 5, 31, 120);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HI, open_fail_body);
    bin_str_off(c, 3, 31, 280);
    bin_str_off(c, 31, 31, 272);           /* screen ptr */
    bin_str_off(c, 31, 31, 304);           /* screen index */
    size_t screen_loop = bin_new_label(c);
    size_t screen_done = bin_new_label(c);
    bin_set_label(c, screen_loop);
    bin_ldr_off(c, 3, 31, 304);
    bin_ldr_off(c, 5, 31, 288);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HS, screen_done);
    bin_ldr_off(c, 3, 31, 280);
    bin_add_imm(c, 3, 3, 40);
    bin_ldr_off(c, 5, 31, 120);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HI, open_fail_body);
    bin_ldr_off(c, 4, 31, 256);
    bin_ldr_off(c, 3, 31, 280);
    bin_add_reg(c, 4, 4, 3);
    bin_ldrb_off(c, 5, 4, 39);             /* depth count */
    bin_str_off(c, 5, 31, 312);
    bin_ldr_off(c, 3, 31, 304);
    bin_ldr_off(c, 5, 31, 96);
    bin_cmp_reg(c, 3, 5);
    size_t screen_not_wanted = bin_new_label(c);
    bin_bcond(c, CC_NE, screen_not_wanted);
    bin_str_off(c, 4, 31, 272);
    bin_ldr_off(c, 3, 31, 280);
    bin_set_label(c, screen_not_wanted);
    bin_ldr_off(c, 3, 31, 280);
    bin_add_imm(c, 3, 3, 40);
    bin_str_off(c, 3, 31, 280);            /* walk */
    bin_str_off(c, 31, 31, 328);           /* depth index */
    size_t depth_walk = bin_new_label(c);
    size_t depth_walk_done = bin_new_label(c);
    bin_set_label(c, depth_walk);
    bin_ldr_off(c, 3, 31, 328);
    bin_ldr_off(c, 5, 31, 312);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HS, depth_walk_done);
    bin_ldr_off(c, 3, 31, 280);
    bin_add_imm(c, 3, 3, 8);
    bin_ldr_off(c, 5, 31, 120);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HI, open_fail_body);
    bin_ldr_off(c, 4, 31, 256);
    bin_ldr_off(c, 3, 31, 280);
    bin_add_reg(c, 4, 4, 3);
    bin_ldrh_off(c, 5, 4, 2);              /* visuals */
    bin_movz(c, 6, 24, 0);
    bin_mul_reg(c, 5, 5, 6);
    bin_add_imm(c, 5, 5, 8);
    bin_add_reg(c, 3, 3, 5);
    bin_ldr_off(c, 5, 31, 120);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HI, open_fail_body);
    bin_str_off(c, 3, 31, 280);
    bin_ldr_off(c, 3, 31, 328);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 328);
    bin_b(c, depth_walk);
    bin_set_label(c, depth_walk_done);
    bin_ldr_off(c, 3, 31, 304);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 304);
    bin_b(c, screen_loop);
    bin_set_label(c, screen_done);
    bin_ldr_off(c, 4, 31, 272);
    bin_cbz(c, 4, open_fail_body);
    bin_ldr_w_off(c, 3, 4, 0);
    bin_ldr_off(c, 0, 31, 24);
    bin_str_off(c, 3, 0, LXW_ROOT);
    bin_ldr_w_off(c, 3, 4, 32);
    bin_str_off(c, 3, 0, LXW_VISUAL);
    bin_ldrb_off(c, 3, 4, 38);
    bin_str_off(c, 3, 0, LXW_DEPTH);
    bin_ldrb_off(c, 5, 4, 39);
    bin_str_off(c, 5, 31, 312);            /* depth count */
    /* Pixmap format for the root depth. */
    bin_str_off(c, 31, 31, 336);           /* format index */
    size_t format_loop = bin_new_label(c);
    size_t format_done = bin_new_label(c);
    bin_set_label(c, format_loop);
    bin_ldr_off(c, 3, 31, 336);
    bin_ldr_off(c, 5, 31, 296);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HS, format_done);
    bin_ldr_off(c, 4, 31, 264);
    bin_lsl_imm(c, 3, 3, 3);
    bin_add_reg(c, 4, 4, 3);
    bin_ldrb_off(c, 3, 4, 0);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 5, 0, LXW_DEPTH);
    bin_cmp_reg(c, 3, 5);
    size_t format_next = bin_new_label(c);
    bin_bcond(c, CC_NE, format_next);
    bin_ldrb_off(c, 3, 4, 1);
    bin_str_off(c, 3, 0, LXW_BPP);
    bin_ldrb_off(c, 3, 4, 2);
    bin_str_off(c, 3, 0, LXW_PAD);
    bin_set_label(c, format_next);
    bin_ldr_off(c, 3, 31, 336);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 336);
    bin_b(c, format_loop);
    bin_set_label(c, format_done);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_BPP);
    bin_cmp_imm(c, 3, 24);
    size_t bpp_ok = bin_new_label(c);
    bin_bcond(c, CC_EQ, bpp_ok);
    bin_cmp_imm(c, 3, 32);
    bin_bcond(c, CC_NE, open_fail_body);
    bin_set_label(c, bpp_ok);
    /* Visual masks: walk depths of the wanted screen again.
       Screen offset was saved at local 256... it was not; the
       screen pointer plus 40 is the first depth. */
    bin_ldr_off(c, 4, 31, 272);
    bin_add_imm(c, 4, 4, 40);
    bin_str_off(c, 4, 31, 280);            /* walk pointer */
    bin_str_off(c, 31, 31, 328);
    bin_str_off(c, 31, 31, 344);           /* found */
    size_t visual_depth = bin_new_label(c);
    size_t visual_done = bin_new_label(c);
    bin_set_label(c, visual_depth);
    bin_ldr_off(c, 3, 31, 328);
    bin_ldr_off(c, 5, 31, 312);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HS, visual_done);
    bin_ldr_off(c, 3, 31, 344);
    bin_cbnz(c, 3, visual_done);
    bin_ldr_off(c, 4, 31, 280);
    bin_ldrb_off(c, 5, 4, 0);              /* depth */
    bin_str_off(c, 5, 31, 352);
    bin_ldrh_off(c, 5, 4, 2);              /* visuals */
    bin_str_off(c, 5, 31, 360);
    bin_str_off(c, 31, 31, 368);           /* visual index */
    size_t visual_loop = bin_new_label(c);
    size_t visual_loop_done = bin_new_label(c);
    bin_set_label(c, visual_loop);
    bin_ldr_off(c, 3, 31, 368);
    bin_ldr_off(c, 5, 31, 360);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HS, visual_loop_done);
    bin_ldr_off(c, 4, 31, 280);
    bin_add_imm(c, 4, 4, 8);
    bin_movz(c, 6, 24, 0);
    bin_mul_reg(c, 3, 3, 6);
    bin_add_reg(c, 4, 4, 3);              /* visual entry */
    bin_ldr_off(c, 5, 31, 352);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 6, 0, LXW_DEPTH);
    bin_cmp_reg(c, 5, 6);
    size_t visual_next = bin_new_label(c);
    bin_bcond(c, CC_NE, visual_next);
    bin_ldr_w_off(c, 5, 4, 0);
    bin_ldr_off(c, 6, 0, LXW_VISUAL);
    bin_cmp_reg(c, 5, 6);
    bin_bcond(c, CC_NE, visual_next);
    bin_ldr_w_off(c, 5, 4, 8);
    bin_str_off(c, 5, 0, LXW_RED);
    bin_ldr_w_off(c, 5, 4, 12);
    bin_str_off(c, 5, 0, LXW_GREEN);
    bin_ldr_w_off(c, 5, 4, 16);
    bin_str_off(c, 5, 0, LXW_BLUE);
    bin_movz(c, 5, 1, 0);
    bin_str_off(c, 5, 31, 344);
    bin_set_label(c, visual_next);
    bin_ldr_off(c, 3, 31, 368);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 368);
    bin_b(c, visual_loop);
    bin_set_label(c, visual_loop_done);
    bin_ldr_off(c, 5, 31, 360);
    bin_movz(c, 6, 24, 0);
    bin_mul_reg(c, 5, 5, 6);
    bin_add_imm(c, 5, 5, 8);
    bin_ldr_off(c, 4, 31, 280);
    bin_add_reg(c, 4, 4, 5);
    bin_str_off(c, 4, 31, 280);
    bin_ldr_off(c, 3, 31, 328);
    bin_add_imm(c, 3, 3, 1);
    bin_str_off(c, 3, 31, 328);
    bin_b(c, visual_depth);
    bin_set_label(c, visual_done);
    bin_ldr_off(c, 3, 31, 344);
    bin_cbz(c, 3, open_fail_body);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_RED);
    bin_cbz(c, 3, open_fail_body);
    bin_ldr_off(c, 3, 0, LXW_GREEN);
    bin_cbz(c, 3, open_fail_body);
    bin_ldr_off(c, 3, 0, LXW_BLUE);
    bin_cbz(c, 3, open_fail_body);
    bin_ldr_off(c, 0, 31, 256);
    bin_bl(c, heap[HEAP_FREE]);
    bin_str_off(c, 31, 31, 256);
    /* Resource ids. */
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_RID_BASE);
    bin_ldr_off(c, 4, 0, LXW_NEXT_ID);
    bin_ldr_off(c, 5, 0, LXW_RID_MASK);
    bin_and_reg(c, 4, 4, 5);
    bin_orr_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 0, LXW_WINDOW);
    bin_ldr_off(c, 4, 0, LXW_NEXT_ID);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 0, LXW_NEXT_ID);
    bin_ldr_off(c, 3, 0, LXW_RID_BASE);
    bin_ldr_off(c, 4, 0, LXW_NEXT_ID);
    bin_ldr_off(c, 5, 0, LXW_RID_MASK);
    bin_and_reg(c, 4, 4, 5);
    bin_orr_reg(c, 3, 3, 4);
    bin_str_off(c, 3, 0, LXW_GC);
    bin_ldr_off(c, 4, 0, LXW_NEXT_ID);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 0, LXW_NEXT_ID);
    /* CreateWindow at sp+384. */
    bin_add_imm(c, 0, 31, 384);
    bin_movz(c, 1, 40, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 1, 0);
    bin_strb_off(c, 3, 31, 384);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_DEPTH);
    bin_strb_off(c, 3, 31, 385);
    bin_movz(c, 3, 10, 0);
    bin_strh_off(c, 3, 31, 386);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    bin_str_w_off(c, 3, 31, 388);
    bin_ldr_off(c, 3, 0, LXW_ROOT);
    bin_str_w_off(c, 3, 31, 392);
    bin_ldr_off(c, 3, 31, 8);
    bin_strh_off(c, 3, 31, 400);
    bin_ldr_off(c, 3, 31, 16);
    bin_strh_off(c, 3, 31, 402);
    bin_movz(c, 3, 1, 0);                  /* InputOutput */
    bin_strh_off(c, 3, 31, 406);
    bin_ldr_off(c, 3, 0, LXW_VISUAL);
    bin_str_w_off(c, 3, 31, 408);
    bin_imm(c, 3, 0x802);
    bin_str_w_off(c, 3, 31, 412);
    bin_imm(c, 3, 163841);
    bin_str_w_off(c, 3, 31, 420);
    bin_add_imm(c, 1, 31, 384);
    bin_movz(c, 2, 40, 0);
    bin_bl(c, win[WIN_X_REQUEST]);
    bin_cbz(c, 0, open_fail);
    /* CreateGC. */
    bin_add_imm(c, 0, 31, 384);
    bin_movz(c, 1, 16, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 55, 0);
    bin_strb_off(c, 3, 31, 384);
    bin_movz(c, 3, 4, 0);
    bin_strh_off(c, 3, 31, 386);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_GC);
    bin_str_w_off(c, 3, 31, 388);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    bin_str_w_off(c, 3, 31, 392);
    bin_add_imm(c, 1, 31, 384);
    bin_movz(c, 2, 16, 0);
    bin_bl(c, win[WIN_X_REQUEST]);
    bin_cbz(c, 0, open_fail);
    /* Title: WM_NAME. Title bytes at title object + 32. */
    bin_ldr_off(c, 4, 31, 0);
    bin_add_imm(c, 4, 4, 32);
    bin_str_off(c, 4, 31, 376);
    bin_movz(c, 3, 0, 0);
    size_t title_len_loop = bin_new_label(c);
    size_t title_len_done = bin_new_label(c);
    bin_set_label(c, title_len_loop);
    bin_imm(c, 5, 1024);
    bin_cmp_reg(c, 3, 5);
    bin_bcond(c, CC_HS, title_len_done);
    bin_ldrb_reg(c, 5, 4, 3);
    bin_cbz(c, 5, title_len_done);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, title_len_loop);
    bin_set_label(c, title_len_done);
    bin_str_off(c, 3, 31, 384 - 16);       /* title length 368 */
    bin_ldr_off(c, 0, 31, 24);
    bin_movz(c, 1, 39, 0);                 /* WM_NAME */
    bin_movz(c, 2, 31, 0);                 /* STRING */
    bin_movz(c, 3, 8, 0);
    bin_ldr_off(c, 4, 31, 376);
    bin_ldr_off(c, 5, 31, 368);
    bin_mov_reg(c, 6, 5);
    bin_bl(c, win[WIN_X_CHANGE_PROP]);
    bin_cbz(c, 0, open_fail);
    /* Atoms and WM_PROTOCOLS. */
    bin_ldr_off(c, 0, 31, 24);
    LSTR(1, LS_WM_PROTOCOLS);
    bin_movz(c, 2, 12, 0);
    bin_bl(c, win[WIN_X_INTERN]);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 0, 1, LXW_WM_PROTO);
    bin_ldr_off(c, 0, 31, 24);
    LSTR(1, LS_WM_DELETE);
    bin_movz(c, 2, 16, 0);
    bin_bl(c, win[WIN_X_INTERN]);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 0, 1, LXW_WM_DELETE);
    bin_ldr_off(c, 3, 1, LXW_WM_PROTO);
    size_t atoms_done = bin_new_label(c);
    bin_cbz(c, 3, atoms_done);
    bin_ldr_off(c, 3, 1, LXW_WM_DELETE);
    bin_cbz(c, 3, atoms_done);
    bin_str_w_off(c, 3, 31, 376);          /* atom value */
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 0, LXW_WM_PROTO);
    bin_movz(c, 2, 4, 0);                  /* ATOM */
    bin_movz(c, 3, 32, 0);
    bin_add_imm(c, 4, 31, 376);
    bin_movz(c, 5, 1, 0);
    bin_movz(c, 6, 4, 0);
    bin_bl(c, win[WIN_X_CHANGE_PROP]);
    bin_cbz(c, 0, open_fail);
    bin_set_label(c, atoms_done);
    /* Keyboard mapping, best effort. */
    bin_add_imm(c, 0, 31, 384);
    bin_movz(c, 1, 8, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 101, 0);
    bin_strb_off(c, 3, 31, 384);
    bin_movz(c, 3, 2, 0);
    bin_strh_off(c, 3, 31, 386);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_MIN_KEY);
    bin_strb_off(c, 3, 31, 388);
    bin_ldr_off(c, 4, 0, LXW_MAX_KEY);
    bin_sub_reg(c, 4, 4, 3);
    bin_add_imm(c, 4, 4, 1);
    bin_str_off(c, 4, 31, 368);            /* keycode count */
    bin_strb_off(c, 4, 31, 389);
    bin_add_imm(c, 1, 31, 384);
    bin_movz(c, 2, 8, 0);
    bin_bl(c, win[WIN_X_REQUEST]);
    size_t keyboard_done = bin_new_label(c);
    bin_cbz(c, 0, keyboard_done);
    bin_ldr_off(c, 0, 31, 24);
    bin_add_imm(c, 1, 31, 376);            /* length slot */
    bin_bl(c, win[WIN_X_WAIT_REPLY]);
    bin_cbz(c, 0, keyboard_done);
    bin_str_off(c, 0, 31, 408);            /* reply */
    bin_ldrb_off(c, 3, 0, 1);              /* per keycode */
    bin_str_off(c, 3, 31, 392);
    size_t keyboard_free = bin_new_label(c);
    bin_cbz(c, 3, keyboard_free);
    bin_ldr_off(c, 4, 31, 368);
    bin_mul_reg(c, 4, 4, 3);
    bin_lsl_imm(c, 4, 4, 2);
    bin_add_imm(c, 4, 4, 32);
    bin_ldr_off(c, 5, 31, 376);
    bin_cmp_reg(c, 5, 4);
    bin_bcond(c, CC_LO, keyboard_free);
    bin_ldr_off(c, 4, 31, 368);
    bin_ldr_off(c, 3, 31, 392);
    bin_mul_reg(c, 4, 4, 3);
    bin_lsl_imm(c, 4, 4, 2);
    bin_str_off(c, 4, 31, 400);            /* keysyms bytes */
    bin_mov_reg(c, 0, 4);
    bin_bl(c, heap[HEAP_ALLOC_RAW]);
    bin_ldr_off(c, 1, 31, 24);
    bin_str_off(c, 0, 1, LXW_KEYSYMS);
    bin_ldr_off(c, 3, 31, 392);
    bin_str_off(c, 3, 1, LXW_PER_KEY);
    bin_movz(c, 3, 0, 0);
    size_t keysyms_copy = bin_new_label(c);
    size_t keysyms_done = bin_new_label(c);
    bin_set_label(c, keysyms_copy);
    bin_ldr_off(c, 4, 31, 400);
    bin_cmp_reg(c, 3, 4);
    bin_bcond(c, CC_HS, keysyms_done);
    bin_ldr_off(c, 1, 31, 408);
    bin_add_imm(c, 1, 1, 32);
    bin_ldrb_reg(c, 5, 1, 3);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 1, 1, LXW_KEYSYMS);
    bin_strb_reg(c, 5, 1, 3);
    bin_add_imm(c, 3, 3, 1);
    bin_b(c, keysyms_copy);
    bin_set_label(c, keysyms_done);
    bin_set_label(c, keyboard_free);
    bin_ldr_off(c, 0, 31, 408);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, keyboard_done);
    /* MapWindow. */
    bin_add_imm(c, 0, 31, 384);
    bin_movz(c, 1, 8, 0);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_movz(c, 3, 8, 0);
    bin_strb_off(c, 3, 31, 384);
    bin_movz(c, 3, 2, 0);
    bin_strh_off(c, 3, 31, 386);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 0, LXW_WINDOW);
    bin_str_w_off(c, 3, 31, 388);
    bin_add_imm(c, 1, 31, 384);
    bin_movz(c, 2, 8, 0);
    bin_bl(c, win[WIN_X_REQUEST]);
    bin_cbz(c, 0, open_fail);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 3, 31, 8);
    bin_str_off(c, 3, 0, LXW_CUR_W);
    bin_ldr_off(c, 3, 31, 16);
    bin_str_off(c, 3, 0, LXW_CUR_H);
    bin_str_off(c, 0, 22, LG_OPEN);
    bin_movz(c, 3, 1, 0);
    bin_str_off(c, 3, 31, 32);             /* ok */
    bin_b(c, open_done);
    bin_set_label(c, open_fail_body);
    bin_ldr_off(c, 0, 31, 256);
    size_t open_fail_body_free = bin_new_label(c);
    bin_cbz(c, 0, open_fail_body_free);
    bin_bl(c, heap[HEAP_FREE]);
    bin_set_label(c, open_fail_body_free);
    bin_set_label(c, open_fail);
    bin_ldr_off(c, 0, 31, 24);
    bin_bl(c, win[WIN_DESTROY_NS]);
    bin_set_label(c, open_dummyize);
    bin_ldr_off(c, 0, 31, 24);
    bin_str_off(c, 31, 0, 0);
    bin_str_off(c, 31, 0, 8);
    bin_movz(c, 1, 1, 0);
    bin_str_off(c, 1, 0, 16);              /* dummy */
    bin_str_off(c, 1, 0, LXW_CLOSED);
    bin_movz(c, 1, T_WINDOW, 0);
    bin_str_off(c, 1, 0, 24);
    bin_word(c, 0x92800000u | 1u);
    bin_str_off(c, 1, 0, LXW_FD);
    bin_str_off(c, 31, 0, LXW_WINDOW);
    bin_str_off(c, 31, 0, LXW_GC);
    bin_str_off(c, 31, 31, 32);            /* ok false */
    bin_b(c, open_done);
    bin_set_label(c, open_dummy_alloc);
    bin_imm(c, 0, LXW_PIXELS);
    bin_bl(c, heap[HEAP_ALLOC]);
    bin_str_off(c, 0, 31, 24);
    bin_imm(c, 1, LXW_PIXELS);
    bin_bl(c, heap[HEAP_MEMSET0]);
    bin_b(c, open_dummyize);
    bin_set_label(c, open_done);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 32);
    LRET(512);

    /* present(x0 win, x1 framebuffer) -> ok. Pump, copy scaled
       into the window pixels, PutImage, pump again. */
    bin_set_label(c, win[WIN_PRESENT]);
    LFRAME(128);
    bin_str_off(c, 0, 31, 0);
    bin_str_off(c, 1, 31, 8);
    size_t present_false = bin_new_label(c);
    bin_cbz(c, 0, present_false);
    bin_ldr_off(c, 2, 0, 16);
    bin_cbnz(c, 2, present_false);
    bin_ldr_off(c, 2, 0, LXW_CLOSED);
    bin_cbnz(c, 2, present_false);
    bin_cbz(c, 1, present_false);
    bin_ldr_off(c, 2, 1, 8);
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LE, present_false);
    bin_ldr_off(c, 2, 1, 16);
    bin_cmp_imm0(c, 2);
    bin_bcond(c, CC_LE, present_false);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 2, 0, LXW_CLOSED);
    bin_cbnz(c, 2, present_false);
    bin_str_off(c, 31, 31, 16);            /* y */
    size_t present_y = bin_new_label(c);
    size_t present_copy_done = bin_new_label(c);
    bin_set_label(c, present_y);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 8);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, present_copy_done);
    bin_ldr_off(c, 0, 31, 16);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 16);
    bin_mul_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 1, 1, 8);
    bin_sdiv_reg(c, 0, 0, 1);
    bin_str_off(c, 0, 31, 40);             /* sy */
    bin_str_off(c, 31, 31, 24);            /* x */
    size_t present_x = bin_new_label(c);
    size_t present_x_done = bin_new_label(c);
    bin_set_label(c, present_x);
    bin_ldr_off(c, 1, 31, 24);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 0);
    bin_cmp_reg(c, 1, 2);
    bin_bcond(c, CC_HS, present_x_done);
    bin_ldr_off(c, 0, 31, 24);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 8);
    bin_mul_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 0);
    bin_ldr_off(c, 1, 1, 0);
    bin_sdiv_reg(c, 0, 0, 1);
    bin_str_off(c, 0, 31, 48);             /* sx */
    bin_ldr_off(c, 0, 31, 40);
    bin_ldr_off(c, 1, 31, 8);
    bin_ldr_off(c, 1, 1, 8);
    bin_mul_reg(c, 0, 0, 1);
    bin_ldr_off(c, 1, 31, 48);
    bin_add_reg(c, 0, 0, 1);
    bin_movz(c, 2, 3, 0);
    bin_mul_reg(c, 0, 0, 2);
    bin_ldr_off(c, 1, 31, 8);
    bin_add_reg(c, 0, 0, 1);
    bin_add_imm(c, 0, 0, 32);
    bin_ldr_off(c, 1, 31, 16);
    bin_ldr_off(c, 2, 31, 0);
    bin_ldr_off(c, 2, 2, 0);
    bin_mul_reg(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 24);
    bin_add_reg(c, 1, 1, 2);
    bin_lsl_imm(c, 1, 1, 2);
    bin_ldr_off(c, 2, 31, 0);
    bin_add_reg(c, 1, 1, 2);
    bin_imm(c, 2, LXW_PIXELS);
    bin_add_reg(c, 1, 1, 2);
    bin_ldrb_off(c, 2, 0, 0);
    bin_strb_off(c, 2, 1, 0);
    bin_ldrb_off(c, 2, 0, 1);
    bin_strb_off(c, 2, 1, 1);
    bin_ldrb_off(c, 2, 0, 2);
    bin_strb_off(c, 2, 1, 2);
    bin_movz(c, 2, 255, 0);
    bin_strb_off(c, 2, 1, 3);
    bin_ldr_off(c, 1, 31, 24);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 24);
    bin_b(c, present_x);
    bin_set_label(c, present_x_done);
    bin_ldr_off(c, 1, 31, 16);
    bin_add_imm(c, 1, 1, 1);
    bin_str_off(c, 1, 31, 16);
    bin_b(c, present_y);
    bin_set_label(c, present_copy_done);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, win[WIN_X_PRESENT_IMAGE]);
    bin_cbz(c, 0, present_false);
    bin_ldr_off(c, 0, 31, 0);
    bin_bl(c, win[WIN_PUMP]);
    bin_ldr_off(c, 0, 31, 0);
    bin_ldr_off(c, 0, 0, LXW_CLOSED);
    bin_cmp_imm0(c, 0);
    bin_cset(c, 0, CC_EQ);
    size_t present_done = bin_new_label(c);
    bin_b(c, present_done);
    bin_set_label(c, present_false);
    bin_movz(c, 0, 0, 0);
    bin_set_label(c, present_done);
    LRET(128);

    /* Refresh is a Mac notion; on Linux closed is tracked by
       events, so this is a plain return. Map key labels used
       by the Mac runtime point at the Linux mapping. */
    bin_set_label(c, win[WIN_REFRESH]);
    bin_ret(c);
    bin_set_label(c, win[WIN_MAP_KEY]);
    bin_b(c, win[WIN_X_MAP_SYM]);

#undef LSTR
#undef LFRAME
#undef LRET
}

/* ------------------------------------------------------------------ */
/* Windows x86-64: a second numeric encoder plus a PE32+ writer.      */
/* Windows has no stable raw syscall surface for console output, so   */
/* the honest route is a hand-written import table: five kernel32     */
/* functions, plus BCryptGenRandom from bcrypt.dll only when the       */
/* program hashes map keys and needs an operating system seed. Every  */
/* address in the code is RIP-relative, so the image needs no         */
/* relocation fixups and can load at any base under ASLR.             */
/* ------------------------------------------------------------------ */

typedef struct {
    uint8_t *bytes;
    size_t count;
    size_t cap;
    int64_t *labels;
    size_t label_count;
    size_t label_cap;
    struct { size_t at; int kind; size_t label; } *fixups;
    size_t fixup_count;
    size_t fixup_cap;
} X64Code;

/* Fixup kinds: 0 rel32 code label, 1 rip-relative data,
   2 rip-relative import slot. at is the disp32 field offset. */
enum { X_RAX = 0, X_RCX = 1, X_RDX = 2, X_RBX = 3, X_RSP = 4,
       X_RBP = 5, X_RSI = 6, X_RDI = 7, X_R8 = 8, X_R9 = 9,
       X_R10 = 10, X_R11 = 11, X_R12 = 12, X_R13 = 13,
       X_R14 = 14, X_R15 = 15 };
enum { XCC_O = 0, XCC_B = 2, XCC_AE = 3, XCC_E = 4, XCC_NE = 5,
       XCC_BE = 6, XCC_A = 7, XCC_P = 0xA, XCC_NP = 0xB,
       XCC_L = 0xC, XCC_GE = 0xD, XCC_LE = 0xE, XCC_G = 0xF };
/* Import identities. Slots in the combined IAT are assigned per
   program in emit_bin_windows: enabled kernel32 imports first in
   this order, then a null terminator, then bcrypt when present.
   Imports grow only with the features a program uses, so a plain
   program imports the same five kernel32 names as before. */
enum { XIMP_GET_STD_HANDLE = 0, XIMP_WRITE_FILE,
       XIMP_EXIT_PROCESS, XIMP_VIRTUAL_ALLOC, XIMP_VIRTUAL_FREE,
       XIMP_READ_FILE, XIMP_CLOSE_HANDLE, XIMP_CREATE_FILE_W,
       XIMP_GET_FINAL_PATH, XIMP_GET_CURRENT_DIR,
       XIMP_GET_TICK_COUNT64,
       /* Window imports, iteration 21: kernel32 additions,
          then user32, then gdi32. They exist only in window
          programs, so plain programs keep their exact import
          surface and slot order. */
       XIMP_GET_MODULE_HANDLE, XIMP_SLEEP,
       XIMP_MULTI_BYTE_TO_WIDE,
       XIMP_REGISTER_CLASS, XIMP_CREATE_WINDOW,
       XIMP_DEF_WINDOW_PROC, XIMP_PEEK_MESSAGE,
       XIMP_TRANSLATE_MESSAGE, XIMP_DISPATCH_MESSAGE,
       XIMP_DESTROY_WINDOW, XIMP_LOAD_CURSOR,
       XIMP_GET_CLIENT_RECT, XIMP_SHOW_WINDOW,
       XIMP_UPDATE_WINDOW, XIMP_GET_DC, XIMP_RELEASE_DC,
       XIMP_BEGIN_PAINT, XIMP_END_PAINT,
       XIMP_ADJUST_WINDOW_RECT,
       XIMP_STRETCH_DIBITS,
       XIMP_BCRYPT_GEN_RANDOM,
       XIMP_COUNT };
static int x_imp_slot[XIMP_COUNT];
/* Import groups in descriptor order. */
enum { XIMP_KERNEL_FIRST = 0,
       XIMP_USER32_FIRST = XIMP_REGISTER_CLASS,
       XIMP_GDI32_FIRST = XIMP_STRETCH_DIBITS };
/* Windows window runtime labels. */
enum { XWIN_ENQUEUE = 0, XWIN_WNDPROC, XWIN_PUMP,
       XWIN_DESTROY, XWIN_DROP, XWIN_OPEN, XWIN_PRESENT,
       XWIN_POLL, XWIN_CLOSE, XWIN_SLEEP, XWIN_COUNT };

static void x_byte(X64Code *c, uint8_t b) {
    if (c->count == c->cap) {
        c->cap = c->cap ? c->cap * 2 : 1024;
        c->bytes = xrealloc(c->bytes, c->cap);
    }
    c->bytes[c->count++] = b;
}

static void x_u32(X64Code *c, uint32_t v) {
    for (int i = 0; i < 4; i++) x_byte(c, (uint8_t)(v >> (8 * i)));
}

static void x_u64(X64Code *c, uint64_t v) {
    for (int i = 0; i < 8; i++) x_byte(c, (uint8_t)(v >> (8 * i)));
}

static size_t x_new_label(X64Code *c) {
    if (c->label_count == c->label_cap) {
        c->label_cap = c->label_cap ? c->label_cap * 2 : 64;
        c->labels = xrealloc(c->labels,
                             c->label_cap * sizeof(int64_t));
    }
    c->labels[c->label_count] = -1;
    return c->label_count++;
}

static void x_set_label(X64Code *c, size_t label) {
    c->labels[label] = (int64_t)c->count;
}

static void x_fixup(X64Code *c, int kind, size_t label) {
    if (c->fixup_count == c->fixup_cap) {
        c->fixup_cap = c->fixup_cap ? c->fixup_cap * 2 : 64;
        c->fixups = xrealloc(c->fixups,
                             c->fixup_cap * sizeof(*c->fixups));
    }
    c->fixups[c->fixup_count].at = c->count;
    c->fixups[c->fixup_count].kind = kind;
    c->fixups[c->fixup_count].label = label;
    c->fixup_count++;
    x_u32(c, 0);
}

static void x_rex(X64Code *c, int w, int r, int x, int b) {
    x_byte(c, (uint8_t)(0x40 | (w << 3) | (r << 2) | (x << 1) | b));
}

static uint8_t x_modrm(int mod, int reg, int rm) {
    return (uint8_t)((mod << 6) | ((reg & 7) << 3) | (rm & 7));
}

/* mov dst, src (64-bit) */
static void x_mov_rr(X64Code *c, int dst, int src) {
    x_rex(c, 1, src >= 8, 0, dst >= 8);
    x_byte(c, 0x89);
    x_byte(c, x_modrm(3, src, dst));
}

/* mov reg, imm (sign-extended imm32 when it fits, else imm64) */
static void x_mov_ri(X64Code *c, int reg, uint64_t imm) {
    int64_t s = (int64_t)imm;
    if (imm == 0) {
        x_rex(c, 1, reg >= 8, 0, reg >= 8);
        x_byte(c, 0x31);
        x_byte(c, x_modrm(3, reg, reg));
    } else if (s >= INT32_MIN && s <= INT32_MAX) {
        x_rex(c, 1, 0, 0, reg >= 8);
        x_byte(c, 0xC7);
        x_byte(c, x_modrm(3, 0, reg));
        x_u32(c, (uint32_t)imm);
    } else {
        x_rex(c, 1, 0, 0, reg >= 8);
        x_byte(c, (uint8_t)(0xB8 + (reg & 7)));
        x_u64(c, imm);
    }
}

/* group1: add /0, or /1, and /4, sub /5, xor /6, cmp /7 */
static void x_alu_ri(X64Code *c, int ext, int reg, int64_t imm) {
    x_rex(c, 1, 0, 0, reg >= 8);
    if (imm >= -128 && imm <= 127) {
        x_byte(c, 0x83);
        x_byte(c, x_modrm(3, ext, reg));
        x_byte(c, (uint8_t)imm);
    } else {
        x_byte(c, 0x81);
        x_byte(c, x_modrm(3, ext, reg));
        x_u32(c, (uint32_t)imm);
    }
}

/* add 01, or 09, and 21, sub 29, xor 31, cmp 39, test 85:
   opcode dst, src */
static void x_alu_rr(X64Code *c, uint8_t op, int dst, int src) {
    x_rex(c, 1, src >= 8, 0, dst >= 8);
    x_byte(c, op);
    x_byte(c, x_modrm(3, src, dst));
}

static void x_push(X64Code *c, int reg) {
    if (reg >= 8) x_byte(c, 0x41);
    x_byte(c, (uint8_t)(0x50 + (reg & 7)));
}

static void x_pop(X64Code *c, int reg) {
    if (reg >= 8) x_byte(c, 0x41);
    x_byte(c, (uint8_t)(0x58 + (reg & 7)));
}

static void x_ret(X64Code *c) { x_byte(c, 0xC3); }

static void x_jcc(X64Code *c, int cond, size_t label) {
    x_byte(c, 0x0F);
    x_byte(c, (uint8_t)(0x80 + cond));
    x_fixup(c, 0, label);
}

static void x_jmp(X64Code *c, size_t label) {
    x_byte(c, 0xE9);
    x_fixup(c, 0, label);
}

static void x_call(X64Code *c, size_t label) {
    x_byte(c, 0xE8);
    x_fixup(c, 0, label);
}

/* call qword ptr [rip + disp32] through the import slot */
static void x_call_iat(X64Code *c, int import_id) {
    x_byte(c, 0xFF);
    x_byte(c, 0x15);
    x_fixup(c, 2, (size_t)x_imp_slot[import_id]);
}

/* lea reg, [rip + disp32] to a data label */
static void x_lea_data(X64Code *c, int reg, size_t data_label) {
    x_rex(c, 1, reg >= 8, 0, 0);
    x_byte(c, 0x8D);
    x_byte(c, x_modrm(0, reg, 5));
    x_fixup(c, 1, data_label);
}

/* lea reg, [rsp + disp] */
static void x_lea_rsp(X64Code *c, int reg, int32_t disp) {
    x_rex(c, 1, reg >= 8, 0, 0);
    x_byte(c, 0x8D);
    if (disp >= -128 && disp <= 127) {
        x_byte(c, x_modrm(1, reg, 4));
        x_byte(c, 0x24);
        x_byte(c, (uint8_t)disp);
    } else {
        x_byte(c, x_modrm(2, reg, 4));
        x_byte(c, 0x24);
        x_u32(c, (uint32_t)disp);
    }
}

/* mov reg, [rbx + index*8] : value stack slot */
static void x_load_stack(X64Code *c, int reg, int index) {
    x_rex(c, 1, reg >= 8, index >= 8, 0);
    x_byte(c, 0x8B);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)(0xC0 | ((index & 7) << 3) | X_RBX));
}

/* mov [rbx + index*8], reg */
static void x_store_stack(X64Code *c, int reg, int index) {
    x_rex(c, 1, reg >= 8, index >= 8, 0);
    x_byte(c, 0x89);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)(0xC0 | ((index & 7) << 3) | X_RBX));
}

/* mov reg, [r13 + disp32] : local slot */
static void x_load_local(X64Code *c, int reg, uint64_t offset) {
    x_rex(c, 1, reg >= 8, 0, 1);
    x_byte(c, 0x8B);
    x_byte(c, x_modrm(2, reg, X_R13));
    x_u32(c, (uint32_t)offset);
}

/* mov [r13 + disp32], reg */
static void x_store_local(X64Code *c, int reg, uint64_t offset) {
    x_rex(c, 1, reg >= 8, 0, 1);
    x_byte(c, 0x89);
    x_byte(c, x_modrm(2, reg, X_R13));
    x_u32(c, (uint32_t)offset);
}

/* Value stack discipline, mirroring the ARM64 frame: rbx is the
   stack base, r12 the count, r13 the locals base. All three are
   callee-saved in the Windows ABI, so kernel32 calls keep them. */
static void x_push_val(X64Code *c, int reg) {
    x_store_stack(c, reg, X_R12);
    x_alu_ri(c, 0, X_R12, 1);
}

static void x_pop_val(X64Code *c, int reg) {
    x_alu_ri(c, 5, X_R12, 1);
    x_load_stack(c, reg, X_R12);
}

static void x_top_val(X64Code *c, int reg) {
    x_mov_rr(c, X_R10, X_R12);
    x_alu_ri(c, 5, X_R10, 1);
    x_load_stack(c, reg, X_R10);
}

static void x_store_top(X64Code *c, int reg) {
    x_mov_rr(c, X_R10, X_R12);
    x_alu_ri(c, 5, X_R10, 1);
    x_store_stack(c, reg, X_R10);
}

/* setcc byte in al or cl, then zero-extend the 32-bit register */
static void x_setcc(X64Code *c, int cond, int byte_reg) {
    x_byte(c, 0x0F);
    x_byte(c, (uint8_t)(0x90 + cond));
    x_byte(c, x_modrm(3, 0, byte_reg));
    x_byte(c, 0x0F);
    x_byte(c, 0xB6);
    x_byte(c, x_modrm(3, byte_reg, byte_reg));
}

/* mov reg, [base + disp32] / mov [base + disp32], reg /
   lea reg, [base + disp32]. A stack-pointer base needs a SIB
   byte; every other base encodes directly. */
static void x_mem_op(X64Code *c, uint8_t op, int reg, int base,
                     int32_t disp) {
    x_rex(c, 1, reg >= 8, 0, base >= 8);
    x_byte(c, op);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, reg, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, reg, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
}
static void x_load_mem(X64Code *c, int reg, int base, int32_t disp) {
    x_mem_op(c, 0x8B, reg, base, disp);
}
static void x_store_mem(X64Code *c, int reg, int base, int32_t disp) {
    x_mem_op(c, 0x89, reg, base, disp);
}
static void x_lea_mem(X64Code *c, int reg, int base, int32_t disp) {
    x_mem_op(c, 0x8D, reg, base, disp);
}
/* movzx reg, byte [base + index] */
static void x_load_byte(X64Code *c, int reg, int base, int index) {
    if (reg >= 8 || index >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, index >= 8, base >= 8);
    }
    x_byte(c, 0x0F);
    x_byte(c, 0xB6);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)(((index & 7) << 3) | (base & 7)));
}
/* mov byte [base + index], reg low byte */
static void x_store_byte(X64Code *c, int reg, int base, int index) {
    if (reg >= 4 || index >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, index >= 8, base >= 8);
    }
    x_byte(c, 0x88);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)(((index & 7) << 3) | (base & 7)));
}
/* mov byte [base + disp32], reg low byte */
static void x_store_byte_imm(X64Code *c, int base, int32_t disp,
                             int reg) {
    if (reg >= 4 || base >= 8) {
        x_rex(c, 0, reg >= 8, 0, base >= 8);
    }
    x_byte(c, 0x88);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, reg, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, reg, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
}
/* lea reg, [rip + disp32] to a code label (window procedure). */
static void x_lea_code(X64Code *c, int reg, size_t label) {
    x_rex(c, 1, reg >= 8, 0, 0);
    x_byte(c, 0x8D);
    x_byte(c, x_modrm(0, reg, 5));
    x_fixup(c, 0, label);
}
/* mov reg32, [base + disp32], zero-extended */
static void x_load_dword_disp(X64Code *c, int reg, int base,
                              int32_t disp) {
    if (reg >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, 0, base >= 8);
    }
    x_byte(c, 0x8B);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, reg, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, reg, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
}
/* mov [base + disp32], reg32 */
static void x_store_dword_reg(X64Code *c, int reg, int base,
                              int32_t disp) {
    if (reg >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, 0, base >= 8);
    }
    x_byte(c, 0x89);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, reg, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, reg, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
}
/* mov dword [base + disp32], imm32 */
static void x_store_dword_imm(X64Code *c, int base, int32_t disp,
                              uint32_t imm) {
    if (base >= 8) x_rex(c, 0, 0, 0, 1);
    x_byte(c, 0xC7);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, 0, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, 0, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
    x_u32(c, imm);
}
/* mov word [base + disp32], imm16 */
static void x_store_word_imm(X64Code *c, int base, int32_t disp,
                             uint16_t imm) {
    x_byte(c, 0x66);
    if (base >= 8) x_rex(c, 0, 0, 0, 1);
    x_byte(c, 0xC7);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, 0, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, 0, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
    x_byte(c, (uint8_t)imm);
    x_byte(c, (uint8_t)(imm >> 8));
}
/* mov reg32, [base + index*4] zero-extended / mov [base +
   index*4], reg32: base 1000000000 limbs for float printing. */
static void x_load_limb_at(X64Code *c, int reg, int base, int index) {
    if (reg >= 8 || index >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, index >= 8, base >= 8);
    }
    x_byte(c, 0x8B);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)((2 << 6) | ((index & 7) << 3) | (base & 7)));
}
static void x_store_limb_at(X64Code *c, int reg, int base, int index) {
    if (reg >= 8 || index >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, index >= 8, base >= 8);
    }
    x_byte(c, 0x89);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)((2 << 6) | ((index & 7) << 3) | (base & 7)));
}
static void x_shl_imm(X64Code *c, int reg, int shift) {
    x_rex(c, 1, 0, 0, reg >= 8);
    x_byte(c, 0xC1);
    x_byte(c, x_modrm(3, 4, reg));
    x_byte(c, (uint8_t)shift);
}
static void x_shr_imm(X64Code *c, int reg, int shift) {
    x_rex(c, 1, 0, 0, reg >= 8);
    x_byte(c, 0xC1);
    x_byte(c, x_modrm(3, 5, reg));
    x_byte(c, (uint8_t)shift);
}
/* imul dst, src (64-bit) */
static void x_imul_rr(X64Code *c, int dst, int src) {
    x_rex(c, 1, dst >= 8, 0, src >= 8);
    x_byte(c, 0x0F);
    x_byte(c, 0xAF);
    x_byte(c, x_modrm(3, dst, src));
}
/* Load or store a value-stack entry counted from the top:
   back 1 is the top, back 2 below it. Uses r10 as scratch. */
static void x_load_at(X64Code *c, int reg, int back) {
    x_mov_rr(c, X_R10, X_R12);
    x_alu_ri(c, 5, X_R10, back);
    x_load_stack(c, reg, X_R10);
}
static void x_store_at(X64Code *c, int reg, int back) {
    x_mov_rr(c, X_R10, X_R12);
    x_alu_ri(c, 5, X_R10, back);
    x_store_stack(c, reg, X_R10);
}
static void x_zero_local(X64Code *c, uint64_t offset) {
    x_byte(c, 0x49); x_byte(c, 0xC7);
    x_byte(c, x_modrm(2, 0, X_R13));
    x_u32(c, (uint32_t)offset);
    x_u32(c, 0);
}

/* Align rsp to 16 and reserve the 32 byte shadow space the
   Windows ABI requires before a call. Destroys the frame, so it
   is used only on exit paths and inside helpers that keep their
   return state in rbp. */
static void x_align_for_call(X64Code *c) {
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);                    /* and rsp, -16 */
    x_alu_ri(c, 5, X_RSP, 32);          /* sub rsp, 32 */
}

static void x_exit_with(X64Code *c, int reg) {
    if (reg != X_RCX) x_mov_rr(c, X_RCX, reg);
    x_align_for_call(c);
    x_call_iat(c, XIMP_EXIT_PROCESS);
    x_byte(c, 0xCC);                    /* unreachable */
}


/* x64 heap runtime, mirroring the ARM64 one: same object layout,
   same allocator, same budget and traps. Arguments in rcx, rdx,
   r8; result in rax; rbx, r12, r13, r14 preserved. Allocator
   state is pointed to by r14. Chunks come from VirtualAlloc;
   blocks above 512 KiB are allocated directly and released with
   VirtualFree, marked by the low bit of the block size. */
/* Print float helper, iteration 20: rax holds the double bits.
   Mirrors format_float_g15 step for step, like the ARM64 helper:
   decompose, exact integer in base 1000000000 limbs on the
   stack, round to 15 significant digits ties to even, %g layout,
   write through the write helper. No allocation, so the
   allocation budget does not move. rbx, r12, r13, r14 are
   untouched; r15 holds the output length and is saved and
   restored here. Stack layout: out 0..63, digits s 64..863,
   limbs 864..1247, reversed top digits 1248..1263, variable
   slots from 1408. Registers: r8 sign, r9 exponent field then
   outer counter, r10 decimal exponent, r11 limb count. */
#define XF_ND 1408
#define XF_EXP10 1416
#define XF_KEPT 1424
#define XF_STEPS 1432
#define XF_CHUNK 1440
#define XF_REST 1448
#define XF_M 1456
#define XF_FACTOR 1464
#define XF_CARRY 1472
#define XF_LIMBVAL 1480
#define XF_DIV 1488
#define XF_RD 1496

static void xf_append(X64Code *c) {
    /* Character in rax, length in r15. Clobbers rsi. */
    x_lea_rsp(c, X_RSI, 0);
    x_store_byte(c, X_RAX, X_RSI, X_R15);
    x_alu_ri(c, 0, X_R15, 1);
}
static void xf_append_imm(X64Code *c, int ch) {
    x_mov_ri(c, X_RAX, (uint64_t)ch);
    xf_append(c);
}
static void xf_load_s(X64Code *c, int index) {
    x_lea_rsp(c, X_RSI, 64);
    x_load_byte(c, X_RAX, X_RSI, index);
}
static void xf_store_s(X64Code *c, int index) {
    x_lea_rsp(c, X_RSI, 64);
    x_store_byte(c, X_RAX, X_RSI, index);
}
static void xf_load_limb(X64Code *c, int index) {
    x_lea_rsp(c, X_RSI, 864);
    x_load_limb_at(c, X_RAX, X_RSI, index);
}
static void xf_store_limb(X64Code *c, int index) {
    x_lea_rsp(c, X_RSI, 864);
    x_store_limb_at(c, X_RAX, X_RSI, index);
}
static void xf_div(X64Code *c, int reg) {
    /* Unsigned divide rax by reg: quotient rax, remainder rdx. */
    x_byte(c, 0x31); x_byte(c, 0xD2);  /* xor edx, edx */
    x_rex(c, 1, 0, 0, reg >= 8);
    x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 6, reg));
}
static void xf_idiv(X64Code *c, int reg) {
    x_byte(c, 0x48); x_byte(c, 0x99);  /* cqo */
    x_rex(c, 1, 0, 0, reg >= 8);
    x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 7, reg));
}
static void xf_neg(X64Code *c, int reg) {
    x_rex(c, 1, 0, 0, reg >= 8);
    x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 3, reg));
}
static void xf_load_slot(X64Code *c, int reg, int off) {
    x_load_mem(c, reg, X_RSP, off);
}
static void xf_store_slot(X64Code *c, int reg, int off) {
    x_store_mem(c, reg, X_RSP, off);
}

static void x_emit_print_float(X64Code *c, size_t label,
                               size_t lbl_write) {
    x_set_label(c, label);
    size_t l_nosign = x_new_label(c);
    size_t l_finite = x_new_label(c);
    size_t l_inf = x_new_label(c);
    size_t l_write = x_new_label(c);
    size_t l_normal = x_new_label(c);
    size_t l_sub = x_new_label(c);
    size_t l_limbs = x_new_label(c);
    size_t l_init_loop = x_new_label(c);
    size_t l_init_done = x_new_label(c);
    size_t l_neg_e = x_new_label(c);
    size_t l_rest_loop = x_new_label(c);
    size_t l_rest_done = x_new_label(c);
    size_t l_mul_init = x_new_label(c);
    size_t l_outer = x_new_label(c);
    size_t l_use_rest = x_new_label(c);
    size_t l_have_factor = x_new_label(c);
    size_t l_inner = x_new_label(c);
    size_t l_inner_done = x_new_label(c);
    size_t l_carry_loop = x_new_label(c);
    size_t l_outer_next = x_new_label(c);
    size_t l_mul_done = x_new_label(c);
    size_t l_rev_loop = x_new_label(c);
    size_t l_rev_done = x_new_label(c);
    size_t l_rev_copy = x_new_label(c);
    size_t l_rev_copy_done = x_new_label(c);
    size_t l_limb_digits = x_new_label(c);
    size_t l_div_loop = x_new_label(c);
    size_t l_div_done = x_new_label(c);
    size_t l_digits_done = x_new_label(c);
    size_t l_kept_nd = x_new_label(c);
    size_t l_kept_store = x_new_label(c);
    size_t l_sticky_loop = x_new_label(c);
    size_t l_sticky_done = x_new_label(c);
    size_t l_sticky_next = x_new_label(c);
    size_t l_up = x_new_label(c);
    size_t l_inc_loop = x_new_label(c);
    size_t l_inc_digit = x_new_label(c);
    size_t l_inc_over = x_new_label(c);
    size_t l_strip = x_new_label(c);
    size_t l_format = x_new_label(c);
    size_t l_sci = x_new_label(c);
    size_t l_sci_loop = x_new_label(c);
    size_t l_sci_exp = x_new_label(c);
    size_t l_sci_plus = x_new_label(c);
    size_t l_sci_digits = x_new_label(c);
    size_t l_sci_two = x_new_label(c);
    size_t l_fixed_int = x_new_label(c);
    size_t l_fi_loop = x_new_label(c);
    size_t l_fi_digit = x_new_label(c);
    size_t l_fi_next = x_new_label(c);
    size_t l_fi_frac = x_new_label(c);
    size_t l_fi_frac_loop = x_new_label(c);
    size_t l_fixed_frac = x_new_label(c);
    size_t l_ff_zero_loop = x_new_label(c);
    size_t l_ff_digits = x_new_label(c);
    size_t l_ff_loop = x_new_label(c);

    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_push(c, X_R15);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);                    /* and rsp, -16 */
    x_alu_ri(c, 5, X_RSP, 2048);
    x_mov_ri(c, X_R15, 0);              /* pos */
    x_mov_rr(c, X_R8, X_RAX);
    x_shr_imm(c, X_R8, 63);             /* sign */
    x_mov_rr(c, X_R9, X_RAX);
    x_shr_imm(c, X_R9, 52);
    x_alu_ri(c, 4, X_R9, 2047);         /* exponent field */
    x_mov_ri(c, X_RCX, (1ULL << 52) - 1);
    x_alu_rr(c, 0x21, X_RAX, X_RCX);    /* frac */
    xf_store_slot(c, X_RAX, XF_M);
    x_alu_ri(c, 7, X_R8, 0);
    x_jcc(c, XCC_E, l_nosign);
    xf_append_imm(c, '-');
    x_set_label(c, l_nosign);
    x_alu_ri(c, 7, X_R9, 2047);
    x_jcc(c, XCC_NE, l_finite);
    xf_load_slot(c, X_RAX, XF_M);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_E, l_inf);
    xf_append_imm(c, 'n');
    xf_append_imm(c, 'a');
    xf_append_imm(c, 'n');
    x_jmp(c, l_write);
    x_set_label(c, l_inf);
    xf_append_imm(c, 'i');
    xf_append_imm(c, 'n');
    xf_append_imm(c, 'f');
    x_jmp(c, l_write);
    x_set_label(c, l_finite);
    x_alu_ri(c, 7, X_R9, 0);
    x_jcc(c, XCC_NE, l_normal);
    xf_load_slot(c, X_RAX, XF_M);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_NE, l_sub);
    xf_append_imm(c, '0');
    x_jmp(c, l_write);
    x_set_label(c, l_sub);
    x_mov_ri(c, X_R10, (uint64_t)-1074);
    x_jmp(c, l_limbs);
    x_set_label(c, l_normal);
    xf_load_slot(c, X_RAX, XF_M);
    x_mov_ri(c, X_RCX, 1ULL << 52);
    x_alu_rr(c, 0x09, X_RAX, X_RCX);    /* m */
    xf_store_slot(c, X_RAX, XF_M);
    x_mov_rr(c, X_R10, X_R9);
    x_alu_ri(c, 5, X_R10, 1075);        /* e2 */
    x_set_label(c, l_limbs);
    x_mov_ri(c, X_R11, 0);              /* nl */
    x_set_label(c, l_init_loop);
    xf_load_slot(c, X_RAX, XF_M);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_E, l_init_done);
    x_mov_ri(c, X_RCX, 1000000000ULL);
    xf_div(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_M);
    x_mov_rr(c, X_RAX, X_RDX);
    xf_store_limb(c, X_R11);
    x_alu_ri(c, 0, X_R11, 1);
    x_jmp(c, l_init_loop);
    x_set_label(c, l_init_done);
    x_alu_ri(c, 7, X_R10, 0);
    x_jcc(c, XCC_L, l_neg_e);
    x_mov_rr(c, X_RAX, X_R10);
    x_mov_ri(c, X_RCX, 30);
    xf_idiv(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_STEPS);
    x_mov_ri(c, X_RAX, 1);
    x_mov_rr(c, X_RCX, X_RDX);
    x_rex(c, 1, 0, 0, 0);
    x_byte(c, 0xD3);
    x_byte(c, x_modrm(3, 4, X_RAX));    /* shl rax, cl */
    xf_store_slot(c, X_RAX, XF_REST);
    x_mov_ri(c, X_RAX, 1ULL << 30);
    xf_store_slot(c, X_RAX, XF_CHUNK);
    x_mov_ri(c, X_R10, 0);              /* dec_exp */
    x_jmp(c, l_mul_init);
    x_set_label(c, l_neg_e);
    x_mov_rr(c, X_RAX, X_R10);
    xf_neg(c, X_RAX);                   /* k */
    x_mov_ri(c, X_RCX, 13);
    xf_idiv(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_STEPS);
    x_mov_rr(c, X_RCX, X_RDX);          /* k % 13 */
    x_mov_ri(c, X_RAX, 1);              /* rest */
    x_set_label(c, l_rest_loop);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_E, l_rest_done);
    x_mov_ri(c, X_RSI, 5);
    x_imul_rr(c, X_RAX, X_RSI);
    x_alu_ri(c, 5, X_RCX, 1);
    x_jmp(c, l_rest_loop);
    x_set_label(c, l_rest_done);
    xf_store_slot(c, X_RAX, XF_REST);
    x_mov_ri(c, X_RAX, 1220703125ULL);
    xf_store_slot(c, X_RAX, XF_CHUNK);
    x_set_label(c, l_mul_init);
    x_mov_ri(c, X_R9, 0);               /* i */
    x_set_label(c, l_outer);
    xf_load_slot(c, X_RAX, XF_STEPS);
    x_alu_rr(c, 0x39, X_R9, X_RAX);
    x_jcc(c, XCC_G, l_mul_done);
    x_alu_rr(c, 0x39, X_R9, X_RAX);
    x_jcc(c, XCC_E, l_use_rest);
    xf_load_slot(c, X_RAX, XF_CHUNK);
    x_jmp(c, l_have_factor);
    x_set_label(c, l_use_rest);
    xf_load_slot(c, X_RAX, XF_REST);
    x_set_label(c, l_have_factor);
    x_alu_ri(c, 7, X_RAX, 1);
    x_jcc(c, XCC_E, l_outer_next);
    xf_store_slot(c, X_RAX, XF_FACTOR);
    x_mov_ri(c, X_RAX, 0);
    xf_store_slot(c, X_RAX, XF_CARRY);
    x_mov_ri(c, X_RDI, 0);              /* j */
    x_set_label(c, l_inner);
    x_alu_rr(c, 0x39, X_RDI, X_R11);
    x_jcc(c, XCC_GE, l_inner_done);
    xf_load_limb(c, X_RDI);
    xf_load_slot(c, X_RSI, XF_FACTOR);
    x_imul_rr(c, X_RAX, X_RSI);
    xf_load_slot(c, X_RSI, XF_CARRY);
    x_alu_rr(c, 0x01, X_RAX, X_RSI);
    x_mov_ri(c, X_RCX, 1000000000ULL);
    xf_div(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_CARRY);
    x_mov_rr(c, X_RAX, X_RDX);
    xf_store_limb(c, X_RDI);
    x_alu_ri(c, 0, X_RDI, 1);
    x_jmp(c, l_inner);
    x_set_label(c, l_inner_done);
    x_set_label(c, l_carry_loop);
    xf_load_slot(c, X_RAX, XF_CARRY);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_E, l_outer_next);
    x_mov_ri(c, X_RCX, 1000000000ULL);
    xf_div(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_CARRY);
    x_mov_rr(c, X_RAX, X_RDX);
    xf_store_limb(c, X_R11);
    x_alu_ri(c, 0, X_R11, 1);
    x_jmp(c, l_carry_loop);
    x_set_label(c, l_outer_next);
    x_alu_ri(c, 0, X_R9, 1);
    x_jmp(c, l_outer);
    x_set_label(c, l_mul_done);
    x_mov_ri(c, X_RAX, 0);
    xf_store_slot(c, X_RAX, XF_ND);
    x_mov_rr(c, X_RCX, X_R11);
    x_alu_ri(c, 5, X_RCX, 1);
    xf_load_limb(c, X_RCX);
    x_mov_rr(c, X_RDI, X_RAX);          /* top */
    x_mov_ri(c, X_RCX, 0);              /* rev count */
    x_set_label(c, l_rev_loop);
    x_alu_ri(c, 7, X_RDI, 0);
    x_jcc(c, XCC_E, l_rev_done);
    x_mov_rr(c, X_RAX, X_RDI);
    x_mov_ri(c, X_RSI, 10);
    xf_div(c, X_RSI);
    x_mov_rr(c, X_RDI, X_RAX);
    x_mov_rr(c, X_RAX, X_RDX);
    x_lea_rsp(c, X_RSI, 1248);
    x_store_byte(c, X_RAX, X_RSI, X_RCX);
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_rev_loop);
    x_set_label(c, l_rev_done);
    x_set_label(c, l_rev_copy);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_E, l_rev_copy_done);
    x_alu_ri(c, 5, X_RCX, 1);
    x_lea_rsp(c, X_RSI, 1248);
    x_load_byte(c, X_RAX, X_RSI, X_RCX);
    xf_load_slot(c, X_RDI, XF_ND);
    xf_store_s(c, X_RDI);
    x_alu_ri(c, 0, X_RDI, 1);
    xf_store_slot(c, X_RDI, XF_ND);
    x_jmp(c, l_rev_copy);
    x_set_label(c, l_rev_copy_done);
    x_mov_rr(c, X_R9, X_R11);
    x_alu_ri(c, 5, X_R9, 2);            /* j = nl - 2 */
    x_set_label(c, l_limb_digits);
    x_alu_ri(c, 7, X_R9, 0);
    x_jcc(c, XCC_L, l_digits_done);
    xf_load_limb(c, X_R9);
    xf_store_slot(c, X_RAX, XF_LIMBVAL);
    x_mov_ri(c, X_RAX, 100000000ULL);
    xf_store_slot(c, X_RAX, XF_DIV);
    x_set_label(c, l_div_loop);
    xf_load_slot(c, X_RAX, XF_DIV);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_E, l_div_done);
    xf_load_slot(c, X_RAX, XF_LIMBVAL);
    xf_load_slot(c, X_RCX, XF_DIV);
    xf_div(c, X_RCX);                   /* limb / div */
    x_mov_ri(c, X_RCX, 10);
    xf_div(c, X_RCX);
    x_mov_rr(c, X_RAX, X_RDX);          /* digit */
    xf_load_slot(c, X_RDI, XF_ND);
    xf_store_s(c, X_RDI);
    x_alu_ri(c, 0, X_RDI, 1);
    xf_store_slot(c, X_RDI, XF_ND);
    xf_load_slot(c, X_RAX, XF_DIV);
    x_mov_ri(c, X_RCX, 10);
    xf_div(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_DIV);
    x_jmp(c, l_div_loop);
    x_set_label(c, l_div_done);
    x_alu_ri(c, 5, X_R9, 1);
    x_jmp(c, l_limb_digits);
    x_set_label(c, l_digits_done);
    xf_load_slot(c, X_RAX, XF_ND);
    x_alu_ri(c, 5, X_RAX, 1);
    x_alu_rr(c, 0x01, X_RAX, X_R10);
    xf_store_slot(c, X_RAX, XF_EXP10);
    xf_load_slot(c, X_RAX, XF_ND);
    x_alu_ri(c, 7, X_RAX, 15);
    x_jcc(c, XCC_LE, l_kept_nd);
    x_mov_ri(c, X_RAX, 15);
    x_jmp(c, l_kept_store);
    x_set_label(c, l_kept_nd);
    xf_load_slot(c, X_RAX, XF_ND);
    x_set_label(c, l_kept_store);
    xf_store_slot(c, X_RAX, XF_KEPT);
    xf_load_slot(c, X_RAX, XF_ND);
    x_alu_ri(c, 7, X_RAX, 15);
    x_jcc(c, XCC_LE, l_strip);
    x_mov_ri(c, X_RCX, 15);
    xf_load_s(c, X_RCX);
    xf_store_slot(c, X_RAX, XF_RD);
    x_mov_ri(c, X_RDI, 0);              /* sticky */
    x_mov_ri(c, X_RCX, 16);             /* i */
    x_set_label(c, l_sticky_loop);
    xf_load_slot(c, X_RAX, XF_ND);
    x_alu_rr(c, 0x39, X_RCX, X_RAX);
    x_jcc(c, XCC_GE, l_sticky_done);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_E, l_sticky_next);
    x_mov_ri(c, X_RDI, 1);
    x_set_label(c, l_sticky_next);
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_sticky_loop);
    x_set_label(c, l_sticky_done);
    xf_load_slot(c, X_RAX, XF_RD);
    x_alu_ri(c, 7, X_RAX, 5);
    x_jcc(c, XCC_G, l_up);
    x_jcc(c, XCC_L, l_strip);
    x_alu_ri(c, 7, X_RDI, 0);
    x_jcc(c, XCC_NE, l_up);
    x_mov_ri(c, X_RCX, 14);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 4, X_RAX, 1);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_E, l_strip);
    x_set_label(c, l_up);
    x_mov_ri(c, X_RCX, 14);             /* i */
    x_set_label(c, l_inc_loop);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_L, l_inc_over);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 7, X_RAX, 9);
    x_jcc(c, XCC_NE, l_inc_digit);
    x_mov_ri(c, X_RAX, 0);
    xf_store_s(c, X_RCX);
    x_alu_ri(c, 5, X_RCX, 1);
    x_jmp(c, l_inc_loop);
    x_set_label(c, l_inc_digit);
    x_alu_ri(c, 0, X_RAX, 1);
    xf_store_s(c, X_RCX);
    x_jmp(c, l_strip);
    x_set_label(c, l_inc_over);
    x_mov_ri(c, X_RCX, 0);
    x_mov_ri(c, X_RAX, 1);
    xf_store_s(c, X_RCX);
    xf_load_slot(c, X_RAX, XF_EXP10);
    x_alu_ri(c, 0, X_RAX, 1);
    xf_store_slot(c, X_RAX, XF_EXP10);
    x_set_label(c, l_strip);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_ri(c, 7, X_RAX, 1);
    x_jcc(c, XCC_LE, l_format);
    x_mov_rr(c, X_RCX, X_RAX);
    x_alu_ri(c, 5, X_RCX, 1);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_NE, l_format);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_ri(c, 5, X_RAX, 1);
    xf_store_slot(c, X_RAX, XF_KEPT);
    x_jmp(c, l_strip);
    x_set_label(c, l_format);
    xf_load_slot(c, X_RAX, XF_EXP10);
    x_alu_ri(c, 0, X_RAX, 4);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_L, l_sci);
    xf_load_slot(c, X_RAX, XF_EXP10);
    x_alu_ri(c, 7, X_RAX, 15);
    x_jcc(c, XCC_GE, l_sci);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_GE, l_fixed_int);
    x_jmp(c, l_fixed_frac);
    x_set_label(c, l_sci);
    x_mov_ri(c, X_RCX, 0);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_ri(c, 7, X_RAX, 1);
    x_jcc(c, XCC_LE, l_sci_exp);
    xf_append_imm(c, '.');
    x_mov_ri(c, X_RCX, 1);              /* i */
    x_set_label(c, l_sci_loop);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_rr(c, 0x39, X_RCX, X_RAX);
    x_jcc(c, XCC_GE, l_sci_exp);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_sci_loop);
    x_set_label(c, l_sci_exp);
    xf_append_imm(c, 'e');
    xf_load_slot(c, X_RDI, XF_EXP10);   /* ex */
    x_alu_ri(c, 7, X_RDI, 0);
    x_jcc(c, XCC_GE, l_sci_plus);
    xf_append_imm(c, '-');
    xf_neg(c, X_RDI);
    x_jmp(c, l_sci_digits);
    x_set_label(c, l_sci_plus);
    xf_append_imm(c, '+');
    x_set_label(c, l_sci_digits);
    x_alu_ri(c, 7, X_RDI, 100);
    x_jcc(c, XCC_L, l_sci_two);
    x_mov_rr(c, X_RAX, X_RDI);
    x_mov_ri(c, X_RCX, 100);
    xf_div(c, X_RCX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    x_set_label(c, l_sci_two);
    x_mov_rr(c, X_RAX, X_RDI);
    x_mov_ri(c, X_RCX, 10);
    xf_div(c, X_RCX);
    x_mov_ri(c, X_RCX, 10);
    xf_div(c, X_RCX);
    x_mov_rr(c, X_RAX, X_RDX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    x_mov_rr(c, X_RAX, X_RDI);
    x_mov_ri(c, X_RCX, 10);
    xf_div(c, X_RCX);
    x_mov_rr(c, X_RAX, X_RDX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    x_jmp(c, l_write);
    x_set_label(c, l_fixed_int);
    xf_load_slot(c, X_RDI, XF_EXP10);
    x_alu_ri(c, 0, X_RDI, 1);           /* int_digits */
    x_mov_ri(c, X_RCX, 0);              /* i */
    x_set_label(c, l_fi_loop);
    x_alu_rr(c, 0x39, X_RCX, X_RDI);
    x_jcc(c, XCC_GE, l_fi_frac);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_rr(c, 0x39, X_RCX, X_RAX);
    x_jcc(c, XCC_L, l_fi_digit);
    x_mov_ri(c, X_RAX, 48);
    x_jmp(c, l_fi_next);
    x_set_label(c, l_fi_digit);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 0, X_RAX, 48);
    x_set_label(c, l_fi_next);
    xf_append(c);
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_fi_loop);
    x_set_label(c, l_fi_frac);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_rr(c, 0x39, X_RAX, X_RDI);
    x_jcc(c, XCC_LE, l_write);
    xf_append_imm(c, '.');
    x_mov_rr(c, X_RCX, X_RDI);          /* i = int_digits */
    x_set_label(c, l_fi_frac_loop);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_rr(c, 0x39, X_RCX, X_RAX);
    x_jcc(c, XCC_GE, l_write);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_fi_frac_loop);
    x_set_label(c, l_fixed_frac);
    xf_append_imm(c, '0');
    xf_append_imm(c, '.');
    xf_load_slot(c, X_RDI, XF_EXP10);
    xf_neg(c, X_RDI);
    x_alu_ri(c, 5, X_RDI, 1);           /* leading zeros */
    x_mov_ri(c, X_RCX, 0);
    x_set_label(c, l_ff_zero_loop);
    x_alu_rr(c, 0x39, X_RCX, X_RDI);
    x_jcc(c, XCC_GE, l_ff_digits);
    xf_append_imm(c, '0');
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_ff_zero_loop);
    x_set_label(c, l_ff_digits);
    x_mov_ri(c, X_RCX, 0);
    x_set_label(c, l_ff_loop);
    xf_load_slot(c, X_RAX, XF_KEPT);
    x_alu_rr(c, 0x39, X_RCX, X_RAX);
    x_jcc(c, XCC_GE, l_write);
    xf_load_s(c, X_RCX);
    x_alu_ri(c, 0, X_RAX, 48);
    xf_append(c);
    x_alu_ri(c, 0, X_RCX, 1);
    x_jmp(c, l_ff_loop);
    x_set_label(c, l_write);
    x_lea_rsp(c, X_RCX, 0);
    x_mov_rr(c, X_RDX, X_R15);
    x_call(c, lbl_write);
    x_lea_mem(c, X_RSP, X_RBP, -8);
    x_pop(c, X_R15);
    x_pop(c, X_RBP);
    x_ret(c);
}

#undef XF_ND
#undef XF_EXP10
#undef XF_KEPT
#undef XF_STEPS
#undef XF_CHUNK
#undef XF_REST
#undef XF_M
#undef XF_FACTOR
#undef XF_CARRY
#undef XF_LIMBVAL
#undef XF_DIV
#undef XF_RD

static void x_emit_heap(X64Code *c, const size_t *trap_stub,
                        size_t *heap, size_t shape_meta_label,
                        bool uses_maps, const size_t *io,
                        bool uses_files, const size_t *win,
                        bool uses_window) {
    /* init: VirtualAlloc the first chunk, r14 points at it. */
    x_set_label(c, heap[HEAP_INIT]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);                    /* and rsp, -16 */
    x_alu_ri(c, 5, X_RSP, 32);
    x_mov_ri(c, X_RCX, 0);
    x_mov_ri(c, X_RDX, 1048576);
    x_mov_ri(c, X_R8, 0x3000);          /* COMMIT | RESERVE */
    x_mov_ri(c, X_R9, 4);               /* PAGE_READWRITE */
    x_call_iat(c, XIMP_VIRTUAL_ALLOC);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, trap_stub[TRAP_ALLOC_FAIL]);
    x_mov_rr(c, X_R14, X_RAX);
    x_lea_mem(c, X_RCX, X_RAX, 4096);
    x_store_mem(c, X_RCX, X_R14, 8);
    x_lea_mem(c, X_RCX, X_RAX, 1048576);
    x_store_mem(c, X_RCX, X_R14, 16);
    if (uses_maps) {
        /* Seed the map hash from the operating system.
           BCryptGenRandom with a null algorithm handle and
           BCRYPT_USE_SYSTEM_PREFERRED_RNG (2) is the documented
           system random source. It is imported only for map
           programs. A failed call falls back to mixing the time
           stamp counter, heap address, and stack address. That
           fallback is weaker and exists so a failed call cannot
           make maps unusable. */
        x_mov_ri(c, X_RCX, 0);
        x_lea_mem(c, X_RDX, X_R14, 32);
        x_mov_ri(c, X_R8, 8);
        x_mov_ri(c, X_R9, 2);
        x_call_iat(c, XIMP_BCRYPT_GEN_RANDOM);
        x_alu_rr(c, 0x85, X_RAX, X_RAX);
        size_t seed_done = x_new_label(c);
        size_t seed_fallback = x_new_label(c);
        x_jcc(c, XCC_NE, seed_fallback);
        x_jmp(c, seed_done);
        x_set_label(c, seed_fallback);
        x_byte(c, 0x0F); x_byte(c, 0x31);  /* rdtsc */
        x_shl_imm(c, X_RDX, 32);
        x_alu_rr(c, 0x09, X_RAX, X_RDX);
        x_alu_rr(c, 0x31, X_RAX, X_R14);
        x_alu_rr(c, 0x31, X_RAX, X_RSP);
        x_store_mem(c, X_RAX, X_R14, 32);
        x_set_label(c, seed_done);
        x_load_mem(c, X_RAX, X_R14, 32);
        x_alu_rr(c, 0x85, X_RAX, X_RAX);
        size_t seed_nonzero = x_new_label(c);
        x_jcc(c, XCC_NE, seed_nonzero);
        x_mov_ri(c, X_RAX, 1);
        x_store_mem(c, X_RAX, X_R14, 32);
        x_set_label(c, seed_nonzero);
    }
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* alloc(rcx size) -> rax object pointer */
    x_set_label(c, heap[HEAP_ALLOC]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);
    x_alu_ri(c, 5, X_RSP, 64);
    /* locals: [rsp+32] need, [rsp+40] chunk */
    x_load_mem(c, X_RAX, X_R14, 24);
    x_alu_ri(c, 0, X_RAX, 1);
    x_store_mem(c, X_RAX, X_R14, 24);
    x_mov_ri(c, X_RDX, DEFAULT_MAX_ALLOCS);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_A, trap_stub[TRAP_ALLOC_BUDGET]);
    size_t alloc_body = x_new_label(c);
    x_jmp(c, alloc_body);
    /* Raw allocation for nested clone copies: the top clone
       already counted one allocation, like the interpreter. */
    x_set_label(c, heap[HEAP_ALLOC_RAW]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);
    x_alu_ri(c, 5, X_RSP, 64);
    x_jmp(c, alloc_body);
    /* Soft allocation for map growth and key copies: counted,
       but the interpreter does not check those two counts, so
       native code does not trap on them either. */
    x_set_label(c, heap[HEAP_ALLOC_SOFT]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);
    x_alu_ri(c, 5, X_RSP, 64);
    x_load_mem(c, X_RAX, X_R14, 24);
    x_alu_ri(c, 0, X_RAX, 1);
    x_store_mem(c, X_RAX, X_R14, 24);
    x_set_label(c, alloc_body);
    x_mov_ri(c, X_RDX, 1ULL << 62);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, trap_stub[TRAP_ALLOC_FAIL]);
    x_alu_ri(c, 0, X_RCX, 31);
    x_shr_imm(c, X_RCX, 4);
    x_shl_imm(c, X_RCX, 4);             /* need */
    x_alu_ri(c, 7, X_RCX, 32);
    size_t alloc_need_ok = x_new_label(c);
    x_jcc(c, XCC_AE, alloc_need_ok);
    x_mov_ri(c, X_RCX, 32);
    x_set_label(c, alloc_need_ok);
    /* mov [rsp+32], rcx */
    x_byte(c, 0x48); x_byte(c, 0x89); x_byte(c, 0x4C);
    x_byte(c, 0x24); x_byte(c, 32);
    /* Large blocks go direct to VirtualAlloc. */
    x_mov_ri(c, X_RDX, 524288);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    size_t alloc_list = x_new_label(c);
    x_jcc(c, XCC_BE, alloc_list);
    x_mov_rr(c, X_RDX, X_RCX);
    x_mov_ri(c, X_RCX, 0);
    x_mov_ri(c, X_R8, 0x3000);
    x_mov_ri(c, X_R9, 4);
    x_call_iat(c, XIMP_VIRTUAL_ALLOC);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, trap_stub[TRAP_ALLOC_FAIL]);
    /* mov rcx, [rsp+32] ; or rcx, 1 ; mov [rax], rcx */
    x_byte(c, 0x48); x_byte(c, 0x8B); x_byte(c, 0x4C);
    x_byte(c, 0x24); x_byte(c, 32);
    x_alu_ri(c, 1, X_RCX, 1);
    x_store_mem(c, X_RCX, X_RAX, 0);
    x_lea_mem(c, X_RAX, X_RAX, 16);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);
    /* Free list first fit: rax current, rdx previous. */
    x_set_label(c, alloc_list);
    x_load_mem(c, X_RAX, X_R14, 0);
    x_mov_ri(c, X_RDX, 0);
    size_t alloc_loop = x_new_label(c);
    size_t alloc_bump = x_new_label(c);
    size_t alloc_found = x_new_label(c);
    x_set_label(c, alloc_loop);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, alloc_bump);
    x_load_mem(c, X_R8, X_RAX, 0);      /* block size */
    x_alu_rr(c, 0x39, X_R8, X_RCX);
    x_jcc(c, XCC_AE, alloc_found);
    x_mov_rr(c, X_RDX, X_RAX);
    x_load_mem(c, X_RAX, X_RAX, 8);
    x_jmp(c, alloc_loop);
    x_set_label(c, alloc_found);
    x_load_mem(c, X_R9, X_RAX, 8);      /* next */
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    size_t alloc_head = x_new_label(c);
    size_t alloc_unlinked = x_new_label(c);
    x_jcc(c, XCC_E, alloc_head);
    x_store_mem(c, X_R9, X_RDX, 8);
    x_jmp(c, alloc_unlinked);
    x_set_label(c, alloc_head);
    x_store_mem(c, X_R9, X_R14, 0);
    x_set_label(c, alloc_unlinked);
    x_mov_rr(c, X_R9, X_R8);
    x_alu_rr(c, 0x29, X_R9, X_RCX);     /* remainder */
    x_alu_ri(c, 7, X_R9, 32);
    size_t alloc_whole = x_new_label(c);
    x_jcc(c, XCC_B, alloc_whole);
    x_store_mem(c, X_RCX, X_RAX, 0);    /* split */
    x_mov_rr(c, X_R10, X_RAX);
    x_alu_rr(c, 0x01, X_R10, X_RCX);
    x_store_mem(c, X_R9, X_R10, 0);
    x_load_mem(c, X_R9, X_R14, 0);
    x_store_mem(c, X_R9, X_R10, 8);
    x_store_mem(c, X_R10, X_R14, 0);
    x_set_label(c, alloc_whole);
    x_lea_mem(c, X_RAX, X_RAX, 16);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);
    /* Bump inside the arena, or a fresh VirtualAlloc chunk. */
    x_set_label(c, alloc_bump);
    x_load_mem(c, X_RAX, X_R14, 8);
    x_load_mem(c, X_RDX, X_R14, 16);
    x_alu_rr(c, 0x29, X_RDX, X_RAX);
    x_alu_rr(c, 0x39, X_RDX, X_RCX);
    size_t alloc_take = x_new_label(c);
    x_jcc(c, XCC_AE, alloc_take);
    x_mov_rr(c, X_RDX, X_RCX);
    x_alu_ri(c, 0, X_RDX, 4095);
    x_shr_imm(c, X_RDX, 12);
    x_shl_imm(c, X_RDX, 12);            /* chunk */
    x_mov_ri(c, X_R8, 1048576);
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    size_t alloc_chunk_ok = x_new_label(c);
    x_jcc(c, XCC_AE, alloc_chunk_ok);
    x_mov_rr(c, X_RDX, X_R8);
    x_set_label(c, alloc_chunk_ok);
    /* mov [rsp+40], rdx */
    x_byte(c, 0x48); x_byte(c, 0x89); x_byte(c, 0x54);
    x_byte(c, 0x24); x_byte(c, 40);
    x_mov_ri(c, X_RCX, 0);
    x_mov_ri(c, X_R8, 0x3000);
    x_mov_ri(c, X_R9, 4);
    x_call_iat(c, XIMP_VIRTUAL_ALLOC);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, trap_stub[TRAP_ALLOC_FAIL]);
    x_store_mem(c, X_RAX, X_R14, 8);
    /* mov rdx, [rsp+40] */
    x_byte(c, 0x48); x_byte(c, 0x8B); x_byte(c, 0x54);
    x_byte(c, 0x24); x_byte(c, 40);
    x_mov_rr(c, X_RCX, X_RAX);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_store_mem(c, X_RCX, X_R14, 16);
    /* mov rcx, [rsp+32] : need again */
    x_byte(c, 0x48); x_byte(c, 0x8B); x_byte(c, 0x4C);
    x_byte(c, 0x24); x_byte(c, 32);
    x_set_label(c, alloc_take);
    x_mov_rr(c, X_RDX, X_RAX);
    x_alu_rr(c, 0x01, X_RDX, X_RCX);
    x_store_mem(c, X_RDX, X_R14, 8);
    x_store_mem(c, X_RCX, X_RAX, 0);
    x_lea_mem(c, X_RAX, X_RAX, 16);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* free(rcx ptr): null no-op, direct blocks to VirtualFree,
       else push on the free list. */
    x_set_label(c, heap[HEAP_FREE]);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t free_done = x_new_label(c);
    x_jcc(c, XCC_E, free_done);
    x_lea_mem(c, X_RAX, X_RCX, -16);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_alu_ri(c, 0, X_RDX, 0);           /* keep flags honest */
    x_byte(c, 0x48); x_byte(c, 0xF7); x_byte(c, 0xC2);
    x_u32(c, 1);                        /* test rdx, 1 */
    size_t free_list = x_new_label(c);
    x_jcc(c, XCC_E, free_list);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);
    x_alu_ri(c, 5, X_RSP, 32);
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0x8000);          /* MEM_RELEASE */
    x_call_iat(c, XIMP_VIRTUAL_FREE);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);
    x_set_label(c, free_list);
    x_load_mem(c, X_RDX, X_R14, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_store_mem(c, X_RAX, X_R14, 0);
    x_set_label(c, free_done);
    x_ret(c);

    /* memcpy(rcx dst, rdx src, r8 len) -> rax dst */
    x_set_label(c, heap[HEAP_MEMCPY]);
    x_mov_ri(c, X_R9, 0);
    size_t memcpy_loop = x_new_label(c);
    size_t memcpy_done = x_new_label(c);
    x_set_label(c, memcpy_loop);
    x_alu_rr(c, 0x39, X_R9, X_R8);
    x_jcc(c, XCC_AE, memcpy_done);
    x_load_byte(c, X_RAX, X_RDX, X_R9);
    x_store_byte(c, X_RAX, X_RCX, X_R9);
    x_alu_ri(c, 0, X_R9, 1);
    x_jmp(c, memcpy_loop);
    x_set_label(c, memcpy_done);
    x_mov_rr(c, X_RAX, X_RCX);
    x_ret(c);

    /* memset0(rcx dst, rdx len) -> rax dst */
    x_set_label(c, heap[HEAP_MEMSET0]);
    x_mov_ri(c, X_R8, 0);
    size_t memset_loop = x_new_label(c);
    size_t memset_done = x_new_label(c);
    x_set_label(c, memset_loop);
    x_alu_rr(c, 0x39, X_R8, X_RDX);
    x_jcc(c, XCC_AE, memset_done);
    x_mov_ri(c, X_RAX, 0);
    x_store_byte(c, X_RAX, X_RCX, X_R8);
    x_alu_ri(c, 0, X_R8, 1);
    x_jmp(c, memset_loop);
    x_set_label(c, memset_done);
    x_mov_rr(c, X_RAX, X_RCX);
    x_ret(c);

    /* grow(rcx old, rdx new size, r8 copy bytes) -> rax new */
    x_set_label(c, heap[HEAP_GROW]);
    x_push(c, X_RCX);
    x_push(c, X_R8);
    x_mov_rr(c, X_RCX, X_RDX);
    x_call(c, heap[HEAP_ALLOC]);
    x_push(c, X_RAX);
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_rr(c, X_RDX, X_RSP);
    x_load_mem(c, X_RDX, X_RSP, 16);    /* old */
    x_load_mem(c, X_R8, X_RSP, 8);      /* copy bytes */
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RCX, X_RSP, 16);
    x_call(c, heap[HEAP_FREE]);
    x_pop(c, X_RAX);
    x_alu_ri(c, 0, X_RSP, 16);
    x_ret(c);

    /* utf8(rcx codepoint, rdx dst) -> rax width */
    x_set_label(c, heap[HEAP_UTF8]);
    size_t utf8_w1 = x_new_label(c);
    size_t utf8_w2 = x_new_label(c);
    size_t utf8_w3 = x_new_label(c);
    x_alu_ri(c, 7, X_RCX, 0x80);
    x_jcc(c, XCC_B, utf8_w1);
    x_mov_ri(c, X_R8, 0x800);
    x_alu_rr(c, 0x39, X_RCX, X_R8);
    x_jcc(c, XCC_B, utf8_w2);
    x_mov_ri(c, X_R8, 0x10000);
    x_alu_rr(c, 0x39, X_RCX, X_R8);
    x_jcc(c, XCC_B, utf8_w3);
    x_mov_rr(c, X_RAX, X_RCX);
    x_shr_imm(c, X_RAX, 18);
    x_alu_ri(c, 1, X_RAX, 0xF0);
    x_store_byte_imm(c, X_RDX, 0, X_RAX);
    x_mov_rr(c, X_RAX, X_RCX);
    x_shr_imm(c, X_RAX, 12);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_alu_ri(c, 1, X_RAX, 0x80);
    x_store_byte_imm(c, X_RDX, 1, X_RAX);
    x_mov_rr(c, X_RAX, X_RCX);
    x_shr_imm(c, X_RAX, 6);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_alu_ri(c, 1, X_RAX, 0x80);
    x_store_byte_imm(c, X_RDX, 2, X_RAX);
    x_mov_rr(c, X_RAX, X_RCX);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_alu_ri(c, 1, X_RAX, 0x80);
    x_store_byte_imm(c, X_RDX, 3, X_RAX);
    x_mov_ri(c, X_RAX, 4);
    x_ret(c);
    x_set_label(c, utf8_w3);
    x_mov_rr(c, X_RAX, X_RCX);
    x_shr_imm(c, X_RAX, 12);
    x_alu_ri(c, 1, X_RAX, 0xE0);
    x_store_byte_imm(c, X_RDX, 0, X_RAX);
    x_mov_rr(c, X_RAX, X_RCX);
    x_shr_imm(c, X_RAX, 6);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_alu_ri(c, 1, X_RAX, 0x80);
    x_store_byte_imm(c, X_RDX, 1, X_RAX);
    x_mov_rr(c, X_RAX, X_RCX);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_alu_ri(c, 1, X_RAX, 0x80);
    x_store_byte_imm(c, X_RDX, 2, X_RAX);
    x_mov_ri(c, X_RAX, 3);
    x_ret(c);
    x_set_label(c, utf8_w2);
    x_mov_rr(c, X_RAX, X_RCX);
    x_shr_imm(c, X_RAX, 6);
    x_alu_ri(c, 1, X_RAX, 0xC0);
    x_store_byte_imm(c, X_RDX, 0, X_RAX);
    x_mov_rr(c, X_RAX, X_RCX);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_alu_ri(c, 1, X_RAX, 0x80);
    x_store_byte_imm(c, X_RDX, 1, X_RAX);
    x_mov_ri(c, X_RAX, 2);
    x_ret(c);
    x_set_label(c, utf8_w1);
    x_store_byte_imm(c, X_RDX, 0, X_RCX);
    x_mov_ri(c, X_RAX, 1);
    x_ret(c);

    /* int_format(rcx value, rdx dst) -> rax length */
    x_set_label(c, heap[HEAP_INT_FORMAT]);
    x_push(c, X_RDX);
    x_alu_ri(c, 5, X_RSP, 48);
    x_lea_mem(c, X_RSI, X_RSP, 40);     /* cursor at buffer end */
    x_mov_rr(c, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t fmt_pos = x_new_label(c);
    size_t fmt_digits = x_new_label(c);
    x_jcc(c, XCC_GE, fmt_pos);
    x_rex(c, 1, 0, 0, 0); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 3, X_RAX));    /* neg rax */
    x_mov_ri(c, X_R9, 1);
    x_jmp(c, fmt_digits);
    x_set_label(c, fmt_pos);
    x_mov_ri(c, X_R9, 0);
    x_set_label(c, fmt_digits);
    x_mov_ri(c, X_R8, 10);
    size_t fmt_loop = x_new_label(c);
    x_set_label(c, fmt_loop);
    x_byte(c, 0x31); x_byte(c, 0xD2);   /* xor edx, edx */
    x_byte(c, 0x49); x_byte(c, 0xF7); x_byte(c, 0xF0);
    /* div r8 */
    x_byte(c, 0x80); x_byte(c, 0xC2); x_byte(c, 48);
    x_alu_ri(c, 5, X_RSI, 1);
    x_byte(c, 0x88); x_byte(c, 0x16);   /* mov [rsi], dl */
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, fmt_loop);
    x_alu_ri(c, 7, X_R9, 0);
    size_t fmt_copy = x_new_label(c);
    x_jcc(c, XCC_E, fmt_copy);
    x_alu_ri(c, 5, X_RSI, 1);
    x_byte(c, 0xC6); x_byte(c, 0x06); x_byte(c, 45);
    x_set_label(c, fmt_copy);
    x_lea_mem(c, X_RDX, X_RSP, 40);
    x_alu_rr(c, 0x29, X_RDX, X_RSI);    /* length in rdx */
    x_load_mem(c, X_RCX, X_RSP, 48);    /* dst */
    x_mov_ri(c, X_R8, 0);
    size_t fmt_cloop = x_new_label(c);
    size_t fmt_done = x_new_label(c);
    x_set_label(c, fmt_cloop);
    x_alu_rr(c, 0x39, X_R8, X_RDX);
    x_jcc(c, XCC_AE, fmt_done);
    x_load_byte(c, X_RAX, X_RSI, X_R8);
    x_store_byte(c, X_RAX, X_RCX, X_R8);
    x_alu_ri(c, 0, X_R8, 1);
    x_jmp(c, fmt_cloop);
    x_set_label(c, fmt_done);
    x_mov_rr(c, X_RAX, X_RDX);
    x_alu_ri(c, 0, X_RSP, 56);
    x_ret(c);

    /* str_from(rcx src, rdx byte_len, r8 cp_len) -> rax string */
    x_set_label(c, heap[HEAP_STR_FROM]);
    x_push(c, X_RCX);
    x_push(c, X_RDX);
    x_push(c, X_R8);
    x_mov_rr(c, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RCX, 33);
    x_call(c, heap[HEAP_ALLOC]);
    x_push(c, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 16);    /* byte_len */
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_load_mem(c, X_RDX, X_RSP, 8);     /* cp_len */
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_STRING);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_load_mem(c, X_RDX, X_RSP, 24);    /* src */
    x_load_mem(c, X_R8, X_RSP, 16);
    x_call(c, heap[HEAP_MEMCPY]);
    x_pop(c, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 8);     /* byte_len */
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_alu_ri(c, 0, X_RSP, 24);
    x_ret(c);

    /* concat(rcx a, rdx b) -> rax new string; frees both */
    x_set_label(c, heap[HEAP_CONCAT]);
    x_push(c, X_RCX);
    x_push(c, X_RDX);
    x_load_mem(c, X_RCX, X_RCX, 0);
    x_load_mem(c, X_RDX, X_RDX, 0);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RCX, 33);
    x_call(c, heap[HEAP_ALLOC]);
    x_push(c, X_RAX);
    x_load_mem(c, X_RCX, X_RSP, 16);    /* a */
    x_load_mem(c, X_RDX, X_RCX, 0);
    x_load_mem(c, X_R8, X_RSP, 8);      /* b */
    x_load_mem(c, X_R9, X_R8, 0);
    x_alu_rr(c, 0x01, X_RDX, X_R9);
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_load_mem(c, X_RDX, X_RCX, 16);
    x_load_mem(c, X_R9, X_R8, 16);
    x_alu_rr(c, 0x01, X_RDX, X_R9);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_STRING);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_load_mem(c, X_RDX, X_RSP, 16);
    x_lea_mem(c, X_RDX, X_RDX, 32);
    x_load_mem(c, X_R8, X_RSP, 16);
    x_load_mem(c, X_R8, X_R8, 0);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_RCX, X_RAX, 0);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_load_mem(c, X_R9, X_RDX, 0);
    x_alu_rr(c, 0x29, X_RCX, X_R9);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    /* rcx was overwritten; recompute dst below */
    x_load_mem(c, X_R9, X_RSP, 16);
    x_load_mem(c, X_R9, X_R9, 0);
    x_alu_rr(c, 0x01, X_RCX, X_R9);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_lea_mem(c, X_RDX, X_RDX, 32);
    x_load_mem(c, X_R8, X_RSP, 8);
    x_load_mem(c, X_R8, X_R8, 0);
    x_call(c, heap[HEAP_MEMCPY]);
    x_pop(c, X_RAX);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_push(c, X_RAX);
    x_load_mem(c, X_RCX, X_RSP, 16);    /* a */
    x_call(c, heap[HEAP_FREE]);
    x_load_mem(c, X_RCX, X_RSP, 8);     /* b */
    x_call(c, heap[HEAP_FREE]);
    x_pop(c, X_RAX);
    x_alu_ri(c, 0, X_RSP, 16);
    x_ret(c);

    /* str_push(rcx string, rdx codepoint) -> rax new; frees old */
    x_set_label(c, heap[HEAP_STR_PUSH]);
    x_mov_ri(c, X_R8, 0x10FFFF);
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_A, trap_stub[TRAP_BAD_CP]);
    x_mov_rr(c, X_R8, X_RDX);
    x_alu_ri(c, 5, X_R8, 0xD800);
    x_alu_ri(c, 7, X_R8, 0x7FF);
    x_jcc(c, XCC_BE, trap_stub[TRAP_BAD_CP]);
    x_push(c, X_RCX);
    x_alu_ri(c, 5, X_RSP, 32);          /* temp utf8 at rsp */
    x_mov_rr(c, X_RCX, X_RDX);
    x_mov_rr(c, X_RDX, X_RSP);
    x_call(c, heap[HEAP_UTF8]);
    x_push(c, X_RAX);                  /* width */
    x_load_mem(c, X_RCX, X_RSP, 40);    /* string */
    x_load_mem(c, X_RCX, X_RCX, 0);
    x_alu_rr(c, 0x01, X_RCX, X_RAX);
    x_alu_ri(c, 0, X_RCX, 33);
    x_call(c, heap[HEAP_ALLOC]);
    x_push(c, X_RAX);
    x_load_mem(c, X_RCX, X_RSP, 48);    /* old */
    x_load_mem(c, X_RDX, X_RCX, 0);
    x_load_mem(c, X_R9, X_RSP, 8);      /* width */
    x_alu_rr(c, 0x01, X_RDX, X_R9);
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_load_mem(c, X_RDX, X_RCX, 16);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_STRING);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_load_mem(c, X_RDX, X_RSP, 48);
    x_lea_mem(c, X_RDX, X_RDX, 32);
    x_load_mem(c, X_R8, X_RSP, 48);
    x_load_mem(c, X_R8, X_R8, 0);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_R9, X_RSP, 48);
    x_load_mem(c, X_R9, X_R9, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_R9);
    x_lea_mem(c, X_RDX, X_RSP, 16);     /* temp */
    x_load_mem(c, X_R8, X_RSP, 8);      /* width */
    x_call(c, heap[HEAP_MEMCPY]);
    x_pop(c, X_RAX);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_push(c, X_RAX);
    x_load_mem(c, X_RCX, X_RSP, 48);    /* old, after width slot */
    x_call(c, heap[HEAP_FREE]);
    x_pop(c, X_RAX);
    x_alu_ri(c, 0, X_RSP, 48);
    x_ret(c);

    /* int_str(rcx value) -> rax string */
    x_set_label(c, heap[HEAP_INT_STR]);
    x_alu_ri(c, 5, X_RSP, 64);
    x_lea_mem(c, X_RDX, X_RSP, 32);
    x_call(c, heap[HEAP_INT_FORMAT]);
    x_store_mem(c, X_RAX, X_RSP, 0);    /* length */
    x_mov_rr(c, X_RCX, X_RAX);
    x_alu_ri(c, 0, X_RCX, 33);
    x_call(c, heap[HEAP_ALLOC]);
    x_store_mem(c, X_RAX, X_RSP, 8);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_STRING);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_lea_mem(c, X_RDX, X_RSP, 32);
    x_load_mem(c, X_R8, X_RSP, 0);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 8);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_alu_ri(c, 0, X_RSP, 64);
    x_ret(c);

    /* builder_new(rcx capacity) -> rax builder */
    x_set_label(c, heap[HEAP_BUILDER_NEW]);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_L, trap_stub[TRAP_BUILDER_CAP]);
    x_mov_ri(c, X_RDX, 100000000);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_G, trap_stub[TRAP_BUILDER_CAP]);
    x_push(c, X_RCX);
    x_alu_ri(c, 0, X_RCX, 33);
    x_call(c, heap[HEAP_ALLOC]);
    x_pop(c, X_RDX);
    x_mov_ri(c, X_R8, 0);
    x_store_mem(c, X_R8, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_store_mem(c, X_R8, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_BUILDER);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_store_byte_imm(c, X_RAX, 32, X_R8);
    x_ret(c);

    /* builder_reserve(rcx builder, rdx extra) -> rax builder */
    x_set_label(c, heap[HEAP_BUILDER_RESERVE]);
    x_load_mem(c, X_R8, X_RCX, 0);
    x_alu_rr(c, 0x01, X_R8, X_RDX);     /* needed */
    x_load_mem(c, X_R9, X_RCX, 8);
    x_alu_rr(c, 0x39, X_R8, X_R9);
    size_t reserve_grow = x_new_label(c);
    x_jcc(c, XCC_A, reserve_grow);
    x_mov_rr(c, X_RAX, X_RCX);
    x_ret(c);
    x_set_label(c, reserve_grow);
    x_push(c, X_RCX);
    x_push(c, X_R8);                   /* needed */
    x_load_mem(c, X_R9, X_RCX, 8);
    x_alu_rr(c, 0x85, X_R9, X_R9);
    size_t reserve_cap = x_new_label(c);
    x_jcc(c, XCC_NE, reserve_cap);
    x_mov_ri(c, X_R9, 16);
    x_set_label(c, reserve_cap);
    size_t reserve_loop = x_new_label(c);
    size_t reserve_done = x_new_label(c);
    x_set_label(c, reserve_loop);
    x_load_mem(c, X_R8, X_RSP, 0);
    x_alu_rr(c, 0x39, X_R9, X_R8);
    x_jcc(c, XCC_AE, reserve_done);
    x_shl_imm(c, X_R9, 1);
    x_jmp(c, reserve_loop);
    x_set_label(c, reserve_done);
    x_push(c, X_R9);                   /* new cap */
    x_load_mem(c, X_RCX, X_RSP, 16);    /* builder */
    x_mov_rr(c, X_RDX, X_R9);
    x_alu_ri(c, 0, X_RDX, 33);
    x_load_mem(c, X_R8, X_RCX, 0);
    x_alu_ri(c, 0, X_R8, 33);
    x_call(c, heap[HEAP_GROW]);
    x_pop(c, X_R9);
    x_store_mem(c, X_R9, X_RAX, 8);
    x_alu_ri(c, 0, X_RSP, 16);
    x_ret(c);

    /* builder_push_str(rcx builder, rdx string) -> rax builder */
    x_set_label(c, heap[HEAP_BUILDER_PUSH_STR]);
    x_push(c, X_RCX);
    x_push(c, X_RDX);
    x_load_mem(c, X_RDX, X_RDX, 0);
    x_call(c, heap[HEAP_BUILDER_RESERVE]);
    x_store_mem(c, X_RAX, X_RSP, 8);
    x_load_mem(c, X_RCX, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    /* rcx overwritten; recompute with len in r9 */
    x_load_mem(c, X_R9, X_RAX, 0);
    x_alu_rr(c, 0x01, X_RCX, X_R9);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_lea_mem(c, X_RDX, X_RDX, 32);
    x_load_mem(c, X_R8, X_RSP, 0);
    x_load_mem(c, X_R8, X_R8, 0);
    x_alu_ri(c, 0, X_R8, 1);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 8);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R8, X_RAX, 0);
    x_load_mem(c, X_R9, X_RDX, 0);
    x_alu_rr(c, 0x01, X_R8, X_R9);
    x_store_mem(c, X_R8, X_RAX, 0);
    x_load_mem(c, X_R8, X_RAX, 16);
    x_load_mem(c, X_R9, X_RDX, 16);
    x_alu_rr(c, 0x01, X_R8, X_R9);
    x_store_mem(c, X_R8, X_RAX, 16);
    x_alu_ri(c, 0, X_RSP, 16);
    x_ret(c);

    /* builder_push_int(rcx builder, rdx value) -> rax builder */
    x_set_label(c, heap[HEAP_BUILDER_PUSH_INT]);
    x_push(c, X_RCX);
    x_alu_ri(c, 5, X_RSP, 64);
    x_mov_rr(c, X_RCX, X_RDX);
    x_lea_mem(c, X_RDX, X_RSP, 32);
    x_call(c, heap[HEAP_INT_FORMAT]);
    x_store_mem(c, X_RAX, X_RSP, 0);    /* text length */
    x_load_mem(c, X_RCX, X_RSP, 64);    /* builder */
    x_mov_rr(c, X_RDX, X_RAX);
    x_call(c, heap[HEAP_BUILDER_RESERVE]);
    x_store_mem(c, X_RAX, X_RSP, 64);
    x_load_mem(c, X_R9, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_R9);
    x_lea_mem(c, X_RDX, X_RSP, 32);
    x_load_mem(c, X_R8, X_RSP, 0);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 64);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R8, X_RAX, 0);
    x_alu_rr(c, 0x01, X_R8, X_RDX);
    x_store_mem(c, X_R8, X_RAX, 0);
    x_load_mem(c, X_R8, X_RAX, 16);
    x_alu_rr(c, 0x01, X_R8, X_RDX);
    x_store_mem(c, X_R8, X_RAX, 16);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_alu_ri(c, 0, X_RSP, 72);
    x_ret(c);

    /* builder_push_cp(rcx builder, rdx codepoint) -> rax builder */
    x_set_label(c, heap[HEAP_BUILDER_PUSH_CP]);
    x_mov_ri(c, X_R8, 0x10FFFF);
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_A, trap_stub[TRAP_BAD_CP]);
    x_mov_rr(c, X_R8, X_RDX);
    x_alu_ri(c, 5, X_R8, 0xD800);
    x_alu_ri(c, 7, X_R8, 0x7FF);
    x_jcc(c, XCC_BE, trap_stub[TRAP_BAD_CP]);
    x_push(c, X_RCX);
    x_alu_ri(c, 5, X_RSP, 64);
    x_mov_rr(c, X_RCX, X_RDX);
    x_lea_mem(c, X_RDX, X_RSP, 32);
    x_call(c, heap[HEAP_UTF8]);
    x_store_mem(c, X_RAX, X_RSP, 0);    /* width */
    x_load_mem(c, X_RCX, X_RSP, 64);
    x_mov_rr(c, X_RDX, X_RAX);
    x_call(c, heap[HEAP_BUILDER_RESERVE]);
    x_store_mem(c, X_RAX, X_RSP, 64);
    x_load_mem(c, X_R9, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_R9);
    x_lea_mem(c, X_RDX, X_RSP, 32);
    x_load_mem(c, X_R8, X_RSP, 0);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 64);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R8, X_RAX, 0);
    x_alu_rr(c, 0x01, X_R8, X_RDX);
    x_store_mem(c, X_R8, X_RAX, 0);
    x_load_mem(c, X_R8, X_RAX, 16);
    x_alu_ri(c, 0, X_R8, 1);
    x_store_mem(c, X_R8, X_RAX, 16);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_alu_ri(c, 0, X_RSP, 72);
    x_ret(c);

    /* clone(rcx object, rdx kind) -> rax deep copy. The top copy
       counts one allocation, matching the interpreter. Nested
       record fields and map keys use clone_raw, so a deep clone
       still counts once. clone_soft counts without trapping and
       is only for a new map key. String, builder, and array copy
       capacity is length. Map copy keeps capacity, drops
       tombstones, and deep-copies keys. Record copy walks the
       shape metadata and deep-copies owned fields. */
    x_set_label(c, heap[HEAP_CLONE]);
    x_mov_ri(c, X_R8, 0);
    size_t clone_body = x_new_label(c);
    x_jmp(c, clone_body);
    x_set_label(c, heap[HEAP_CLONE_RAW]);
    x_mov_ri(c, X_R8, 1);
    x_jmp(c, clone_body);
    x_set_label(c, heap[HEAP_CLONE_SOFT]);
    x_mov_ri(c, X_R8, 2);
    x_set_label(c, clone_body);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 96);
    x_store_mem(c, X_RCX, X_RSP, 0);      /* source */
    x_store_mem(c, X_R8, X_RSP, 24);      /* allocation mode */
    x_load_mem(c, X_R9, X_RCX, 24);       /* kind */
    x_alu_ri(c, 7, X_R9, T_MAP);
    size_t clone_not_map = x_new_label(c);
    x_jcc(c, XCC_NE, clone_not_map);
    x_load_mem(c, X_R8, X_RCX, 8);        /* map capacity */
    x_shl_imm(c, X_R8, 4);
    x_alu_ri(c, 0, X_R8, 32);
    size_t clone_have_size = x_new_label(c);
    x_jmp(c, clone_have_size);
    x_set_label(c, clone_not_map);
    x_load_mem(c, X_R8, X_RCX, 0);        /* len */
    x_alu_ri(c, 7, X_R9, T_ARRAY);
    size_t clone_slots = x_new_label(c);
    x_jcc(c, XCC_E, clone_slots);
    x_alu_ri(c, 7, X_R9, T_FARRAY);
    x_jcc(c, XCC_E, clone_slots);
    x_alu_ri(c, 7, X_R9, RECORD_TYPE_BASE);
    x_jcc(c, XCC_AE, clone_slots);
    x_alu_ri(c, 7, X_R9, T_FRAMEBUFFER);
    size_t clone_fb = x_new_label(c);
    x_jcc(c, XCC_E, clone_fb);
    x_alu_ri(c, 0, X_R8, 33);             /* text plus terminator */
    x_jmp(c, clone_have_size);
    x_set_label(c, clone_fb);
    x_mov_rr(c, X_R10, X_R8);
    x_shl_imm(c, X_R8, 1);
    x_alu_rr(c, 0x01, X_R10, X_R8);       /* pixels times 3 */
    x_alu_ri(c, 0, X_R8, 32);
    x_jmp(c, clone_have_size);
    x_set_label(c, clone_slots);
    x_shl_imm(c, X_R8, 3);
    x_alu_ri(c, 0, X_R8, 32);
    x_set_label(c, clone_have_size);
    x_store_mem(c, X_R8, X_RSP, 8);       /* size */
    x_mov_rr(c, X_RCX, X_R8);
    x_load_mem(c, X_R8, X_RSP, 24);
    x_alu_ri(c, 7, X_R8, 1);
    size_t clone_alloc_raw = x_new_label(c);
    size_t clone_alloc_soft = x_new_label(c);
    size_t clone_allocated = x_new_label(c);
    x_jcc(c, XCC_E, clone_alloc_raw);
    x_alu_ri(c, 7, X_R8, 2);
    x_jcc(c, XCC_E, clone_alloc_soft);
    x_call(c, heap[HEAP_ALLOC]);
    x_jmp(c, clone_allocated);
    x_set_label(c, clone_alloc_raw);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_jmp(c, clone_allocated);
    x_set_label(c, clone_alloc_soft);
    x_call(c, heap[HEAP_ALLOC_SOFT]);
    x_set_label(c, clone_allocated);
    x_store_mem(c, X_RAX, X_RSP, 16);     /* destination */
    x_mov_rr(c, X_RCX, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R8, X_RSP, 8);
    x_call(c, heap[HEAP_MEMCPY]);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_load_mem(c, X_R9, X_RAX, 24);       /* kind */
    x_alu_ri(c, 7, X_R9, T_MAP);
    size_t clone_map = x_new_label(c);
    x_jcc(c, XCC_E, clone_map);
    x_alu_ri(c, 7, X_R9, RECORD_TYPE_BASE);
    size_t clone_record = x_new_label(c);
    x_jcc(c, XCC_AE, clone_record);
    size_t clone_done = x_new_label(c);
    x_alu_ri(c, 7, X_R9, T_FRAMEBUFFER);
    x_jcc(c, XCC_E, clone_done);          /* width stays in cap */
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);      /* cap = len */
    x_jmp(c, clone_done);
    x_set_label(c, clone_map);
    x_load_mem(c, X_RDX, X_RAX, 0);       /* live count */
    x_store_mem(c, X_RDX, X_RAX, 16);     /* used = count */
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RSP, 32);     /* index */
    size_t clone_map_loop = x_new_label(c);
    x_set_label(c, clone_map_loop);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_load_mem(c, X_RDX, X_RSP, 32);
    x_load_mem(c, X_R8, X_RAX, 8);        /* capacity */
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_AE, clone_done);
    x_mov_rr(c, X_R9, X_RDX);
    x_shl_imm(c, X_R9, 4);
    x_lea_mem(c, X_R9, X_R9, 32);
    x_alu_rr(c, 0x01, X_R9, X_RAX);       /* entry */
    x_store_mem(c, X_R9, X_RSP, 40);
    x_load_mem(c, X_R10, X_R9, 0);        /* key */
    x_alu_ri(c, 7, X_R10, 1);
    size_t clone_map_live = x_new_label(c);
    x_jcc(c, XCC_A, clone_map_live);
    x_mov_ri(c, X_R10, 0);
    x_store_mem(c, X_R10, X_R9, 0);       /* tombstone to empty */
    size_t clone_map_next = x_new_label(c);
    x_jmp(c, clone_map_next);
    x_set_label(c, clone_map_live);
    x_mov_rr(c, X_RCX, X_R10);
    x_mov_ri(c, X_RDX, T_STRING);
    x_call(c, heap[HEAP_CLONE_RAW]);
    x_load_mem(c, X_R9, X_RSP, 40);
    x_store_mem(c, X_RAX, X_R9, 0);
    x_set_label(c, clone_map_next);
    x_load_mem(c, X_RDX, X_RSP, 32);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RSP, 32);
    x_jmp(c, clone_map_loop);
    x_set_label(c, clone_record);
    x_alu_ri(c, 5, X_R9, RECORD_TYPE_BASE);
    x_mov_rr(c, X_R10, X_R9);
    x_shl_imm(c, X_R10, 6);
    x_shl_imm(c, X_R9, 3);
    x_alu_rr(c, 0x01, X_R9, X_R10);       /* shape index * 72 */
    x_lea_data(c, X_R10, shape_meta_label);
    x_alu_rr(c, 0x01, X_R10, X_R9);
    x_store_mem(c, X_R10, X_RSP, 40);     /* metadata */
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RSP, 32);     /* field index */
    size_t clone_record_loop = x_new_label(c);
    x_set_label(c, clone_record_loop);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_load_mem(c, X_RDX, X_RSP, 32);
    x_load_mem(c, X_R8, X_RAX, 0);        /* field count */
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_AE, clone_done);
    x_load_mem(c, X_R10, X_RSP, 40);
    x_lea_mem(c, X_R10, X_R10, 1);
    x_load_byte(c, X_R11, X_R10, X_RDX);  /* field type */
    x_store_mem(c, X_R11, X_RSP, 48);
    size_t clone_field_owned = x_new_label(c);
    size_t clone_field_next = x_new_label(c);
    x_alu_ri(c, 7, X_R11, T_STRING);
    x_jcc(c, XCC_E, clone_field_owned);
    x_alu_ri(c, 7, X_R11, T_ARRAY);
    x_jcc(c, XCC_E, clone_field_owned);
    x_alu_ri(c, 7, X_R11, T_BUILDER);
    x_jcc(c, XCC_E, clone_field_owned);
    x_alu_ri(c, 7, X_R11, T_MAP);
    x_jcc(c, XCC_E, clone_field_owned);
    x_alu_ri(c, 7, X_R11, T_FARRAY);
    x_jcc(c, XCC_E, clone_field_owned);
    x_alu_ri(c, 7, X_R11, T_FRAMEBUFFER);
    x_jcc(c, XCC_E, clone_field_owned);
    x_alu_ri(c, 7, X_R11, RECORD_TYPE_BASE);
    x_jcc(c, XCC_B, clone_field_next);
    x_set_label(c, clone_field_owned);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_load_mem(c, X_RDX, X_RSP, 32);
    x_mov_rr(c, X_R9, X_RDX);
    x_shl_imm(c, X_R9, 3);
    x_lea_mem(c, X_R9, X_R9, 32);
    x_alu_rr(c, 0x01, X_R9, X_RAX);       /* field slot */
    x_store_mem(c, X_R9, X_RSP, 56);
    x_load_mem(c, X_RCX, X_R9, 0);
    x_load_mem(c, X_RDX, X_RSP, 48);
    x_call(c, heap[HEAP_CLONE_RAW]);
    x_load_mem(c, X_R9, X_RSP, 56);
    x_store_mem(c, X_RAX, X_R9, 0);
    x_set_label(c, clone_field_next);
    x_load_mem(c, X_RDX, X_RSP, 32);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RSP, 32);
    x_jmp(c, clone_record_loop);
    x_set_label(c, clone_done);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* array_new(rcx length, rdx kind) -> rax zeroed array */
    x_set_label(c, heap[HEAP_ARRAY_NEW]);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_L, trap_stub[TRAP_ARRAY_LEN]);
    x_mov_ri(c, X_R8, MAX_ARRAY_LEN);
    x_alu_rr(c, 0x39, X_RCX, X_R8);
    x_jcc(c, XCC_G, trap_stub[TRAP_ARRAY_LEN]);
    x_push(c, X_RCX);
    x_push(c, X_RDX);
    x_shl_imm(c, X_RCX, 3);
    x_alu_ri(c, 0, X_RCX, 32);
    x_push(c, X_RCX);
    x_call(c, heap[HEAP_ALLOC]);
    x_push(c, X_RAX);
    x_mov_rr(c, X_RCX, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_call(c, heap[HEAP_MEMSET0]);
    x_pop(c, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 16);    /* length */
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_load_mem(c, X_RDX, X_RSP, 8);     /* kind */
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_alu_ri(c, 0, X_RSP, 24);
    x_ret(c);

    /* array_push(rcx array, rdx value bits) -> rax array */
    x_set_label(c, heap[HEAP_ARRAY_PUSH]);
    x_load_mem(c, X_R8, X_RCX, 0);
    x_load_mem(c, X_R9, X_RCX, 8);
    x_alu_rr(c, 0x39, X_R8, X_R9);
    size_t push_grow = x_new_label(c);
    x_jcc(c, XCC_AE, push_grow);
    x_mov_rr(c, X_R10, X_R8);
    x_shl_imm(c, X_R10, 3);
    x_lea_mem(c, X_R11, X_RCX, 32);
    x_alu_rr(c, 0x01, X_R11, X_R10);
    x_store_mem(c, X_RDX, X_R11, 0);
    x_alu_ri(c, 0, X_R8, 1);
    x_store_mem(c, X_R8, X_RCX, 0);
    x_mov_rr(c, X_RAX, X_RCX);
    x_ret(c);
    x_set_label(c, push_grow);
    x_push(c, X_RCX);
    x_push(c, X_RDX);
    x_load_mem(c, X_R9, X_RCX, 8);
    x_alu_rr(c, 0x85, X_R9, X_R9);
    size_t push_cap = x_new_label(c);
    size_t push_have_cap = x_new_label(c);
    x_jcc(c, XCC_NE, push_cap);
    x_mov_ri(c, X_R9, 8);
    x_jmp(c, push_have_cap);
    x_set_label(c, push_cap);
    x_shl_imm(c, X_R9, 1);
    x_set_label(c, push_have_cap);
    x_push(c, X_R9);
    x_mov_rr(c, X_RDX, X_R9);
    x_shl_imm(c, X_RDX, 3);
    x_alu_ri(c, 0, X_RDX, 32);
    x_load_mem(c, X_R8, X_RCX, 0);
    x_shl_imm(c, X_R8, 3);
    x_alu_ri(c, 0, X_R8, 32);
    x_call(c, heap[HEAP_GROW]);
    x_pop(c, X_R9);
    x_store_mem(c, X_R9, X_RAX, 8);
    x_load_mem(c, X_R8, X_RAX, 0);
    x_mov_rr(c, X_R10, X_R8);
    x_shl_imm(c, X_R10, 3);
    x_lea_mem(c, X_R11, X_RAX, 32);
    x_alu_rr(c, 0x01, X_R11, X_R10);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_store_mem(c, X_RDX, X_R11, 0);
    x_alu_ri(c, 0, X_R8, 1);
    x_store_mem(c, X_R8, X_RAX, 0);
    x_alu_ri(c, 0, X_RSP, 16);
    x_ret(c);

    /* array_sort(rcx array): insertion sort, ascending */
    x_set_label(c, heap[HEAP_ARRAY_SORT]);
    x_load_mem(c, X_R8, X_RCX, 0);      /* len */
    x_lea_mem(c, X_RDX, X_RCX, 32);     /* data */
    x_mov_ri(c, X_R9, 1);               /* i */
    size_t sort_outer = x_new_label(c);
    size_t sort_done = x_new_label(c);
    size_t sort_inner = x_new_label(c);
    size_t sort_place = x_new_label(c);
    x_set_label(c, sort_outer);
    x_alu_rr(c, 0x39, X_R9, X_R8);
    x_jcc(c, XCC_AE, sort_done);
    x_mov_rr(c, X_R10, X_R9);
    x_shl_imm(c, X_R10, 3);
    x_alu_rr(c, 0x01, X_R10, X_RDX);
    x_load_mem(c, X_R11, X_R10, 0);     /* key */
    x_mov_rr(c, X_RCX, X_R9);
    x_alu_ri(c, 5, X_RCX, 1);           /* j */
    x_set_label(c, sort_inner);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_L, sort_place);
    x_mov_rr(c, X_R10, X_RCX);
    x_shl_imm(c, X_R10, 3);
    x_alu_rr(c, 0x01, X_R10, X_RDX);
    x_load_mem(c, X_RAX, X_R10, 0);     /* data[j] */
    x_alu_rr(c, 0x39, X_RAX, X_R11);
    x_jcc(c, XCC_LE, sort_place);
    x_store_mem(c, X_RAX, X_R10, 8);
    x_alu_ri(c, 5, X_RCX, 1);
    x_jmp(c, sort_inner);
    x_set_label(c, sort_place);
    x_alu_ri(c, 0, X_RCX, 1);
    x_mov_rr(c, X_R10, X_RCX);
    x_shl_imm(c, X_R10, 3);
    x_alu_rr(c, 0x01, X_R10, X_RDX);
    x_store_mem(c, X_R11, X_R10, 0);
    x_alu_ri(c, 0, X_R9, 1);
    x_jmp(c, sort_outer);
    x_set_label(c, sort_done);
    x_ret(c);

    /* string_get(rcx string, rdx index) -> rax codepoint */
    x_set_label(c, heap[HEAP_STRING_GET]);
    x_load_mem(c, X_R8, X_RCX, 16);
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_AE, trap_stub[TRAP_STRING_INDEX]);
    x_lea_mem(c, X_RCX, X_RCX, 32);     /* bytes */
    x_mov_ri(c, X_R8, 0);               /* byte position */
    x_mov_ri(c, X_R9, 0);               /* seen */
    size_t sget_loop = x_new_label(c);
    x_set_label(c, sget_loop);
    x_load_byte(c, X_RAX, X_RCX, X_R8);
    x_alu_ri(c, 7, X_RAX, 0x80);
    size_t sget_w1 = x_new_label(c);
    size_t sget_w2 = x_new_label(c);
    size_t sget_w3 = x_new_label(c);
    size_t sget_have = x_new_label(c);
    x_jcc(c, XCC_B, sget_w1);
    x_alu_ri(c, 7, X_RAX, 0xE0);
    x_jcc(c, XCC_B, sget_w2);
    x_alu_ri(c, 7, X_RAX, 0xF0);
    x_jcc(c, XCC_B, sget_w3);
    x_mov_ri(c, X_R10, 4);
    x_alu_ri(c, 4, X_RAX, 7);
    x_jmp(c, sget_have);
    x_set_label(c, sget_w3);
    x_mov_ri(c, X_R10, 3);
    x_alu_ri(c, 4, X_RAX, 15);
    x_jmp(c, sget_have);
    x_set_label(c, sget_w2);
    x_mov_ri(c, X_R10, 2);
    x_alu_ri(c, 4, X_RAX, 31);
    x_jmp(c, sget_have);
    x_set_label(c, sget_w1);
    x_mov_ri(c, X_R10, 1);
    x_set_label(c, sget_have);
    x_alu_rr(c, 0x39, X_R9, X_RDX);
    size_t sget_next = x_new_label(c);
    x_jcc(c, XCC_NE, sget_next);
    x_mov_ri(c, X_R11, 1);
    size_t sget_fold = x_new_label(c);
    size_t sget_ret = x_new_label(c);
    x_set_label(c, sget_fold);
    x_alu_rr(c, 0x39, X_R11, X_R10);
    x_jcc(c, XCC_AE, sget_ret);
    x_mov_rr(c, X_RSI, X_R8);
    x_alu_rr(c, 0x01, X_RSI, X_R11);
    x_push(c, X_RAX);
    x_load_byte(c, X_RAX, X_RCX, X_RSI);
    x_alu_ri(c, 4, X_RAX, 0x3F);
    x_mov_rr(c, X_RSI, X_RAX);
    x_pop(c, X_RAX);
    x_shl_imm(c, X_RAX, 6);
    x_alu_rr(c, 0x09, X_RAX, X_RSI);
    x_alu_ri(c, 0, X_R11, 1);
    x_jmp(c, sget_fold);
    x_set_label(c, sget_ret);
    x_ret(c);
    x_set_label(c, sget_next);
    x_alu_rr(c, 0x01, X_R8, X_R10);
    x_alu_ri(c, 0, X_R9, 1);
    x_jmp(c, sget_loop);

    /* str_eq(rcx a, rdx b) -> rax 0 or 1. Frees neither. */
    x_set_label(c, heap[HEAP_STR_EQ]);
    x_load_mem(c, X_R8, X_RCX, 0);
    x_load_mem(c, X_R9, X_RDX, 0);
    x_alu_rr(c, 0x39, X_R8, X_R9);
    size_t seq_no = x_new_label(c);
    size_t seq_loop = x_new_label(c);
    size_t seq_yes = x_new_label(c);
    x_jcc(c, XCC_NE, seq_no);
    x_lea_mem(c, X_RCX, X_RCX, 32);
    x_lea_mem(c, X_RDX, X_RDX, 32);
    x_mov_ri(c, X_R10, 0);
    x_set_label(c, seq_loop);
    x_alu_rr(c, 0x39, X_R10, X_R8);
    x_jcc(c, XCC_AE, seq_yes);
    x_load_byte(c, X_RAX, X_RCX, X_R10);
    x_push(c, X_RAX);
    x_load_byte(c, X_RAX, X_RDX, X_R10);
    x_pop(c, X_R11);
    x_alu_rr(c, 0x39, X_R11, X_RAX);
    x_jcc(c, XCC_NE, seq_no);
    x_alu_ri(c, 0, X_R10, 1);
    x_jmp(c, seq_loop);
    x_set_label(c, seq_yes);
    x_mov_ri(c, X_RAX, 1);
    x_ret(c);
    x_set_label(c, seq_no);
    x_mov_ri(c, X_RAX, 0);
    x_ret(c);

    /* drop(rcx object): free an owned value exactly once, walking
       record fields and map keys through any nesting. Null is a
       no-op for a moved-from local. */
    x_set_label(c, heap[HEAP_DROP]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 96);
    x_store_mem(c, X_RCX, X_RSP, 0);
    size_t drop_done = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, drop_done);
    x_load_mem(c, X_R8, X_RCX, 24);       /* kind */
    if (uses_files) {
        x_alu_ri(c, 7, X_R8, T_FILE);
        size_t drop_file = x_new_label(c);
        x_jcc(c, XCC_E, drop_file);
        size_t drop_not_file = x_new_label(c);
        x_jmp(c, drop_not_file);
        x_set_label(c, drop_file);
        x_load_mem(c, X_RCX, X_RSP, 0);
        x_call(c, io[IO_DROP_FILE]);
        x_jmp(c, drop_done);
        x_set_label(c, drop_not_file);
        x_load_mem(c, X_R8, X_RSP, 0);
        x_load_mem(c, X_R8, X_R8, 24);
    }
    if (uses_window) {
        /* A window closes exactly once on drop, like a file,
           including nested inside a record. */
        x_alu_ri(c, 7, X_R8, T_WINDOW);
        size_t drop_window = x_new_label(c);
        x_jcc(c, XCC_E, drop_window);
        size_t drop_not_window = x_new_label(c);
        x_jmp(c, drop_not_window);
        x_set_label(c, drop_window);
        x_load_mem(c, X_RCX, X_RSP, 0);
        x_call(c, win[XWIN_DROP]);
        x_jmp(c, drop_done);
        x_set_label(c, drop_not_window);
        x_load_mem(c, X_R8, X_RSP, 0);
        x_load_mem(c, X_R8, X_R8, 24);
    }
    x_alu_ri(c, 7, X_R8, T_MAP);
    size_t drop_map = x_new_label(c);
    x_jcc(c, XCC_E, drop_map);
    x_alu_ri(c, 7, X_R8, RECORD_TYPE_BASE);
    size_t drop_record = x_new_label(c);
    x_jcc(c, XCC_AE, drop_record);
    size_t drop_free = x_new_label(c);
    x_jmp(c, drop_free);
    x_set_label(c, drop_map);
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RSP, 8);      /* index */
    size_t drop_map_loop = x_new_label(c);
    x_set_label(c, drop_map_loop);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_load_mem(c, X_R8, X_RAX, 8);        /* capacity */
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_AE, drop_free);
    x_mov_rr(c, X_R9, X_RDX);
    x_shl_imm(c, X_R9, 4);
    x_lea_mem(c, X_R9, X_R9, 32);
    x_alu_rr(c, 0x01, X_R9, X_RAX);
    x_load_mem(c, X_R10, X_R9, 0);        /* key */
    x_alu_ri(c, 7, X_R10, 1);
    size_t drop_map_next = x_new_label(c);
    x_jcc(c, XCC_BE, drop_map_next);
    x_mov_rr(c, X_RCX, X_R10);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, drop_map_next);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RSP, 8);
    x_jmp(c, drop_map_loop);
    x_set_label(c, drop_record);
    x_alu_ri(c, 5, X_R8, RECORD_TYPE_BASE);
    x_mov_rr(c, X_R9, X_R8);
    x_shl_imm(c, X_R9, 6);
    x_shl_imm(c, X_R8, 3);
    x_alu_rr(c, 0x01, X_R8, X_R9);        /* shape index * 72 */
    x_lea_data(c, X_R9, shape_meta_label);
    x_alu_rr(c, 0x01, X_R9, X_R8);
    x_store_mem(c, X_R9, X_RSP, 16);      /* metadata */
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RSP, 8);      /* field index */
    size_t drop_record_loop = x_new_label(c);
    x_set_label(c, drop_record_loop);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_load_mem(c, X_R8, X_RAX, 0);        /* field count */
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    x_jcc(c, XCC_AE, drop_free);
    x_load_mem(c, X_R9, X_RSP, 16);
    x_lea_mem(c, X_R9, X_R9, 1);
    x_load_byte(c, X_R10, X_R9, X_RDX);   /* field type */
    size_t drop_field_owned = x_new_label(c);
    size_t drop_field_next = x_new_label(c);
    x_alu_ri(c, 7, X_R10, T_STRING);
    x_jcc(c, XCC_E, drop_field_owned);
    x_alu_ri(c, 7, X_R10, T_ARRAY);
    x_jcc(c, XCC_E, drop_field_owned);
    x_alu_ri(c, 7, X_R10, T_BUILDER);
    x_jcc(c, XCC_E, drop_field_owned);
    x_alu_ri(c, 7, X_R10, T_FILE);
    x_jcc(c, XCC_E, drop_field_owned);
    x_alu_ri(c, 7, X_R10, T_MAP);
    x_jcc(c, XCC_E, drop_field_owned);
    x_alu_ri(c, 7, X_R10, T_FARRAY);
    x_jcc(c, XCC_E, drop_field_owned);
    x_alu_ri(c, 7, X_R10, T_FRAMEBUFFER);
    x_jcc(c, XCC_E, drop_field_owned);
    if (uses_window) {
        x_alu_ri(c, 7, X_R10, T_WINDOW);
        x_jcc(c, XCC_E, drop_field_owned);
    }
    x_alu_ri(c, 7, X_R10, RECORD_TYPE_BASE);
    x_jcc(c, XCC_B, drop_field_next);
    x_set_label(c, drop_field_owned);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_mov_rr(c, X_R9, X_RDX);
    x_shl_imm(c, X_R9, 3);
    x_lea_mem(c, X_R9, X_R9, 32);
    x_alu_rr(c, 0x01, X_R9, X_RAX);
    x_load_mem(c, X_RCX, X_R9, 0);        /* field value */
    x_call(c, heap[HEAP_DROP]);
    x_set_label(c, drop_field_next);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RSP, 8);
    x_jmp(c, drop_record_loop);
    x_set_label(c, drop_free);
    x_load_mem(c, X_RCX, X_RSP, 0);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, drop_done);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* map_new(rcx capacity hint) -> rax map. Internal capacity
       is a power of two, at least 16, at least twice the hint. */
    x_set_label(c, heap[HEAP_MAP_NEW]);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_L, trap_stub[TRAP_MAP_CAP]);
    x_mov_ri(c, X_RDX, 100000000ULL);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_G, trap_stub[TRAP_MAP_CAP]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 48);
    x_shl_imm(c, X_RCX, 1);               /* hint * 2 */
    x_mov_ri(c, X_RDX, 16);               /* capacity */
    size_t map_new_cap = x_new_label(c);
    size_t map_new_alloc = x_new_label(c);
    x_set_label(c, map_new_cap);
    x_alu_rr(c, 0x39, X_RDX, X_RCX);
    x_jcc(c, XCC_AE, map_new_alloc);
    x_shl_imm(c, X_RDX, 1);
    x_jmp(c, map_new_cap);
    x_set_label(c, map_new_alloc);
    x_store_mem(c, X_RDX, X_RSP, 0);
    x_mov_rr(c, X_RCX, X_RDX);
    x_shl_imm(c, X_RCX, 4);
    x_alu_ri(c, 0, X_RCX, 32);
    x_store_mem(c, X_RCX, X_RSP, 8);
    x_call(c, heap[HEAP_ALLOC]);
    x_store_mem(c, X_RAX, X_RSP, 16);
    x_mov_rr(c, X_RCX, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_call(c, heap[HEAP_MEMSET0]);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RAX, 0);      /* count */
    x_store_mem(c, X_RDX, X_RAX, 16);     /* used */
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);      /* capacity */
    x_mov_ri(c, X_RDX, T_MAP);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* map_hash(rcx key string) -> rax keyed hash. Same byte loop
       and finalizer as the interpreter, with the operating
       system seed from allocator state. */
    x_set_label(c, heap[HEAP_MAP_HASH]);
    x_load_mem(c, X_R8, X_RCX, 0);        /* byte length */
    x_lea_mem(c, X_R9, X_RCX, 32);        /* bytes */
    x_mov_ri(c, X_RAX, 1469598103934665603ULL);
    x_load_mem(c, X_RDX, X_R14, 32);      /* seed */
    x_alu_rr(c, 0x31, X_RAX, X_RDX);
    x_mov_ri(c, X_R10, 0);                /* index */
    x_mov_ri(c, X_R11, 1099511628211ULL);
    size_t hash_loop = x_new_label(c);
    size_t hash_final = x_new_label(c);
    x_set_label(c, hash_loop);
    x_alu_rr(c, 0x39, X_R10, X_R8);
    x_jcc(c, XCC_AE, hash_final);
    x_load_byte(c, X_RDX, X_R9, X_R10);
    x_alu_rr(c, 0x31, X_RAX, X_RDX);
    x_imul_rr(c, X_RAX, X_R11);
    x_alu_ri(c, 0, X_R10, 1);
    x_jmp(c, hash_loop);
    x_set_label(c, hash_final);
    x_mov_rr(c, X_RDX, X_RAX);
    x_shr_imm(c, X_RDX, 33);
    x_alu_rr(c, 0x31, X_RAX, X_RDX);
    x_mov_ri(c, X_RDX, 0xff51afd7ed558ccdULL);
    x_imul_rr(c, X_RAX, X_RDX);
    x_mov_rr(c, X_RDX, X_RAX);
    x_shr_imm(c, X_RDX, 33);
    x_alu_rr(c, 0x31, X_RAX, X_RDX);
    x_mov_ri(c, X_RDX, 0xc4ceb9fe1a85ec53ULL);
    x_imul_rr(c, X_RAX, X_RDX);
    x_mov_rr(c, X_RDX, X_RAX);
    x_shr_imm(c, X_RDX, 33);
    x_alu_rr(c, 0x31, X_RAX, X_RDX);
    x_ret(c);

    /* map_slot(rcx map, rdx key) -> rax slot, rdx found. Linear
       probing, first tombstone is reused for an absent key. */
    x_set_label(c, heap[HEAP_MAP_SLOT]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 96);
    x_store_mem(c, X_RCX, X_RSP, 0);
    x_store_mem(c, X_RDX, X_RSP, 8);
    x_load_mem(c, X_R8, X_RCX, 8);
    x_alu_ri(c, 5, X_R8, 1);              /* mask */
    x_store_mem(c, X_R8, X_RSP, 16);
    x_mov_rr(c, X_RCX, X_RDX);
    x_call(c, heap[HEAP_MAP_HASH]);
    x_load_mem(c, X_R8, X_RSP, 16);
    x_alu_rr(c, 0x21, X_RAX, X_R8);
    x_store_mem(c, X_RAX, X_RSP, 24);     /* index */
    x_mov_ri(c, X_RAX, UINT64_MAX);
    x_store_mem(c, X_RAX, X_RSP, 32);     /* reusable */
    size_t slot_loop = x_new_label(c);
    size_t slot_absent = x_new_label(c);
    size_t slot_done = x_new_label(c);
    x_set_label(c, slot_loop);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RSP, 24);
    x_mov_rr(c, X_R9, X_RDX);
    x_shl_imm(c, X_R9, 4);
    x_lea_mem(c, X_R9, X_R9, 32);
    x_alu_rr(c, 0x01, X_R9, X_RAX);       /* entry */
    x_store_mem(c, X_R9, X_RSP, 40);
    x_load_mem(c, X_R10, X_R9, 0);        /* entry key */
    x_alu_rr(c, 0x85, X_R10, X_R10);
    x_jcc(c, XCC_E, slot_absent);
    x_alu_ri(c, 7, X_R10, 1);
    size_t slot_live = x_new_label(c);
    x_jcc(c, XCC_NE, slot_live);
    x_load_mem(c, X_R11, X_RSP, 32);
    x_alu_ri(c, 7, X_R11, 0);
    size_t slot_next = x_new_label(c);
    x_jcc(c, XCC_GE, slot_next);
    x_store_mem(c, X_RDX, X_RSP, 32);
    x_jmp(c, slot_next);
    x_set_label(c, slot_live);
    x_mov_rr(c, X_RCX, X_R10);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_call(c, heap[HEAP_STR_EQ]);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, slot_next);
    x_load_mem(c, X_RAX, X_RSP, 24);
    x_mov_ri(c, X_RDX, 1);
    x_jmp(c, slot_done);
    x_set_label(c, slot_next);
    x_load_mem(c, X_RDX, X_RSP, 24);
    x_alu_ri(c, 0, X_RDX, 1);
    x_load_mem(c, X_R8, X_RSP, 16);
    x_alu_rr(c, 0x21, X_RDX, X_R8);
    x_store_mem(c, X_RDX, X_RSP, 24);
    x_jmp(c, slot_loop);
    x_set_label(c, slot_absent);
    x_load_mem(c, X_RAX, X_RSP, 32);      /* reusable */
    x_alu_ri(c, 7, X_RAX, 0);
    size_t slot_absent_done = x_new_label(c);
    x_jcc(c, XCC_GE, slot_absent_done);
    x_load_mem(c, X_RAX, X_RSP, 24);
    x_set_label(c, slot_absent_done);
    x_mov_ri(c, X_RDX, 0);
    x_set_label(c, slot_done);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* map_grow(rcx old) -> rax new map, twice the capacity.
       Live keys move without copying, tombstones vanish. */
    x_set_label(c, heap[HEAP_MAP_GROW]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 96);
    x_store_mem(c, X_RCX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RCX, 8);
    x_shl_imm(c, X_RDX, 1);               /* new capacity */
    x_store_mem(c, X_RDX, X_RSP, 24);
    x_mov_rr(c, X_RCX, X_RDX);
    x_shl_imm(c, X_RCX, 4);
    x_alu_ri(c, 0, X_RCX, 32);
    x_store_mem(c, X_RCX, X_RSP, 32);
    x_call(c, heap[HEAP_ALLOC_SOFT]);
    x_store_mem(c, X_RAX, X_RSP, 8);      /* new map */
    x_mov_rr(c, X_RCX, X_RAX);
    x_load_mem(c, X_RDX, X_RSP, 32);
    x_call(c, heap[HEAP_MEMSET0]);
    x_load_mem(c, X_RAX, X_RSP, 8);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R8, X_RDX, 0);        /* count */
    x_store_mem(c, X_R8, X_RAX, 0);
    x_store_mem(c, X_R8, X_RAX, 16);      /* used = count */
    x_load_mem(c, X_R8, X_RSP, 24);
    x_store_mem(c, X_R8, X_RAX, 8);
    x_mov_ri(c, X_R8, T_MAP);
    x_store_mem(c, X_R8, X_RAX, 24);
    x_mov_ri(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RSP, 16);     /* index */
    size_t grow_loop = x_new_label(c);
    x_set_label(c, grow_loop);
    x_load_mem(c, X_RAX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RSP, 16);
    x_load_mem(c, X_R8, X_RAX, 8);        /* old capacity */
    x_alu_rr(c, 0x39, X_RDX, X_R8);
    size_t grow_done = x_new_label(c);
    x_jcc(c, XCC_AE, grow_done);
    x_mov_rr(c, X_R9, X_RDX);
    x_shl_imm(c, X_R9, 4);
    x_lea_mem(c, X_R9, X_R9, 32);
    x_alu_rr(c, 0x01, X_R9, X_RAX);       /* old entry */
    x_load_mem(c, X_R10, X_R9, 0);        /* key */
    x_alu_ri(c, 7, X_R10, 1);
    size_t grow_next = x_new_label(c);
    x_jcc(c, XCC_BE, grow_next);
    x_store_mem(c, X_R10, X_RSP, 40);
    x_load_mem(c, X_R11, X_R9, 8);
    x_store_mem(c, X_R11, X_RSP, 48);     /* value */
    x_load_mem(c, X_RCX, X_RSP, 8);
    x_mov_rr(c, X_RDX, X_R10);
    x_call(c, heap[HEAP_MAP_SLOT]);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_shl_imm(c, X_RAX, 4);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);      /* new entry */
    x_load_mem(c, X_R10, X_RSP, 40);
    x_store_mem(c, X_R10, X_RAX, 0);
    x_load_mem(c, X_R11, X_RSP, 48);
    x_store_mem(c, X_R11, X_RAX, 8);
    x_set_label(c, grow_next);
    x_load_mem(c, X_RDX, X_RSP, 16);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RSP, 16);
    x_jmp(c, grow_loop);
    x_set_label(c, grow_done);
    x_load_mem(c, X_RCX, X_RSP, 0);
    x_call(c, heap[HEAP_FREE]);
    x_load_mem(c, X_RAX, X_RSP, 8);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* map_put(rcx map, rdx key, r8 value) -> rax found, rdx map.
       Growth happens before lookup at 70 percent used, even for
       a replacement, matching the interpreter order. */
    x_set_label(c, heap[HEAP_MAP_PUT]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 96);
    x_store_mem(c, X_RCX, X_RSP, 0);
    x_store_mem(c, X_RDX, X_RSP, 8);
    x_store_mem(c, X_R8, X_RSP, 16);
    x_load_mem(c, X_R9, X_RCX, 16);       /* used */
    x_alu_ri(c, 0, X_R9, 1);
    x_mov_rr(c, X_R10, X_R9);
    x_shl_imm(c, X_R10, 3);
    x_shl_imm(c, X_R9, 1);
    x_alu_rr(c, 0x01, X_R9, X_R10);       /* (used + 1) * 10 */
    x_load_mem(c, X_R10, X_RCX, 8);       /* capacity */
    x_mov_rr(c, X_R11, X_R10);
    x_shl_imm(c, X_R11, 3);
    x_alu_rr(c, 0x29, X_R11, X_R10);      /* capacity * 7 */
    x_alu_rr(c, 0x39, X_R9, X_R11);
    size_t put_slot = x_new_label(c);
    x_jcc(c, XCC_B, put_slot);
    x_load_mem(c, X_RCX, X_RSP, 0);
    x_call(c, heap[HEAP_MAP_GROW]);
    x_store_mem(c, X_RAX, X_RSP, 0);
    x_set_label(c, put_slot);
    x_load_mem(c, X_RCX, X_RSP, 0);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_call(c, heap[HEAP_MAP_SLOT]);
    x_store_mem(c, X_RAX, X_RSP, 24);     /* slot */
    x_store_mem(c, X_RDX, X_RSP, 32);     /* found */
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_shl_imm(c, X_RAX, 4);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);      /* entry */
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_load_mem(c, X_RDX, X_RSP, 32);
    size_t put_replace = x_new_label(c);
    size_t put_key = x_new_label(c);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    x_jcc(c, XCC_NE, put_replace);
    x_load_mem(c, X_R10, X_RAX, 0);       /* old key marker */
    x_alu_rr(c, 0x85, X_R10, X_R10);
    x_jcc(c, XCC_NE, put_key);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R10, X_RDX, 16);
    x_alu_ri(c, 0, X_R10, 1);
    x_store_mem(c, X_R10, X_RDX, 16);     /* used */
    x_set_label(c, put_key);
    x_load_mem(c, X_RCX, X_RSP, 8);
    x_mov_ri(c, X_RDX, T_STRING);
    x_call(c, heap[HEAP_CLONE_SOFT]);
    x_load_mem(c, X_RDX, X_RSP, 40);
    x_store_mem(c, X_RAX, X_RDX, 0);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R10, X_RDX, 0);
    x_alu_ri(c, 0, X_R10, 1);
    x_store_mem(c, X_R10, X_RDX, 0);      /* count */
    size_t put_store = x_new_label(c);
    x_jmp(c, put_store);
    x_set_label(c, put_replace);
    x_set_label(c, put_store);
    x_load_mem(c, X_RAX, X_RSP, 40);
    x_load_mem(c, X_R8, X_RSP, 16);
    x_store_mem(c, X_R8, X_RAX, 8);
    x_load_mem(c, X_RAX, X_RSP, 32);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* map_get(rcx map, rdx key) -> rax value, rdx found */
    x_set_label(c, heap[HEAP_MAP_GET]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 64);
    x_store_mem(c, X_RCX, X_RSP, 0);
    x_call(c, heap[HEAP_MAP_SLOT]);
    x_store_mem(c, X_RDX, X_RSP, 8);      /* found */
    size_t map_get_absent = x_new_label(c);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    x_jcc(c, XCC_E, map_get_absent);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_shl_imm(c, X_RAX, 4);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_load_mem(c, X_RAX, X_RAX, 8);
    size_t map_get_done = x_new_label(c);
    x_jmp(c, map_get_done);
    x_set_label(c, map_get_absent);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, map_get_done);
    x_load_mem(c, X_RDX, X_RSP, 8);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);

    /* map_remove(rcx map, rdx key) -> rax found. The key is
       freed and the slot becomes a tombstone. */
    x_set_label(c, heap[HEAP_MAP_REMOVE]);
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_alu_ri(c, 5, X_RSP, 64);
    x_store_mem(c, X_RCX, X_RSP, 0);
    x_call(c, heap[HEAP_MAP_SLOT]);
    x_store_mem(c, X_RDX, X_RSP, 8);      /* found */
    size_t map_remove_done = x_new_label(c);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    x_jcc(c, XCC_E, map_remove_done);
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_shl_imm(c, X_RAX, 4);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);      /* entry */
    x_store_mem(c, X_RAX, X_RSP, 16);
    x_load_mem(c, X_RCX, X_RAX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_load_mem(c, X_RAX, X_RSP, 16);
    x_mov_ri(c, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RAX, 0);      /* tombstone */
    x_load_mem(c, X_RDX, X_RSP, 0);
    x_load_mem(c, X_R8, X_RDX, 0);
    x_alu_ri(c, 5, X_R8, 1);
    x_store_mem(c, X_R8, X_RDX, 0);       /* count */
    x_set_label(c, map_remove_done);
    x_load_mem(c, X_RAX, X_RSP, 8);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);
}


/* ------------------------------------------------------------------ */
/* Native input, files, clock, and random for Windows x64           */
/* (iteration 16), mirroring the ARM64 helpers. Arguments in rcx,   */
/* rdx, r8, r9; result in rax, second result in rdx. rbx, r12,      */
/* r13, r14 preserved. Locals live at rsp+64 and up, leaving the    */
/* shadow space and stack arguments for Windows calls below.        */
/*                                                                    */
/* Confinement design: a native binary has no runner and no grant,  */
/* so file access is confined to the current directory subtree,     */
/* always. Windows has no openat walk in the plain Win32 surface    */
/* used here, so the check is: refuse absolute, drive, device,      */
/* parent, and trailing-dot or trailing-space forms lexically;      */
/* resolve the parent directory and the current directory to        */
/* final paths and require the parent to be inside; if the final    */
/* component already exists, resolve it too and require it inside   */
/* before any truncating open. A race remains between that check    */
/* and the real open, the same shape as the interpreter             */
/* check-then-open race, and SECURITY.md says so plainly.           */
/* ------------------------------------------------------------------ */

static void x_io_prologue(X64Code *c, int frame) {
    x_push(c, X_RBP);
    x_mov_rr(c, X_RBP, X_RSP);
    x_byte(c, 0x48); x_byte(c, 0x83); x_byte(c, 0xE4);
    x_byte(c, 0xF0);                    /* and rsp, -16 */
    x_alu_ri(c, 5, X_RSP, frame);
}
static void x_io_epilogue(X64Code *c) {
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_ret(c);
}
static void x_loc_load(X64Code *c, int reg, int idx) {
    x_load_mem(c, reg, X_RSP, 64 + idx * 8);
}
static void x_loc_store(X64Code *c, int reg, int idx) {
    x_store_mem(c, reg, X_RSP, 64 + idx * 8);
}
static void x_loc_zero(X64Code *c, int idx) {
    x_mov_ri(c, X_RAX, 0);
    x_loc_store(c, X_RAX, idx);
}
/* movzx reg, word [base + index*2] */
static void x_load_word(X64Code *c, int reg, int base, int index) {
    if (reg >= 8 || index >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, index >= 8, base >= 8);
    }
    x_byte(c, 0x0F);
    x_byte(c, 0xB7);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)((1 << 6) | ((index & 7) << 3) |
                        (base & 7)));
}
/* mov word [base + index*2], reg low word */
static void x_store_word(X64Code *c, int reg, int base, int index) {
    x_byte(c, 0x66);
    if (reg >= 8 || index >= 8 || base >= 8) {
        x_rex(c, 0, reg >= 8, index >= 8, base >= 8);
    }
    x_byte(c, 0x89);
    x_byte(c, x_modrm(0, reg, 4));
    x_byte(c, (uint8_t)((1 << 6) | ((index & 7) << 3) |
                        (base & 7)));
}

static void x_emit_io(X64Code *c, const size_t *trap_stub,
                      const size_t *heap, size_t *io) {
    size_t lbl_conv = x_new_label(c);
    size_t lbl_validate = x_new_label(c);
    size_t lbl_final_inside = x_new_label(c);
    size_t lbl_cwd_final = x_new_label(c);

    /* str_from(rcx src, rdx byte_len, r8 cp_len, r9 mode).
       Mode 0 counts soft, mode 1 raw. See the ARM64 helper. */
    x_set_label(c, io[IO_STR_FROM]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_store(c, X_R8, 2);
    x_loc_store(c, X_R9, 3);
    x_mov_rr(c, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RCX, 33);
    x_alu_rr(c, 0x85, X_R9, X_R9);
    size_t sf_raw = x_new_label(c);
    size_t sf_done = x_new_label(c);
    x_jcc(c, XCC_NE, sf_raw);
    x_call(c, heap[HEAP_ALLOC_SOFT]);
    x_jmp(c, sf_done);
    x_set_label(c, sf_raw);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_set_label(c, sf_done);
    x_loc_store(c, X_RAX, 4);
    x_loc_load(c, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_loc_load(c, X_RDX, 2);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_STRING);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_loc_load(c, X_RDX, 0);
    x_loc_load(c, X_R8, 1);
    x_call(c, heap[HEAP_MEMCPY]);
    x_loc_load(c, X_RAX, 4);
    x_loc_load(c, X_RDX, 1);
    x_lea_mem(c, X_RCX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_byte(c, 0xC6); x_byte(c, 0x01); x_byte(c, 0);
    x_io_epilogue(c);

    /* read_reader(rcx reader, rdx mode) -> rax string, rdx ok.
       Same line semantics as the ARM64 helper and interpreter. */
    x_set_label(c, io[IO_READ_READER]);
    x_io_prologue(c, 256);
    /* locals: 0 reader, 1 mode, 2 out, 3 len, 4 cap, 5 any,
       6 san, 7 san_len, 8 cps, 9 i, 10 ch, 11 need, 12 cp,
       13 result, 14 tmp, 15 nread */
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_mov_ri(c, X_RCX, 256);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 2);
    x_loc_zero(c, 3);
    x_mov_ri(c, X_RAX, 256);
    x_loc_store(c, X_RAX, 4);
    x_loc_zero(c, 5);
    size_t rr_loop = x_new_label(c);
    size_t rr_refill = x_new_label(c);
    size_t rr_have = x_new_label(c);
    size_t rr_eof = x_new_label(c);
    size_t rr_store = x_new_label(c);
    size_t rr_grow = x_new_label(c);
    size_t rr_break = x_new_label(c);
    x_set_label(c, rr_loop);
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, 16);
    x_load_mem(c, X_RDX, X_RAX, 24);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, rr_refill);
    x_jmp(c, rr_have);
    x_set_label(c, rr_refill);
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, 0);       /* handle */
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_E, rr_eof);
    x_alu_ri(c, 7, X_RCX, -1);
    x_jcc(c, XCC_E, rr_eof);
    x_load_mem(c, X_RDX, X_RAX, 8);       /* buffer */
    x_mov_ri(c, X_R8, 8192);
    x_lea_mem(c, X_R9, X_RSP, 64 + 15 * 8);
    x_loc_zero(c, 15);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 32);     /* overlapped */
    x_call_iat(c, XIMP_READ_FILE);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, rr_eof);
    x_loc_load(c, X_RAX, 15);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, rr_eof);
    x_loc_load(c, X_RCX, 0);
    x_store_mem(c, X_RAX, X_RCX, 24);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RCX, 16);
    x_set_label(c, rr_have);
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, 8);
    x_load_mem(c, X_RDX, X_RAX, 16);
    x_load_byte(c, X_R8, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_loc_store(c, X_R8, 10);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 5);
    x_alu_ri(c, 7, X_R8, 10);
    x_jcc(c, XCC_E, rr_break);
    x_loc_load(c, X_RCX, 3);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, rr_grow);
    x_jmp(c, rr_store);
    x_set_label(c, rr_grow);
    x_loc_load(c, X_RCX, 4);
    x_mov_ri(c, X_RDX, 1048576);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, rr_break);
    x_shl_imm(c, X_RCX, 1);
    x_loc_store(c, X_RCX, 4);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 14);
    x_mov_rr(c, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 2);
    x_loc_load(c, X_R8, 3);
    x_call(c, heap[HEAP_MEMCPY]);
    x_loc_load(c, X_RCX, 2);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 14);
    x_loc_store(c, X_RAX, 2);
    x_set_label(c, rr_store);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RCX, 3);
    x_loc_load(c, X_R8, 10);
    x_store_byte(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 3);
    x_jmp(c, rr_loop);
    x_set_label(c, rr_eof);
    x_loc_load(c, X_RAX, 5);
    size_t rr_sanitize = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, rr_sanitize);
    x_lea_mem(c, X_RCX, X_RSP, 64 + 14 * 8);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_loc_load(c, X_R9, 1);
    x_call(c, io[IO_STR_FROM]);
    x_loc_store(c, X_RAX, 13);
    x_loc_load(c, X_RCX, 2);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 13);
    x_mov_ri(c, X_RDX, 0);
    x_io_epilogue(c);
    x_set_label(c, rr_break);
    x_set_label(c, rr_sanitize);
    x_loc_load(c, X_RCX, 3);
    size_t rr_no_cr = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, rr_no_cr);
    x_alu_ri(c, 5, X_RCX, 1);
    x_loc_load(c, X_RAX, 2);
    x_load_byte(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 13);
    size_t rr_cr = x_new_label(c);
    x_jcc(c, XCC_E, rr_cr);
    x_jmp(c, rr_no_cr);
    x_set_label(c, rr_cr);
    x_loc_store(c, X_RCX, 3);
    x_set_label(c, rr_no_cr);
    x_loc_load(c, X_RCX, 3);
    x_mov_ri(c, X_RDX, 3);
    x_imul_rr(c, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RCX, 1);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 6);
    x_loc_zero(c, 7);
    x_loc_zero(c, 8);
    x_loc_zero(c, 9);
    size_t san_loop = x_new_label(c);
    size_t san_done = x_new_label(c);
    x_set_label(c, san_loop);
    x_loc_load(c, X_RCX, 9);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, san_done);
    x_loc_load(c, X_RAX, 2);
    x_load_byte(c, X_R8, X_RAX, X_RCX);
    x_loc_store(c, X_R8, 10);
    x_loc_zero(c, 11);
    x_loc_zero(c, 12);
    size_t san_need1 = x_new_label(c);
    size_t san_need2 = x_new_label(c);
    size_t san_need3 = x_new_label(c);
    size_t san_need4 = x_new_label(c);
    size_t san_check = x_new_label(c);
    x_alu_ri(c, 7, X_R8, 0x80);
    x_jcc(c, XCC_B, san_need1);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 0xE0);
    x_alu_ri(c, 7, X_RAX, 0xC0);
    x_jcc(c, XCC_E, san_need2);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 0xF0);
    x_alu_ri(c, 7, X_RAX, 0xE0);
    x_jcc(c, XCC_E, san_need3);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 0xF8);
    x_alu_ri(c, 7, X_RAX, 0xF0);
    x_jcc(c, XCC_E, san_need4);
    x_jmp(c, san_check);
    x_set_label(c, san_need1);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 11);
    x_loc_store(c, X_R8, 12);
    x_jmp(c, san_check);
    x_set_label(c, san_need2);
    x_mov_ri(c, X_RAX, 2);
    x_loc_store(c, X_RAX, 11);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 31);
    x_loc_store(c, X_RAX, 12);
    x_jmp(c, san_check);
    x_set_label(c, san_need3);
    x_mov_ri(c, X_RAX, 3);
    x_loc_store(c, X_RAX, 11);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 15);
    x_loc_store(c, X_RAX, 12);
    x_jmp(c, san_check);
    x_set_label(c, san_need4);
    x_mov_ri(c, X_RAX, 4);
    x_loc_store(c, X_RAX, 11);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 7);
    x_loc_store(c, X_RAX, 12);
    x_set_label(c, san_check);
    size_t san_invalid = x_new_label(c);
    size_t san_valid = x_new_label(c);
    x_loc_load(c, X_RAX, 11);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, san_invalid);
    x_loc_load(c, X_RCX, 9);
    x_alu_rr(c, 0x01, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_A, san_invalid);
    x_alu_ri(c, 7, X_RAX, 1);
    x_jcc(c, XCC_E, san_valid);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 14);
    size_t san_cont = x_new_label(c);
    size_t san_cont_done = x_new_label(c);
    x_set_label(c, san_cont);
    x_loc_load(c, X_RCX, 14);
    x_loc_load(c, X_RDX, 11);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, san_cont_done);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_R8, 9);
    x_alu_rr(c, 0x01, X_R8, X_RCX);
    x_load_byte(c, X_R9, X_RAX, X_R8);
    x_mov_rr(c, X_RAX, X_R9);
    x_alu_ri(c, 4, X_RAX, 0xC0);
    x_alu_ri(c, 7, X_RAX, 0x80);
    x_jcc(c, XCC_NE, san_invalid);
    x_loc_load(c, X_RAX, 12);
    x_shl_imm(c, X_RAX, 6);
    x_alu_ri(c, 4, X_R9, 0x3F);
    x_alu_rr(c, 0x09, X_RAX, X_R9);
    x_loc_store(c, X_RAX, 12);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 14);
    x_jmp(c, san_cont);
    x_set_label(c, san_cont_done);
    x_loc_load(c, X_RAX, 11);
    x_mov_ri(c, X_RCX, 0x80);
    size_t san_min = x_new_label(c);
    x_alu_ri(c, 7, X_RAX, 2);
    x_jcc(c, XCC_E, san_min);
    x_mov_ri(c, X_RCX, 0x800);
    x_alu_ri(c, 7, X_RAX, 3);
    x_jcc(c, XCC_E, san_min);
    x_mov_ri(c, X_RCX, 0x10000);
    x_set_label(c, san_min);
    x_loc_load(c, X_RAX, 12);
    x_alu_rr(c, 0x39, X_RAX, X_RCX);
    x_jcc(c, XCC_B, san_invalid);
    x_mov_ri(c, X_RCX, 0x10FFFF);
    x_alu_rr(c, 0x39, X_RAX, X_RCX);
    x_jcc(c, XCC_A, san_invalid);
    x_mov_ri(c, X_RCX, 0xD800);
    x_mov_rr(c, X_RDX, X_RAX);
    x_alu_rr(c, 0x29, X_RDX, X_RCX);
    x_mov_ri(c, X_RCX, 0x7FF);
    x_alu_rr(c, 0x39, X_RDX, X_RCX);
    x_jcc(c, XCC_BE, san_invalid);
    x_set_label(c, san_valid);
    x_loc_load(c, X_RCX, 6);
    x_loc_load(c, X_RAX, 7);
    x_alu_rr(c, 0x01, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 2);
    x_loc_load(c, X_RAX, 9);
    x_alu_rr(c, 0x01, X_RDX, X_RAX);
    x_loc_load(c, X_R8, 11);
    x_call(c, heap[HEAP_MEMCPY]);
    x_loc_load(c, X_RAX, 7);
    x_loc_load(c, X_RCX, 11);
    x_alu_rr(c, 0x01, X_RAX, X_RCX);
    x_loc_store(c, X_RAX, 7);
    x_loc_load(c, X_RAX, 9);
    x_alu_rr(c, 0x01, X_RAX, X_RCX);
    x_loc_store(c, X_RAX, 9);
    size_t san_next = x_new_label(c);
    x_jmp(c, san_next);
    x_set_label(c, san_invalid);
    x_loc_load(c, X_RAX, 6);
    x_loc_load(c, X_RCX, 7);
    x_alu_rr(c, 0x01, X_RAX, X_RCX);
    x_mov_ri(c, X_R8, 0xEF);
    x_store_byte_imm(c, X_RAX, 0, X_R8);
    x_mov_ri(c, X_R8, 0xBF);
    x_store_byte_imm(c, X_RAX, 1, X_R8);
    x_mov_ri(c, X_R8, 0xBD);
    x_store_byte_imm(c, X_RAX, 2, X_R8);
    x_alu_ri(c, 0, X_RCX, 3);
    x_loc_store(c, X_RCX, 7);
    x_loc_load(c, X_RAX, 9);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 9);
    x_set_label(c, san_next);
    x_loc_load(c, X_RAX, 8);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 8);
    x_jmp(c, san_loop);
    x_set_label(c, san_done);
    x_loc_load(c, X_RCX, 6);
    x_loc_load(c, X_RDX, 7);
    x_loc_load(c, X_R8, 8);
    x_loc_load(c, X_R9, 1);
    x_call(c, io[IO_STR_FROM]);
    x_loc_store(c, X_RAX, 13);
    x_loc_load(c, X_RCX, 2);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RCX, 6);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 13);
    x_mov_ri(c, X_RDX, 1);
    x_io_epilogue(c);

    /* read_stdin(rcx mode) -> string, ok. Reader in the state
       page at offset 128, handle cached from GetStdHandle. */
    x_set_label(c, io[IO_READ_STDIN]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_load_mem(c, X_RAX, X_R14, 136);
    size_t stdin_ready = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, stdin_ready);
    x_mov_ri(c, X_RCX, 8192);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_store_mem(c, X_RAX, X_R14, 136);
    x_mov_ri(c, X_RCX, (uint64_t)-10);
    x_call_iat(c, XIMP_GET_STD_HANDLE);
    x_store_mem(c, X_RAX, X_R14, 128);
    x_set_label(c, stdin_ready);
    x_lea_mem(c, X_RCX, X_R14, 128);
    x_loc_load(c, X_RDX, 0);
    x_mov_rr(c, X_RSP, X_RBP);
    x_pop(c, X_RBP);
    x_jmp(c, io[IO_READ_READER]);

    /* read_int() -> rax value, rdx ok. Same parse as ARM64. */
    x_set_label(c, io[IO_READ_INT]);
    x_io_prologue(c, 192);
    /* locals: 0 str, 1 i, 2 neg, 3 acc, 4 digits, 5 clamp,
       6 digit, 7 limit, 8 value, 9 ok */
    x_mov_ri(c, X_RCX, 1);
    x_call(c, io[IO_READ_STDIN]);
    x_loc_store(c, X_RAX, 0);
    x_loc_zero(c, 1);
    x_loc_zero(c, 2);
    x_loc_zero(c, 3);
    x_loc_zero(c, 4);
    x_loc_zero(c, 5);
    size_t ri_skip = x_new_label(c);
    size_t ri_sign = x_new_label(c);
    x_set_label(c, ri_skip);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 1);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, ri_sign);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_load_byte(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 32);
    size_t ri_blank = x_new_label(c);
    x_jcc(c, XCC_E, ri_blank);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 5, X_RAX, 9);
    x_alu_ri(c, 7, X_RAX, 4);
    x_jcc(c, XCC_A, ri_sign);
    x_set_label(c, ri_blank);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 1);
    x_jmp(c, ri_skip);
    x_set_label(c, ri_sign);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 1);
    x_load_mem(c, X_RDX, X_RAX, 0);
    size_t ri_digits = x_new_label(c);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, ri_digits);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_load_byte(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 45);
    size_t ri_plus = x_new_label(c);
    x_jcc(c, XCC_NE, ri_plus);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 2);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 1);
    x_jmp(c, ri_digits);
    x_set_label(c, ri_plus);
    x_alu_ri(c, 7, X_R8, 43);
    x_jcc(c, XCC_NE, ri_digits);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 1);
    x_set_label(c, ri_digits);
    size_t ri_loop = x_new_label(c);
    size_t ri_done = x_new_label(c);
    x_set_label(c, ri_loop);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 1);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, ri_done);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_load_byte(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 5, X_R8, 48);
    x_alu_ri(c, 7, X_R8, 9);
    x_jcc(c, XCC_A, ri_done);
    x_loc_store(c, X_R8, 6);
    x_loc_load(c, X_RAX, 4);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 4);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 1);
    x_loc_load(c, X_RAX, 5);
    size_t ri_next = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, ri_next);
    x_loc_load(c, X_RAX, 2);
    size_t ri_limit = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, ri_limit);
    x_mov_ri(c, X_RAX, 0x8000000000000000ULL);
    size_t ri_have_limit = x_new_label(c);
    x_jmp(c, ri_have_limit);
    x_set_label(c, ri_limit);
    x_mov_ri(c, X_RAX, 0x7FFFFFFFFFFFFFFFULL);
    x_set_label(c, ri_have_limit);
    x_loc_store(c, X_RAX, 7);
    x_loc_load(c, X_RCX, 6);
    x_alu_rr(c, 0x29, X_RAX, X_RCX);
    x_mov_ri(c, X_RCX, 10);
    x_byte(c, 0x31); x_byte(c, 0xD2);     /* xor edx, edx */
    x_rex(c, 1, 0, 0, 0); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 6, X_RCX));      /* div rcx */
    x_loc_load(c, X_RCX, 3);
    x_alu_rr(c, 0x39, X_RCX, X_RAX);
    size_t ri_acc = x_new_label(c);
    x_jcc(c, XCC_BE, ri_acc);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 5);
    x_jmp(c, ri_next);
    x_set_label(c, ri_acc);
    x_mov_ri(c, X_RDX, 10);
    x_imul_rr(c, X_RCX, X_RDX);
    x_loc_load(c, X_R8, 6);
    x_alu_rr(c, 0x01, X_RCX, X_R8);
    x_loc_store(c, X_RCX, 3);
    x_set_label(c, ri_next);
    x_jmp(c, ri_loop);
    x_set_label(c, ri_done);
    x_loc_load(c, X_RAX, 4);
    size_t ri_bad = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, ri_bad);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 1);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_NE, ri_bad);
    x_loc_load(c, X_RAX, 5);
    size_t ri_value = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, ri_value);
    x_loc_load(c, X_RAX, 7);
    x_loc_store(c, X_RAX, 3);
    x_set_label(c, ri_value);
    x_loc_load(c, X_RAX, 3);
    x_loc_load(c, X_RCX, 2);
    size_t ri_pos = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, ri_pos);
    x_rex(c, 1, 0, 0, 0); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 3, X_RAX));      /* neg rax */
    x_set_label(c, ri_pos);
    x_loc_store(c, X_RAX, 8);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 9);
    size_t ri_free = x_new_label(c);
    x_jmp(c, ri_free);
    x_set_label(c, ri_bad);
    x_loc_zero(c, 8);
    x_loc_zero(c, 9);
    x_set_label(c, ri_free);
    x_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 8);
    x_loc_load(c, X_RDX, 9);
    x_io_epilogue(c);

    /* conv_path(rcx path string) -> rax wide buffer, rdx units,
       r8 valid. UTF-8 to UTF-16 with surrogate pairs. A NUL
       codepoint or malformed sequence makes valid 0. The buffer
       is raw allocated; the caller frees it. */
    x_set_label(c, lbl_conv);
    x_io_prologue(c, 192);
    /* locals: 0 str, 1 buf, 2 i, 3 units, 4 cp, 5 width */
    x_loc_store(c, X_RCX, 0);
    x_load_mem(c, X_RCX, X_RCX, 0);
    x_alu_ri(c, 0, X_RCX, 1);
    x_shl_imm(c, X_RCX, 1);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 1);
    x_loc_zero(c, 2);
    x_loc_zero(c, 3);
    size_t cv_loop = x_new_label(c);
    size_t cv_done = x_new_label(c);
    size_t cv_bad = x_new_label(c);
    x_set_label(c, cv_loop);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 2);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, cv_done);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_load_byte(c, X_R8, X_RAX, X_RCX);
    x_alu_rr(c, 0x85, X_R8, X_R8);
    x_jcc(c, XCC_E, cv_bad);
    size_t cv_w1 = x_new_label(c);
    size_t cv_w2 = x_new_label(c);
    size_t cv_w3 = x_new_label(c);
    size_t cv_w4 = x_new_label(c);
    size_t cv_fold = x_new_label(c);
    x_alu_ri(c, 7, X_R8, 0x80);
    x_jcc(c, XCC_B, cv_w1);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 0xE0);
    x_alu_ri(c, 7, X_RAX, 0xC0);
    x_jcc(c, XCC_E, cv_w2);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 0xF0);
    x_alu_ri(c, 7, X_RAX, 0xE0);
    x_jcc(c, XCC_E, cv_w3);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 0xF8);
    x_alu_ri(c, 7, X_RAX, 0xF0);
    x_jcc(c, XCC_E, cv_w4);
    x_jmp(c, cv_bad);
    x_set_label(c, cv_w1);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 5);
    x_loc_store(c, X_R8, 4);
    x_jmp(c, cv_fold);
    x_set_label(c, cv_w2);
    x_mov_ri(c, X_RAX, 2);
    x_loc_store(c, X_RAX, 5);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 31);
    x_loc_store(c, X_RAX, 4);
    x_jmp(c, cv_fold);
    x_set_label(c, cv_w3);
    x_mov_ri(c, X_RAX, 3);
    x_loc_store(c, X_RAX, 5);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 15);
    x_loc_store(c, X_RAX, 4);
    x_jmp(c, cv_fold);
    x_set_label(c, cv_w4);
    x_mov_ri(c, X_RAX, 4);
    x_loc_store(c, X_RAX, 5);
    x_mov_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 4, X_RAX, 7);
    x_loc_store(c, X_RAX, 4);
    x_set_label(c, cv_fold);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RAX, 5);
    x_alu_rr(c, 0x01, X_RCX, X_RAX);
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_A, cv_bad);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 6);             /* k */
    size_t cv_cont = x_new_label(c);
    size_t cv_emit = x_new_label(c);
    x_set_label(c, cv_cont);
    x_loc_load(c, X_RCX, 6);
    x_loc_load(c, X_RDX, 5);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, cv_emit);
    x_loc_load(c, X_RAX, 0);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_loc_load(c, X_R8, 2);
    x_alu_rr(c, 0x01, X_R8, X_RCX);
    x_load_byte(c, X_R9, X_RAX, X_R8);
    x_mov_rr(c, X_RAX, X_R9);
    x_alu_ri(c, 4, X_RAX, 0xC0);
    x_alu_ri(c, 7, X_RAX, 0x80);
    x_jcc(c, XCC_NE, cv_bad);
    x_loc_load(c, X_RAX, 4);
    x_shl_imm(c, X_RAX, 6);
    x_alu_ri(c, 4, X_R9, 0x3F);
    x_alu_rr(c, 0x09, X_RAX, X_R9);
    x_loc_store(c, X_RAX, 4);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 6);
    x_jmp(c, cv_cont);
    x_set_label(c, cv_emit);
    x_loc_load(c, X_RAX, 4);
    x_mov_ri(c, X_RCX, 0x10000);
    x_alu_rr(c, 0x39, X_RAX, X_RCX);
    size_t cv_single = x_new_label(c);
    x_jcc(c, XCC_B, cv_single);
    x_alu_rr(c, 0x29, X_RAX, X_RCX);
    x_mov_rr(c, X_R8, X_RAX);
    x_shr_imm(c, X_R8, 10);
    x_alu_ri(c, 0, X_R8, 0xD800);
    x_loc_load(c, X_RCX, 1);
    x_loc_load(c, X_RDX, 3);
    x_store_word(c, X_R8, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RDX, 1);
    x_loc_store(c, X_RDX, 3);
    x_alu_ri(c, 4, X_RAX, 0x3FF);
    x_alu_ri(c, 0, X_RAX, 0xDC00);
    x_set_label(c, cv_single);
    x_loc_load(c, X_RCX, 1);
    x_loc_load(c, X_RDX, 3);
    x_store_word(c, X_RAX, X_RCX, X_RDX);
    x_alu_ri(c, 0, X_RDX, 1);
    x_loc_store(c, X_RDX, 3);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RAX, 5);
    x_alu_rr(c, 0x01, X_RCX, X_RAX);
    x_loc_store(c, X_RCX, 2);
    x_jmp(c, cv_loop);
    x_set_label(c, cv_done);
    x_loc_load(c, X_RCX, 1);
    x_loc_load(c, X_RDX, 3);
    x_mov_ri(c, X_RAX, 0);
    x_store_word(c, X_RAX, X_RCX, X_RDX);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_mov_ri(c, X_R8, 1);
    x_io_epilogue(c);
    x_set_label(c, cv_bad);
    x_loc_load(c, X_RAX, 1);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_io_epilogue(c);

    /* validate(rcx wide, rdx units) -> rax ok, rdx parent_units,
       r8 last_start. Lexical confinement rules for Windows. */
    x_set_label(c, lbl_validate);
    x_io_prologue(c, 256);
    /* locals: 0 buf, 1 units, 2 i, 3 comp_start, 4 comp_len,
       5 last_start, 6 base_len, 7 pack, 8 mult, 9 j */
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_mov_ri(c, X_RAX, -1);
    x_loc_store(c, X_RAX, 5);
    size_t va_bad = x_new_label(c);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    x_jcc(c, XCC_E, va_bad);
    x_mov_ri(c, X_RCX, 0);
    x_loc_load(c, X_RAX, 0);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 47);
    x_jcc(c, XCC_E, va_bad);
    x_alu_ri(c, 7, X_R8, 92);
    x_jcc(c, XCC_E, va_bad);
    x_loc_load(c, X_RCX, 1);
    x_alu_ri(c, 5, X_RCX, 1);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 47);
    x_jcc(c, XCC_E, va_bad);
    x_alu_ri(c, 7, X_R8, 92);
    x_jcc(c, XCC_E, va_bad);
    /* No colon anywhere: drives and alternate streams. */
    x_loc_zero(c, 2);
    size_t va_colon = x_new_label(c);
    size_t va_scan = x_new_label(c);
    x_set_label(c, va_colon);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RDX, 1);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, va_scan);
    x_loc_load(c, X_RAX, 0);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 58);
    x_jcc(c, XCC_E, va_bad);
    x_alu_ri(c, 7, X_R8, 32);
    x_jcc(c, XCC_B, va_bad);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 2);
    x_jmp(c, va_colon);
    x_set_label(c, va_scan);
    x_loc_zero(c, 2);
    size_t va_comp_loop = x_new_label(c);
    size_t va_done = x_new_label(c);
    x_set_label(c, va_comp_loop);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RDX, 1);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, va_done);
    x_loc_store(c, X_RCX, 3);
    size_t va_comp = x_new_label(c);
    size_t va_comp_done = x_new_label(c);
    x_set_label(c, va_comp);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RDX, 1);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, va_comp_done);
    x_loc_load(c, X_RAX, 0);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 47);
    x_jcc(c, XCC_E, va_comp_done);
    x_alu_ri(c, 7, X_R8, 92);
    x_jcc(c, XCC_E, va_comp_done);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 2);
    x_jmp(c, va_comp);
    x_set_label(c, va_comp_done);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x29, X_RCX, X_RDX);
    x_loc_store(c, X_RCX, 4);
    size_t va_next = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, va_next);
    /* Single dot component: allowed, not meaningful. */
    x_alu_ri(c, 7, X_RCX, 1);
    size_t va_not_dot = x_new_label(c);
    x_jcc(c, XCC_NE, va_not_dot);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 3);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 46);
    x_jcc(c, XCC_E, va_next);
    x_set_label(c, va_not_dot);
    /* Dotdot refused. */
    x_loc_load(c, X_RCX, 4);
    x_alu_ri(c, 7, X_RCX, 2);
    size_t va_not_dotdot = x_new_label(c);
    x_jcc(c, XCC_NE, va_not_dotdot);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RCX, 3);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 46);
    x_jcc(c, XCC_NE, va_not_dotdot);
    x_alu_ri(c, 0, X_RCX, 1);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 46);
    x_jcc(c, XCC_E, va_bad);
    x_set_label(c, va_not_dotdot);
    /* Trailing dot or space refused: Win32 would strip it and
       open a different name than the program wrote. */
    x_loc_load(c, X_RCX, 3);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x01, X_RCX, X_RDX);
    x_alu_ri(c, 5, X_RCX, 1);
    x_loc_load(c, X_RAX, 0);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 46);
    x_jcc(c, XCC_E, va_bad);
    x_alu_ri(c, 7, X_R8, 32);
    x_jcc(c, XCC_E, va_bad);
    /* Reserved device base name refused. Base is the part
       before the first dot. Pack up to four ASCII units. */
    x_loc_load(c, X_RCX, 4);
    x_loc_store(c, X_RCX, 6);
    x_loc_zero(c, 9);
    size_t va_base = x_new_label(c);
    size_t va_base_done = x_new_label(c);
    x_set_label(c, va_base);
    x_loc_load(c, X_RCX, 9);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, va_base_done);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_R8, 3);
    x_alu_rr(c, 0x01, X_R8, X_RCX);
    x_load_word(c, X_R9, X_RAX, X_R8);
    x_alu_ri(c, 7, X_R9, 46);
    size_t va_base_next = x_new_label(c);
    x_jcc(c, XCC_NE, va_base_next);
    x_loc_store(c, X_RCX, 6);
    x_jmp(c, va_base_done);
    x_set_label(c, va_base_next);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 9);
    x_jmp(c, va_base);
    x_set_label(c, va_base_done);
    x_loc_load(c, X_RCX, 6);
    x_alu_ri(c, 7, X_RCX, 3);
    size_t va_pack = x_new_label(c);
    size_t va_meaningful = x_new_label(c);
    x_jcc(c, XCC_E, va_pack);
    x_alu_ri(c, 7, X_RCX, 4);
    x_jcc(c, XCC_NE, va_meaningful);
    x_set_label(c, va_pack);
    x_loc_zero(c, 7);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 8);
    x_loc_zero(c, 9);
    size_t va_pack_loop = x_new_label(c);
    size_t va_pack_done = x_new_label(c);
    x_set_label(c, va_pack_loop);
    x_loc_load(c, X_RCX, 9);
    x_loc_load(c, X_RDX, 6);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, va_pack_done);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_R8, 3);
    x_alu_rr(c, 0x01, X_R8, X_RCX);
    x_load_word(c, X_R9, X_RAX, X_R8);
    x_alu_ri(c, 7, X_R9, 97);
    size_t va_upper = x_new_label(c);
    x_jcc(c, XCC_B, va_upper);
    x_alu_ri(c, 7, X_R9, 122);
    x_jcc(c, XCC_A, va_upper);
    x_alu_ri(c, 5, X_R9, 32);
    x_set_label(c, va_upper);
    x_alu_ri(c, 7, X_R9, 128);
    x_jcc(c, XCC_AE, va_meaningful);
    x_loc_load(c, X_RAX, 8);
    x_imul_rr(c, X_R9, X_RAX);
    x_loc_load(c, X_RAX, 7);
    x_alu_rr(c, 0x01, X_RAX, X_R9);
    x_loc_store(c, X_RAX, 7);
    x_loc_load(c, X_RAX, 8);
    x_shl_imm(c, X_RAX, 8);
    x_loc_store(c, X_RAX, 8);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 9);
    x_jmp(c, va_pack_loop);
    x_set_label(c, va_pack_done);
    x_loc_load(c, X_RAX, 7);
    static const char *const reserved[] = {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5",
        "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5",
        "LPT6", "LPT7", "LPT8", "LPT9"
    };
    for (size_t r = 0; r < sizeof reserved / sizeof *reserved; r++) {
        uint64_t pack = 0;
        for (int k = 0; reserved[r][k]; k++) {
            pack |= (uint64_t)(uint8_t)reserved[r][k] << (8 * k);
        }
        x_mov_ri(c, X_RCX, pack);
        x_alu_rr(c, 0x39, X_RAX, X_RCX);
        x_jcc(c, XCC_E, va_bad);
    }
    x_set_label(c, va_meaningful);
    x_loc_load(c, X_RCX, 3);
    x_loc_store(c, X_RCX, 5);
    x_set_label(c, va_next);
    x_loc_load(c, X_RCX, 2);
    x_loc_load(c, X_RDX, 1);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, va_done);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 2);
    x_jmp(c, va_comp_loop);
    x_set_label(c, va_done);
    x_loc_load(c, X_R8, 5);
    x_alu_ri(c, 7, X_R8, 0);
    size_t va_parent = x_new_label(c);
    x_jcc(c, XCC_G, va_parent);
    x_mov_ri(c, X_RDX, 0);
    size_t va_ok = x_new_label(c);
    x_jmp(c, va_ok);
    x_set_label(c, va_parent);
    x_mov_rr(c, X_RDX, X_R8);
    x_alu_ri(c, 5, X_RDX, 1);
    x_set_label(c, va_ok);
    x_mov_ri(c, X_RAX, 1);
    x_io_epilogue(c);
    x_set_label(c, va_bad);
    x_mov_ri(c, X_RAX, 0);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_io_epilogue(c);

    /* final_inside(rcx handle, rdx cwd wide, r8 cwd units)
       -> rax 1 when the handle final path is the cwd or below
       it. ASCII case-insensitive, exact otherwise. */
    x_set_label(c, lbl_final_inside);
    x_io_prologue(c, 192);
    /* locals: 0 handle, 1 cwd, 2 cwd_len, 3 buf, 4 len, 5 i */
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_store(c, X_R8, 2);
    x_mov_ri(c, X_RCX, 65536);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 3);
    x_loc_load(c, X_RCX, 0);
    x_mov_rr(c, X_RDX, X_RAX);
    x_mov_ri(c, X_R8, 32768);
    x_mov_ri(c, X_R9, 0);
    x_call_iat(c, XIMP_GET_FINAL_PATH);
    x_loc_store(c, X_RAX, 4);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t fi_no = x_new_label(c);
    x_jcc(c, XCC_E, fi_no);
    x_mov_ri(c, X_RCX, 32768);
    x_alu_rr(c, 0x39, X_RAX, X_RCX);
    x_jcc(c, XCC_AE, fi_no);
    x_loc_load(c, X_RDX, 2);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_B, fi_no);
    x_loc_zero(c, 5);
    size_t fi_loop = x_new_label(c);
    size_t fi_prefix = x_new_label(c);
    x_set_label(c, fi_loop);
    x_loc_load(c, X_RCX, 5);
    x_loc_load(c, X_RDX, 2);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    x_jcc(c, XCC_AE, fi_prefix);
    x_loc_load(c, X_RAX, 3);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_loc_load(c, X_RAX, 1);
    x_load_word(c, X_R9, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 97);
    size_t fi_a = x_new_label(c);
    x_jcc(c, XCC_B, fi_a);
    x_alu_ri(c, 7, X_R8, 122);
    x_jcc(c, XCC_A, fi_a);
    x_alu_ri(c, 5, X_R8, 32);
    x_set_label(c, fi_a);
    x_alu_ri(c, 7, X_R9, 97);
    size_t fi_b = x_new_label(c);
    x_jcc(c, XCC_B, fi_b);
    x_alu_ri(c, 7, X_R9, 122);
    x_jcc(c, XCC_A, fi_b);
    x_alu_ri(c, 5, X_R9, 32);
    x_set_label(c, fi_b);
    x_alu_rr(c, 0x39, X_R8, X_R9);
    x_jcc(c, XCC_NE, fi_no);
    x_alu_ri(c, 0, X_RCX, 1);
    x_loc_store(c, X_RCX, 5);
    x_jmp(c, fi_loop);
    x_set_label(c, fi_prefix);
    x_loc_load(c, X_RAX, 4);
    x_loc_load(c, X_RDX, 2);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t fi_yes = x_new_label(c);
    x_jcc(c, XCC_E, fi_yes);
    /* Root cwd ends in a backslash; then prefix is enough. */
    x_mov_rr(c, X_RCX, X_RDX);
    x_alu_ri(c, 5, X_RCX, 1);
    x_loc_load(c, X_RAX, 1);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 92);
    x_jcc(c, XCC_E, fi_yes);
    x_loc_load(c, X_RAX, 3);
    x_loc_load(c, X_RCX, 2);
    x_load_word(c, X_R8, X_RAX, X_RCX);
    x_alu_ri(c, 7, X_R8, 92);
    x_jcc(c, XCC_NE, fi_no);
    x_set_label(c, fi_yes);
    x_loc_load(c, X_RCX, 3);
    x_call(c, heap[HEAP_FREE]);
    x_mov_ri(c, X_RAX, 1);
    x_io_epilogue(c);
    x_set_label(c, fi_no);
    x_loc_load(c, X_RCX, 3);
    x_call(c, heap[HEAP_FREE]);
    x_mov_ri(c, X_RAX, 0);
    x_io_epilogue(c);

    /* cwd_final() -> rax wide buffer, rdx units, or rax 0.
       Caller frees the buffer. */
    x_set_label(c, lbl_cwd_final);
    x_io_prologue(c, 192);
    /* locals: 0 buf1, 1 buf2, 2 handle, 3 len */
    x_mov_ri(c, X_RCX, 65536);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 0);
    x_mov_ri(c, X_RCX, 32768);
    x_mov_rr(c, X_RDX, X_RAX);
    x_call_iat(c, XIMP_GET_CURRENT_DIR);
    size_t cw_fail = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, cw_fail);
    x_mov_ri(c, X_RCX, 32768);
    x_alu_rr(c, 0x39, X_RAX, X_RCX);
    x_jcc(c, XCC_AE, cw_fail);
    x_loc_load(c, X_RCX, 0);
    x_mov_ri(c, X_RDX, 0x80);
    x_mov_ri(c, X_R8, 7);
    x_mov_ri(c, X_R9, 0);
    x_mov_ri(c, X_RAX, 3);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_mov_ri(c, X_RAX, 0x02000000);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 48);
    x_call_iat(c, XIMP_CREATE_FILE_W);
    x_loc_store(c, X_RAX, 2);
    x_alu_ri(c, 7, X_RAX, -1);
    x_jcc(c, XCC_E, cw_fail);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, cw_fail);
    x_mov_ri(c, X_RCX, 65536);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 1);
    x_loc_load(c, X_RCX, 2);
    x_mov_rr(c, X_RDX, X_RAX);
    x_mov_ri(c, X_R8, 32768);
    x_mov_ri(c, X_R9, 0);
    x_call_iat(c, XIMP_GET_FINAL_PATH);
    x_loc_store(c, X_RAX, 3);
    x_loc_load(c, X_RCX, 2);
    x_call_iat(c, XIMP_CLOSE_HANDLE);
    x_loc_load(c, X_RAX, 3);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t cw_fail2 = x_new_label(c);
    x_jcc(c, XCC_E, cw_fail2);
    x_mov_ri(c, X_RCX, 32768);
    x_alu_rr(c, 0x39, X_RAX, X_RCX);
    x_jcc(c, XCC_AE, cw_fail2);
    x_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_io_epilogue(c);
    x_set_label(c, cw_fail2);
    x_loc_load(c, X_RCX, 1);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, cw_fail);
    x_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_mov_ri(c, X_RAX, 0);
    x_mov_ri(c, X_RDX, 0);
    x_io_epilogue(c);

    /* file_open(rcx path string, rdx mode) -> rax file, rdx ok.
       Consumes the path string. Confined as described above. */
    x_set_label(c, io[IO_FILE_OPEN]);
    x_io_prologue(c, 384);
    /* locals: 0 path, 1 mode, 2 file, 3 ok, 4 wide, 5 units,
       6 parent_units, 7 cwd, 8 cwd_len, 9 parent_buf,
       10 handle, 11 access, 12 disposition */
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_zero(c, 3);
    x_loc_zero(c, 4);
    x_loc_zero(c, 7);
    x_loc_zero(c, 9);
    x_mov_ri(c, X_RCX, 8256);
    x_call(c, heap[HEAP_ALLOC_SOFT]);
    x_loc_store(c, X_RAX, 2);
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_ri(c, X_RDX, 8256);
    x_call(c, heap[HEAP_MEMSET0]);
    x_loc_load(c, X_RAX, 2);
    x_mov_ri(c, X_RCX, (uint64_t)-1);
    x_store_mem(c, X_RCX, X_RAX, 0);
    x_loc_load(c, X_RCX, 1);
    x_store_mem(c, X_RCX, X_RAX, 8);
    x_mov_ri(c, X_RCX, T_FILE);
    x_store_mem(c, X_RCX, X_RAX, 24);
    x_mov_ri(c, X_RCX, (uint64_t)-1);
    x_store_mem(c, X_RCX, X_RAX, 32);
    x_lea_mem(c, X_RCX, X_RAX, 64);
    x_store_mem(c, X_RCX, X_RAX, 40);
    size_t fo_cleanup = x_new_label(c);
    x_loc_load(c, X_RAX, 1);
    x_alu_ri(c, 7, X_RAX, 2);
    x_jcc(c, XCC_A, fo_cleanup);
    x_loc_load(c, X_RCX, 0);
    x_call(c, lbl_conv);
    x_loc_store(c, X_RAX, 4);
    x_loc_store(c, X_RDX, 5);
    x_alu_rr(c, 0x85, X_R8, X_R8);
    x_jcc(c, XCC_E, fo_cleanup);
    x_mov_rr(c, X_RCX, X_RAX);
    x_call(c, lbl_validate);
    x_loc_store(c, X_RDX, 6);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_cleanup);
    x_call(c, lbl_cwd_final);
    x_loc_store(c, X_RAX, 7);
    x_loc_store(c, X_RDX, 8);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_cleanup);
    /* Parent directory path: parent units, or "." */
    x_loc_load(c, X_RAX, 6);
    x_alu_ri(c, 0, X_RAX, 2);
    x_shl_imm(c, X_RAX, 1);
    x_mov_rr(c, X_RCX, X_RAX);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    x_loc_store(c, X_RAX, 9);
    x_loc_load(c, X_RDX, 6);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    size_t fo_parent_copy = x_new_label(c);
    x_jcc(c, XCC_NE, fo_parent_copy);
    x_mov_ri(c, X_RCX, 46);
    x_mov_ri(c, X_RDX, 0);
    x_store_word(c, X_RCX, X_RAX, X_RDX);
    x_mov_ri(c, X_RCX, 0);
    x_mov_ri(c, X_RDX, 1);
    x_store_word(c, X_RCX, X_RAX, X_RDX);
    size_t fo_parent_open = x_new_label(c);
    x_jmp(c, fo_parent_open);
    x_set_label(c, fo_parent_copy);
    x_mov_rr(c, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 4);
    x_loc_load(c, X_R8, 6);
    x_shl_imm(c, X_R8, 1);
    x_call(c, heap[HEAP_MEMCPY]);
    x_loc_load(c, X_RAX, 9);
    x_loc_load(c, X_RDX, 6);
    x_mov_ri(c, X_RCX, 0);
    x_store_word(c, X_RCX, X_RAX, X_RDX);
    x_set_label(c, fo_parent_open);
    x_loc_load(c, X_RCX, 9);
    x_mov_ri(c, X_RDX, 0x80);
    x_mov_ri(c, X_R8, 7);
    x_mov_ri(c, X_R9, 0);
    x_mov_ri(c, X_RAX, 3);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_mov_ri(c, X_RAX, 0x02200000);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 48);
    x_call_iat(c, XIMP_CREATE_FILE_W);
    x_loc_store(c, X_RAX, 10);
    x_alu_ri(c, 7, X_RAX, -1);
    x_jcc(c, XCC_E, fo_cleanup);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_cleanup);
    x_mov_rr(c, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 7);
    x_loc_load(c, X_R8, 8);
    x_call(c, lbl_final_inside);
    x_loc_store(c, X_RAX, 11);
    x_loc_load(c, X_RCX, 10);
    x_call_iat(c, XIMP_CLOSE_HANDLE);
    x_loc_load(c, X_RAX, 11);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_cleanup);
    /* Existing final component must resolve inside too, before
       a truncating open can touch it. */
    x_loc_load(c, X_RCX, 4);
    x_mov_ri(c, X_RDX, 0x80);
    x_mov_ri(c, X_R8, 7);
    x_mov_ri(c, X_R9, 0);
    x_mov_ri(c, X_RAX, 3);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_mov_ri(c, X_RAX, 0x02200000);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 48);
    x_call_iat(c, XIMP_CREATE_FILE_W);
    x_loc_store(c, X_RAX, 10);
    x_alu_ri(c, 7, X_RAX, -1);
    size_t fo_real = x_new_label(c);
    x_jcc(c, XCC_E, fo_real);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_real);
    x_mov_rr(c, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 7);
    x_loc_load(c, X_R8, 8);
    x_call(c, lbl_final_inside);
    x_loc_store(c, X_RAX, 11);
    x_loc_load(c, X_RCX, 10);
    x_call_iat(c, XIMP_CLOSE_HANDLE);
    x_loc_load(c, X_RAX, 11);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_cleanup);
    x_set_label(c, fo_real);
    x_loc_load(c, X_RAX, 1);
    x_mov_ri(c, X_RCX, 0x80000000ULL);
    x_mov_ri(c, X_RDX, 3);
    size_t fo_args = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_args);
    x_mov_ri(c, X_RCX, 0x40000000ULL);
    x_mov_ri(c, X_RDX, 2);
    x_alu_ri(c, 7, X_RAX, 1);
    x_jcc(c, XCC_E, fo_args);
    x_mov_ri(c, X_RCX, 4);
    x_mov_ri(c, X_RDX, 4);
    x_set_label(c, fo_args);
    x_loc_store(c, X_RCX, 11);
    x_loc_store(c, X_RDX, 12);
    x_loc_load(c, X_RCX, 4);
    x_loc_load(c, X_RDX, 11);
    x_mov_ri(c, X_R8, 3);
    x_mov_ri(c, X_R9, 0);
    x_loc_load(c, X_RAX, 12);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_mov_ri(c, X_RAX, 0x80);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 48);
    x_call_iat(c, XIMP_CREATE_FILE_W);
    x_loc_store(c, X_RAX, 10);
    x_alu_ri(c, 7, X_RAX, -1);
    x_jcc(c, XCC_E, fo_cleanup);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fo_cleanup);
    x_loc_load(c, X_RCX, 2);
    x_store_mem(c, X_RAX, X_RCX, 0);
    x_store_mem(c, X_RAX, X_RCX, 32);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 3);
    x_set_label(c, fo_cleanup);
    x_loc_load(c, X_RCX, 4);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t fo_no_wide = x_new_label(c);
    x_jcc(c, XCC_E, fo_no_wide);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, fo_no_wide);
    x_loc_load(c, X_RCX, 9);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t fo_no_parent = x_new_label(c);
    x_jcc(c, XCC_E, fo_no_parent);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, fo_no_parent);
    x_loc_load(c, X_RCX, 7);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t fo_no_cwd = x_new_label(c);
    x_jcc(c, XCC_E, fo_no_cwd);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, fo_no_cwd);
    x_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 3);
    x_io_epilogue(c);

    /* file_read(rcx file) -> string, ok. Borrowed file. */
    x_set_label(c, io[IO_FILE_READ]);
    x_load_mem(c, X_RAX, X_RCX, 0);
    x_alu_ri(c, 7, X_RAX, -1);
    size_t fr_ok = x_new_label(c);
    x_jcc(c, XCC_NE, fr_ok);
    x_io_prologue(c, 128);
    x_lea_mem(c, X_RCX, X_RSP, 64);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_mov_ri(c, X_R9, 0);
    x_call(c, io[IO_STR_FROM]);
    x_mov_ri(c, X_RDX, 0);
    x_io_epilogue(c);
    x_set_label(c, fr_ok);
    x_lea_mem(c, X_RCX, X_RCX, 32);
    x_mov_ri(c, X_RDX, 0);
    x_jmp(c, io[IO_READ_READER]);

    /* file_write(rcx file, rdx string) -> ok. Borrows both. */
    x_set_label(c, io[IO_FILE_WRITE]);
    x_io_prologue(c, 192);
    /* locals: 0 file, 1 str, 2 offset, 3 nwritten */
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_zero(c, 2);
    x_load_mem(c, X_RAX, X_RCX, 0);
    x_alu_ri(c, 7, X_RAX, -1);
    size_t fw_loop = x_new_label(c);
    size_t fw_false = x_new_label(c);
    x_jcc(c, XCC_E, fw_false);
    x_set_label(c, fw_loop);
    x_loc_load(c, X_RAX, 1);
    x_load_mem(c, X_RDX, X_RAX, 0);
    x_loc_load(c, X_RCX, 2);
    x_alu_rr(c, 0x39, X_RCX, X_RDX);
    size_t fw_true = x_new_label(c);
    x_jcc(c, XCC_AE, fw_true);
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, 0);
    x_loc_load(c, X_RAX, 1);
    x_lea_mem(c, X_RDX, X_RAX, 32);
    x_loc_load(c, X_R8, 2);
    x_alu_rr(c, 0x01, X_RDX, X_R8);
    x_load_mem(c, X_R8, X_RAX, 0);
    x_loc_load(c, X_R9, 2);
    x_alu_rr(c, 0x29, X_R8, X_R9);
    x_lea_mem(c, X_R9, X_RSP, 64 + 3 * 8);
    x_loc_zero(c, 3);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_call_iat(c, XIMP_WRITE_FILE);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fw_false);
    x_loc_load(c, X_RAX, 3);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, fw_false);
    x_loc_load(c, X_RCX, 2);
    x_alu_rr(c, 0x01, X_RCX, X_RAX);
    x_loc_store(c, X_RCX, 2);
    x_jmp(c, fw_loop);
    x_set_label(c, fw_true);
    x_mov_ri(c, X_RAX, 1);
    x_io_epilogue(c);
    x_set_label(c, fw_false);
    x_mov_ri(c, X_RAX, 0);
    x_io_epilogue(c);

    /* file_close(rcx file) -> ok. Consumes the linear file. */
    x_set_label(c, io[IO_FILE_CLOSE]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 1);
    x_load_mem(c, X_RCX, X_RCX, 0);
    x_alu_ri(c, 7, X_RCX, -1);
    size_t fc_free = x_new_label(c);
    x_jcc(c, XCC_E, fc_free);
    x_call_iat(c, XIMP_CLOSE_HANDLE);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t fc_ok = x_new_label(c);
    x_jcc(c, XCC_NE, fc_ok);
    x_loc_zero(c, 1);
    x_set_label(c, fc_ok);
    x_set_label(c, fc_free);
    x_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_loc_load(c, X_RAX, 1);
    x_io_epilogue(c);

    /* drop_file(rcx file): close if open, then free. */
    x_set_label(c, io[IO_DROP_FILE]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_load_mem(c, X_RCX, X_RCX, 0);
    x_alu_ri(c, 7, X_RCX, -1);
    size_t df_free = x_new_label(c);
    x_jcc(c, XCC_E, df_free);
    x_call_iat(c, XIMP_CLOSE_HANDLE);
    x_set_label(c, df_free);
    x_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_io_epilogue(c);

    /* clock() -> monotonic milliseconds since system start. */
    x_set_label(c, io[IO_CLOCK]);
    x_io_prologue(c, 64);
    x_call_iat(c, XIMP_GET_TICK_COUNT64);
    x_io_epilogue(c);

    /* random(rcx bound) -> value in [0, bound). Seeded from the
       operating system on every call through BCryptGenRandom.
       The interpreter is deterministic by design; native values
       differ run to run. Documented, never silent. */
    x_set_label(c, io[IO_RANDOM]);
    x_alu_ri(c, 7, X_RCX, 0);
    x_jcc(c, XCC_LE, trap_stub[TRAP_RANDOM_BOUND]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_mov_ri(c, X_RCX, 0);
    x_lea_mem(c, X_RDX, X_RSP, 64 + 8);
    x_mov_ri(c, X_R8, 8);
    x_mov_ri(c, X_R9, 2);
    x_call_iat(c, XIMP_BCRYPT_GEN_RANDOM);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t rnd_value = x_new_label(c);
    x_jcc(c, XCC_E, rnd_value);
    x_byte(c, 0x0F); x_byte(c, 0x31);     /* rdtsc */
    x_shl_imm(c, X_RDX, 32);
    x_alu_rr(c, 0x09, X_RAX, X_RDX);
    x_alu_rr(c, 0x31, X_RAX, X_R14);
    x_alu_rr(c, 0x31, X_RAX, X_RSP);
    x_mov_ri(c, X_RCX, 0x9E3779B97F4A7C15ULL);
    x_imul_rr(c, X_RAX, X_RCX);
    x_mov_rr(c, X_RCX, X_RAX);
    x_shl_imm(c, X_RCX, 13);
    x_alu_rr(c, 0x31, X_RAX, X_RCX);
    x_mov_rr(c, X_RCX, X_RAX);
    x_shr_imm(c, X_RCX, 7);
    x_alu_rr(c, 0x31, X_RAX, X_RCX);
    x_mov_rr(c, X_RCX, X_RAX);
    x_shl_imm(c, X_RCX, 17);
    x_alu_rr(c, 0x31, X_RAX, X_RCX);
    size_t rnd_mod = x_new_label(c);
    x_jmp(c, rnd_mod);
    x_set_label(c, rnd_value);
    x_loc_load(c, X_RAX, 1);
    x_set_label(c, rnd_mod);
    x_loc_load(c, X_RCX, 0);
    x_byte(c, 0x31); x_byte(c, 0xD2);     /* xor edx, edx */
    x_rex(c, 1, 0, 0, 0); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 6, X_RCX));      /* div rcx */
    x_mov_rr(c, X_RAX, X_RDX);
    x_io_epilogue(c);
}

/* Native graphics runtime for Windows, same framebuffer layout
   and clipping rules as the ARM64 helper and the interpreter.
   Saving goes through the confined file open, so native saves
   stay inside the current directory subtree. No window yet,
   and no new imports: WriteFile is already a base import. */
static void x_gfx_clamp(X64Code *c, int reg) {
    size_t ok_lo = x_new_label(c);
    size_t ok_hi = x_new_label(c);
    x_alu_ri(c, 7, reg, GFX_COORD_MIN);
    x_jcc(c, XCC_GE, ok_lo);
    x_mov_ri(c, reg, (uint64_t)GFX_COORD_MIN);
    x_set_label(c, ok_lo);
    x_alu_ri(c, 7, reg, GFX_COORD_MAX);
    x_jcc(c, XCC_LE, ok_hi);
    x_mov_ri(c, reg, GFX_COORD_MAX);
    x_set_label(c, ok_hi);
}
static void x_gfx_neg(X64Code *c, int reg) {
    x_rex(c, 1, 0, 0, reg >= 8);
    x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 3, reg));
}
static void x_load_byte_disp(X64Code *c, int reg, int base,
                             int32_t disp) {
    if (reg >= 8 || base >= 8) x_rex(c, 0, reg >= 8, 0, base >= 8);
    x_byte(c, 0x0F);
    x_byte(c, 0xB6);
    int mod = disp >= -128 && disp <= 127 ? 1 : 2;
    if ((base & 7) == 4) {
        x_byte(c, x_modrm(mod, reg, 4));
        x_byte(c, 0x24);
    } else {
        x_byte(c, x_modrm(mod, reg, base));
    }
    if (mod == 1) x_byte(c, (uint8_t)disp);
    else x_u32(c, (uint32_t)disp);
}

static void x_emit_gfx(X64Code *c, const size_t *heap,
                       const size_t *io, size_t *gfx) {
    /* new(rcx width, rdx height) -> rax framebuffer, rdx ok */
    x_set_label(c, gfx[GFX_NEW]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_zero(c, 2);                     /* ok */
    size_t new_dummy = x_new_label(c);
    size_t new_alloc = x_new_label(c);
    x_alu_ri(c, 7, X_RCX, 1);
    x_jcc(c, XCC_L, new_dummy);
    x_alu_ri(c, 7, X_RDX, 1);
    x_jcc(c, XCC_L, new_dummy);
    x_alu_ri(c, 7, X_RCX, MAX_FRAMEBUFFER_DIM);
    x_jcc(c, XCC_G, new_dummy);
    x_alu_ri(c, 7, X_RDX, MAX_FRAMEBUFFER_DIM);
    x_jcc(c, XCC_G, new_dummy);
    x_mov_rr(c, X_RAX, X_RCX);
    x_imul_rr(c, X_RAX, X_RDX);
    x_alu_ri(c, 7, X_RAX, MAX_FRAMEBUFFER_PIXELS);
    x_jcc(c, XCC_G, new_dummy);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 2);
    x_jmp(c, new_alloc);
    x_set_label(c, new_dummy);
    x_loc_zero(c, 0);
    x_loc_zero(c, 1);
    x_set_label(c, new_alloc);
    x_loc_load(c, X_RAX, 0);
    x_loc_load(c, X_RDX, 1);
    x_imul_rr(c, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 3);             /* pixels */
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_ri(c, X_RAX, 3);
    x_imul_rr(c, X_RCX, X_RAX);
    x_alu_ri(c, 0, X_RCX, 32);
    x_loc_store(c, X_RCX, 4);             /* size */
    x_call(c, heap[HEAP_ALLOC]);
    x_loc_store(c, X_RAX, 5);
    x_mov_rr(c, X_RCX, X_RAX);
    x_loc_load(c, X_RDX, 4);
    x_call(c, heap[HEAP_MEMSET0]);
    x_loc_load(c, X_RAX, 5);
    x_loc_load(c, X_RDX, 3);
    x_store_mem(c, X_RDX, X_RAX, 0);
    x_loc_load(c, X_RDX, 0);
    x_store_mem(c, X_RDX, X_RAX, 8);
    x_loc_load(c, X_RDX, 1);
    x_store_mem(c, X_RDX, X_RAX, 16);
    x_mov_ri(c, X_RDX, T_FRAMEBUFFER);
    x_store_mem(c, X_RDX, X_RAX, 24);
    x_loc_load(c, X_RDX, 2);
    x_io_epilogue(c);

    /* put(rcx fb, rdx x, r8 y, r9 color): clipped */
    x_set_label(c, gfx[GFX_PUT]);
    size_t put_done = x_new_label(c);
    x_alu_ri(c, 7, X_RDX, 0);
    x_jcc(c, XCC_L, put_done);
    x_alu_ri(c, 7, X_R8, 0);
    x_jcc(c, XCC_L, put_done);
    x_load_mem(c, X_R10, X_RCX, 8);
    x_alu_rr(c, 0x39, X_RDX, X_R10);
    x_jcc(c, XCC_GE, put_done);
    x_load_mem(c, X_R11, X_RCX, 16);
    x_alu_rr(c, 0x39, X_R8, X_R11);
    x_jcc(c, XCC_GE, put_done);
    x_mov_rr(c, X_RAX, X_R8);
    x_imul_rr(c, X_RAX, X_R10);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_mov_ri(c, X_R10, 3);
    x_imul_rr(c, X_RAX, X_R10);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RCX);      /* pixel pointer */
    x_mov_rr(c, X_R10, X_R9);
    x_shr_imm(c, X_R10, 16);
    x_store_byte_imm(c, X_RAX, 0, X_R10);
    x_mov_rr(c, X_R10, X_R9);
    x_shr_imm(c, X_R10, 8);
    x_store_byte_imm(c, X_RAX, 1, X_R10);
    x_store_byte_imm(c, X_RAX, 2, X_R9);
    x_set_label(c, put_done);
    x_ret(c);

    /* clear(rcx fb, rdx color) */
    x_set_label(c, gfx[GFX_CLEAR]);
    x_load_mem(c, X_R8, X_RCX, 0);
    x_lea_mem(c, X_R9, X_RCX, 32);
    x_mov_ri(c, X_R10, 0);
    size_t clear_loop = x_new_label(c);
    size_t clear_done = x_new_label(c);
    x_set_label(c, clear_loop);
    x_alu_rr(c, 0x39, X_R10, X_R8);
    x_jcc(c, XCC_AE, clear_done);
    x_mov_rr(c, X_RAX, X_RDX);
    x_shr_imm(c, X_RAX, 16);
    x_store_byte_imm(c, X_R9, 0, X_RAX);
    x_mov_rr(c, X_RAX, X_RDX);
    x_shr_imm(c, X_RAX, 8);
    x_store_byte_imm(c, X_R9, 1, X_RAX);
    x_store_byte_imm(c, X_R9, 2, X_RDX);
    x_alu_ri(c, 0, X_R9, 3);
    x_alu_ri(c, 0, X_R10, 1);
    x_jmp(c, clear_loop);
    x_set_label(c, clear_done);
    x_ret(c);

    /* rect(rcx fb, rdx x, r8 y, r9 w, r10 h, r11 color) */
    x_set_label(c, gfx[GFX_RECT]);
    x_io_prologue(c, 192);
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_store(c, X_R8, 2);
    x_loc_store(c, X_R9, 3);
    x_loc_store(c, X_R10, 4);
    x_loc_store(c, X_R11, 5);
    size_t rect_done = x_new_label(c);
    x_alu_ri(c, 7, X_R9, 0);
    x_jcc(c, XCC_LE, rect_done);
    x_alu_ri(c, 7, X_R10, 0);
    x_jcc(c, XCC_LE, rect_done);
    x_loc_load(c, X_RAX, 1);
    x_gfx_clamp(c, X_RAX);
    x_loc_store(c, X_RAX, 1);
    x_loc_load(c, X_RAX, 2);
    x_gfx_clamp(c, X_RAX);
    x_loc_store(c, X_RAX, 2);
    x_loc_load(c, X_RAX, 3);
    x_alu_ri(c, 7, X_RAX, 24576);
    size_t rect_w_ok = x_new_label(c);
    x_jcc(c, XCC_LE, rect_w_ok);
    x_mov_ri(c, X_RAX, 24576);
    x_loc_store(c, X_RAX, 3);
    x_set_label(c, rect_w_ok);
    x_loc_load(c, X_RAX, 4);
    x_alu_ri(c, 7, X_RAX, 24576);
    size_t rect_h_ok = x_new_label(c);
    x_jcc(c, XCC_LE, rect_h_ok);
    x_mov_ri(c, X_RAX, 24576);
    x_loc_store(c, X_RAX, 4);
    x_set_label(c, rect_h_ok);
    /* x0 6, y0 7, x1 8, y1 9, yy 10, xx 11 */
    x_loc_load(c, X_RAX, 1);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t rect_x0 = x_new_label(c);
    x_jcc(c, XCC_GE, rect_x0);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, rect_x0);
    x_loc_store(c, X_RAX, 6);
    x_loc_load(c, X_RAX, 2);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t rect_y0 = x_new_label(c);
    x_jcc(c, XCC_GE, rect_y0);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, rect_y0);
    x_loc_store(c, X_RAX, 7);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_load(c, X_RCX, 0);
    x_load_mem(c, X_RDX, X_RCX, 8);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t rect_x1 = x_new_label(c);
    x_jcc(c, XCC_LE, rect_x1);
    x_mov_rr(c, X_RAX, X_RDX);
    x_set_label(c, rect_x1);
    x_loc_store(c, X_RAX, 8);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_load(c, X_RCX, 0);
    x_load_mem(c, X_RDX, X_RCX, 16);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t rect_y1 = x_new_label(c);
    x_jcc(c, XCC_LE, rect_y1);
    x_mov_rr(c, X_RAX, X_RDX);
    x_set_label(c, rect_y1);
    x_loc_store(c, X_RAX, 9);
    x_loc_load(c, X_RAX, 7);
    x_loc_store(c, X_RAX, 10);
    size_t rect_y_loop = x_new_label(c);
    size_t rect_x_loop = x_new_label(c);
    x_set_label(c, rect_y_loop);
    x_loc_load(c, X_RAX, 10);
    x_loc_load(c, X_RDX, 9);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_GE, rect_done);
    x_loc_load(c, X_RAX, 6);
    x_loc_store(c, X_RAX, 11);
    x_set_label(c, rect_x_loop);
    x_loc_load(c, X_RAX, 11);
    x_loc_load(c, X_RDX, 8);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t rect_x_done = x_new_label(c);
    x_jcc(c, XCC_GE, rect_x_done);
    x_loc_load(c, X_RCX, 0);
    x_loc_load(c, X_RDX, 11);
    x_loc_load(c, X_R8, 10);
    x_loc_load(c, X_R9, 5);
    x_call(c, gfx[GFX_PUT]);
    x_loc_load(c, X_RAX, 11);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 11);
    x_jmp(c, rect_x_loop);
    x_set_label(c, rect_x_done);
    x_loc_load(c, X_RAX, 10);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 10);
    x_jmp(c, rect_y_loop);
    x_set_label(c, rect_done);
    x_io_epilogue(c);

    /* line(rcx fb, rdx x0, r8 y0, r9 x1, r10 y1, r11 color) */
    x_set_label(c, gfx[GFX_LINE]);
    x_io_prologue(c, 192);
    x_loc_store(c, X_RCX, 0);
    x_gfx_clamp(c, X_RDX);
    x_loc_store(c, X_RDX, 1);
    x_gfx_clamp(c, X_R8);
    x_loc_store(c, X_R8, 2);
    x_gfx_clamp(c, X_R9);
    x_loc_store(c, X_R9, 3);
    x_gfx_clamp(c, X_R10);
    x_loc_store(c, X_R10, 4);
    x_loc_store(c, X_R11, 5);
    /* dx 6, sx 7, dy 8, sy 9, err 10, e2 11 */
    x_loc_load(c, X_RAX, 3);
    x_loc_load(c, X_RDX, 1);
    x_alu_rr(c, 0x29, X_RAX, X_RDX);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t line_dx = x_new_label(c);
    x_jcc(c, XCC_GE, line_dx);
    x_gfx_neg(c, X_RAX);
    x_set_label(c, line_dx);
    x_loc_store(c, X_RAX, 6);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_mov_ri(c, X_RAX, 1);
    size_t line_sx = x_new_label(c);
    x_jcc(c, XCC_L, line_sx);
    x_mov_ri(c, X_RAX, (uint64_t)-1);
    x_set_label(c, line_sx);
    x_loc_store(c, X_RAX, 7);
    x_loc_load(c, X_RAX, 4);
    x_loc_load(c, X_RDX, 2);
    x_alu_rr(c, 0x29, X_RAX, X_RDX);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t line_dy = x_new_label(c);
    x_jcc(c, XCC_GE, line_dy);
    x_gfx_neg(c, X_RAX);
    x_set_label(c, line_dy);
    x_gfx_neg(c, X_RAX);
    x_loc_store(c, X_RAX, 8);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_mov_ri(c, X_RAX, 1);
    size_t line_sy = x_new_label(c);
    x_jcc(c, XCC_L, line_sy);
    x_mov_ri(c, X_RAX, (uint64_t)-1);
    x_set_label(c, line_sy);
    x_loc_store(c, X_RAX, 9);
    x_loc_load(c, X_RAX, 6);
    x_loc_load(c, X_RDX, 8);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 10);
    size_t line_loop = x_new_label(c);
    size_t line_done = x_new_label(c);
    x_set_label(c, line_loop);
    x_loc_load(c, X_RCX, 0);
    x_loc_load(c, X_RDX, 1);
    x_loc_load(c, X_R8, 2);
    x_loc_load(c, X_R9, 5);
    x_call(c, gfx[GFX_PUT]);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t line_step = x_new_label(c);
    x_jcc(c, XCC_NE, line_step);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_E, line_done);
    x_set_label(c, line_step);
    x_loc_load(c, X_RAX, 10);
    x_shl_imm(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 11);
    x_loc_load(c, X_RDX, 8);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t line_no_x = x_new_label(c);
    x_jcc(c, XCC_L, line_no_x);
    x_loc_load(c, X_RAX, 10);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 10);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 7);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 1);
    x_set_label(c, line_no_x);
    x_loc_load(c, X_RAX, 11);
    x_loc_load(c, X_RDX, 6);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_G, line_loop);
    x_loc_load(c, X_RAX, 10);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 10);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 9);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 2);
    x_jmp(c, line_loop);
    x_set_label(c, line_done);
    x_io_epilogue(c);

    /* disc(rcx fb, rdx cx, r8 cy, r9 r, r10 color) */
    x_set_label(c, gfx[GFX_DISC]);
    x_io_prologue(c, 192);
    x_loc_store(c, X_RCX, 0);
    x_gfx_clamp(c, X_RDX);
    x_loc_store(c, X_RDX, 1);
    x_gfx_clamp(c, X_R8);
    x_loc_store(c, X_R8, 2);
    x_loc_store(c, X_R9, 3);
    x_loc_store(c, X_R10, 4);
    size_t disc_done = x_new_label(c);
    x_alu_ri(c, 7, X_R9, 0);
    x_jcc(c, XCC_L, disc_done);
    x_alu_ri(c, 7, X_R9, 8192);
    size_t disc_r_ok = x_new_label(c);
    x_jcc(c, XCC_LE, disc_r_ok);
    x_mov_ri(c, X_RAX, 8192);
    x_loc_store(c, X_RAX, 3);
    x_set_label(c, disc_r_ok);
    /* x0 5, y0 6, x1 7, y1 8, yy 9, xx 10 */
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x29, X_RAX, X_RDX);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t disc_x0 = x_new_label(c);
    x_jcc(c, XCC_GE, disc_x0);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, disc_x0);
    x_loc_store(c, X_RAX, 5);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x29, X_RAX, X_RDX);
    x_alu_ri(c, 7, X_RAX, 0);
    size_t disc_y0 = x_new_label(c);
    x_jcc(c, XCC_GE, disc_y0);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, disc_y0);
    x_loc_store(c, X_RAX, 6);
    x_loc_load(c, X_RAX, 1);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_load(c, X_RCX, 0);
    x_load_mem(c, X_RDX, X_RCX, 8);
    x_alu_ri(c, 5, X_RDX, 1);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t disc_x1 = x_new_label(c);
    x_jcc(c, XCC_LE, disc_x1);
    x_mov_rr(c, X_RAX, X_RDX);
    x_set_label(c, disc_x1);
    x_loc_store(c, X_RAX, 7);
    x_loc_load(c, X_RAX, 2);
    x_loc_load(c, X_RDX, 3);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_loc_load(c, X_RCX, 0);
    x_load_mem(c, X_RDX, X_RCX, 16);
    x_alu_ri(c, 5, X_RDX, 1);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t disc_y1 = x_new_label(c);
    x_jcc(c, XCC_LE, disc_y1);
    x_mov_rr(c, X_RAX, X_RDX);
    x_set_label(c, disc_y1);
    x_loc_store(c, X_RAX, 8);
    x_loc_load(c, X_RAX, 6);
    x_loc_store(c, X_RAX, 9);
    size_t disc_y_loop = x_new_label(c);
    size_t disc_x_loop = x_new_label(c);
    x_set_label(c, disc_y_loop);
    x_loc_load(c, X_RAX, 9);
    x_loc_load(c, X_RDX, 8);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_G, disc_done);
    x_loc_load(c, X_RAX, 5);
    x_loc_store(c, X_RAX, 10);
    x_set_label(c, disc_x_loop);
    x_loc_load(c, X_RAX, 10);
    x_loc_load(c, X_RDX, 7);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t disc_x_done = x_new_label(c);
    x_jcc(c, XCC_G, disc_x_done);
    x_loc_load(c, X_RDX, 1);
    x_alu_rr(c, 0x29, X_RAX, X_RDX);
    x_imul_rr(c, X_RAX, X_RAX);
    x_loc_load(c, X_R8, 9);
    x_loc_load(c, X_RDX, 2);
    x_alu_rr(c, 0x29, X_R8, X_RDX);
    x_imul_rr(c, X_R8, X_R8);
    x_alu_rr(c, 0x01, X_RAX, X_R8);
    x_loc_load(c, X_RDX, 3);
    x_imul_rr(c, X_RDX, X_RDX);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t disc_next = x_new_label(c);
    x_jcc(c, XCC_G, disc_next);
    x_loc_load(c, X_RCX, 0);
    x_loc_load(c, X_RDX, 10);
    x_loc_load(c, X_R8, 9);
    x_loc_load(c, X_R9, 4);
    x_call(c, gfx[GFX_PUT]);
    x_set_label(c, disc_next);
    x_loc_load(c, X_RAX, 10);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 10);
    x_jmp(c, disc_x_loop);
    x_set_label(c, disc_x_done);
    x_loc_load(c, X_RAX, 9);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 9);
    x_jmp(c, disc_y_loop);
    x_set_label(c, disc_done);
    x_io_epilogue(c);

    /* get(rcx fb, rdx x, r8 y) -> color or -1 */
    x_set_label(c, gfx[GFX_GET]);
    size_t get_out = x_new_label(c);
    x_alu_ri(c, 7, X_RDX, 0);
    x_jcc(c, XCC_L, get_out);
    x_alu_ri(c, 7, X_R8, 0);
    x_jcc(c, XCC_L, get_out);
    x_load_mem(c, X_R10, X_RCX, 8);
    x_alu_rr(c, 0x39, X_RDX, X_R10);
    x_jcc(c, XCC_GE, get_out);
    x_load_mem(c, X_R11, X_RCX, 16);
    x_alu_rr(c, 0x39, X_R8, X_R11);
    x_jcc(c, XCC_GE, get_out);
    x_mov_rr(c, X_RAX, X_R8);
    x_imul_rr(c, X_RAX, X_R10);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_mov_ri(c, X_R10, 3);
    x_imul_rr(c, X_RAX, X_R10);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RCX);
    x_load_byte_disp(c, X_R10, X_RAX, 0);
    x_shl_imm(c, X_R10, 16);
    x_load_byte_disp(c, X_R11, X_RAX, 1);
    x_shl_imm(c, X_R11, 8);
    x_alu_rr(c, 0x09, X_R10, X_R11);
    x_load_byte_disp(c, X_R11, X_RAX, 2);
    x_alu_rr(c, 0x09, X_R10, X_R11);
    x_mov_rr(c, X_RAX, X_R10);
    x_ret(c);
    x_set_label(c, get_out);
    x_mov_ri(c, X_RAX, (uint64_t)-1);
    x_ret(c);

    /* blit(rcx dst, rdx src, r8 dx, r9 dy): borrow source */
    x_set_label(c, gfx[GFX_BLIT]);
    x_io_prologue(c, 128);
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_gfx_clamp(c, X_R8);
    x_loc_store(c, X_R8, 2);
    x_gfx_clamp(c, X_R9);
    x_loc_store(c, X_R9, 3);
    x_loc_zero(c, 4);                     /* yy */
    size_t blit_y = x_new_label(c);
    size_t blit_x = x_new_label(c);
    size_t blit_done = x_new_label(c);
    x_set_label(c, blit_y);
    x_loc_load(c, X_RAX, 4);
    x_loc_load(c, X_RCX, 1);
    x_load_mem(c, X_RDX, X_RCX, 16);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_GE, blit_done);
    x_loc_zero(c, 5);                     /* xx */
    x_set_label(c, blit_x);
    x_loc_load(c, X_RAX, 5);
    x_loc_load(c, X_RCX, 1);
    x_load_mem(c, X_RDX, X_RCX, 8);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    size_t blit_x_done = x_new_label(c);
    x_jcc(c, XCC_GE, blit_x_done);
    x_loc_load(c, X_RAX, 4);
    x_imul_rr(c, X_RAX, X_RDX);
    x_loc_load(c, X_RDX, 5);
    x_alu_rr(c, 0x01, X_RAX, X_RDX);
    x_mov_ri(c, X_RDX, 3);
    x_imul_rr(c, X_RAX, X_RDX);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    x_alu_rr(c, 0x01, X_RAX, X_RCX);
    x_load_byte_disp(c, X_R8, X_RAX, 0);
    x_shl_imm(c, X_R8, 16);
    x_load_byte_disp(c, X_R9, X_RAX, 1);
    x_shl_imm(c, X_R9, 8);
    x_alu_rr(c, 0x09, X_R8, X_R9);
    x_load_byte_disp(c, X_R9, X_RAX, 2);
    x_alu_rr(c, 0x09, X_R8, X_R9);       /* color in r8 */
    x_loc_load(c, X_RCX, 0);
    x_loc_load(c, X_RDX, 2);
    x_loc_load(c, X_RAX, 5);
    x_alu_rr(c, 0x01, X_RDX, X_RAX);
    x_loc_load(c, X_RAX, 3);
    x_loc_load(c, X_R9, 4);
    x_alu_rr(c, 0x01, X_RAX, X_R9);
    x_mov_rr(c, X_R9, X_R8);
    x_mov_rr(c, X_R8, X_RAX);
    x_call(c, gfx[GFX_PUT]);
    x_loc_load(c, X_RAX, 5);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 5);
    x_jmp(c, blit_x);
    x_set_label(c, blit_x_done);
    x_loc_load(c, X_RAX, 4);
    x_alu_ri(c, 0, X_RAX, 1);
    x_loc_store(c, X_RAX, 4);
    x_jmp(c, blit_y);
    x_set_label(c, blit_done);
    x_io_epilogue(c);

    /* save(rcx fb, rdx path string) -> ok. Confined open,
       PPM header and pixels through WriteFile, close once.
       Header buffer at rsp+192. */
    x_set_label(c, gfx[GFX_SAVE]);
    x_io_prologue(c, 256);
    x_loc_store(c, X_RCX, 0);
    x_loc_store(c, X_RDX, 1);
    x_loc_zero(c, 2);                     /* ok */
    x_load_mem(c, X_RAX, X_RCX, 8);
    size_t save_done = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, save_done);
    x_mov_rr(c, X_RCX, X_RDX);
    x_mov_ri(c, X_RDX, 1);
    x_call(c, io[IO_FILE_OPEN]);
    x_loc_store(c, X_RAX, 3);             /* file */
    size_t save_close = x_new_label(c);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    x_jcc(c, XCC_E, save_close);
    x_lea_mem(c, X_RAX, X_RSP, 192);
    x_mov_ri(c, X_RDX, 'P');
    x_store_byte_imm(c, X_RAX, 0, X_RDX);
    x_mov_ri(c, X_RDX, '6');
    x_store_byte_imm(c, X_RAX, 1, X_RDX);
    x_mov_ri(c, X_RDX, 10);
    x_store_byte_imm(c, X_RAX, 2, X_RDX);
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, 8);
    x_lea_mem(c, X_RDX, X_RSP, 195);
    x_call(c, heap[HEAP_INT_FORMAT]);
    x_lea_mem(c, X_RDX, X_RSP, 195);
    x_alu_rr(c, 0x01, X_RDX, X_RAX);
    x_mov_ri(c, X_RAX, 32);
    x_store_byte_imm(c, X_RDX, 0, X_RAX);
    x_alu_ri(c, 0, X_RDX, 1);
    x_loc_store(c, X_RDX, 4);             /* cursor */
    x_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, 16);
    x_loc_load(c, X_RDX, 4);
    x_call(c, heap[HEAP_INT_FORMAT]);
    x_loc_load(c, X_RDX, 4);
    x_alu_rr(c, 0x01, X_RDX, X_RAX);
    x_mov_ri(c, X_RAX, 10);
    x_store_byte_imm(c, X_RDX, 0, X_RAX);
    x_mov_ri(c, X_RAX, '2');
    x_store_byte_imm(c, X_RDX, 1, X_RAX);
    x_mov_ri(c, X_RAX, '5');
    x_store_byte_imm(c, X_RDX, 2, X_RAX);
    x_store_byte_imm(c, X_RDX, 3, X_RAX);
    x_mov_ri(c, X_RAX, 10);
    x_store_byte_imm(c, X_RDX, 4, X_RAX);
    x_alu_ri(c, 0, X_RDX, 5);
    x_lea_mem(c, X_RAX, X_RSP, 192);
    x_alu_rr(c, 0x29, X_RDX, X_RAX);
    x_loc_store(c, X_RDX, 5);             /* header length */
    x_lea_mem(c, X_RAX, X_RSP, 192);
    x_loc_store(c, X_RAX, 6);             /* buf */
    x_loc_load(c, X_RAX, 5);
    x_loc_store(c, X_RAX, 7);             /* len */
    x_loc_zero(c, 8);                     /* phase */
    size_t save_write = x_new_label(c);
    size_t save_next = x_new_label(c);
    size_t save_fail = x_new_label(c);
    x_set_label(c, save_write);
    x_loc_zero(c, 9);                     /* offset */
    size_t save_loop = x_new_label(c);
    x_set_label(c, save_loop);
    x_loc_load(c, X_RAX, 9);
    x_loc_load(c, X_RDX, 7);
    x_alu_rr(c, 0x39, X_RAX, X_RDX);
    x_jcc(c, XCC_AE, save_next);
    x_loc_load(c, X_RAX, 3);
    x_load_mem(c, X_RCX, X_RAX, 0);       /* handle */
    x_loc_load(c, X_RDX, 6);
    x_loc_load(c, X_RAX, 9);
    x_alu_rr(c, 0x01, X_RDX, X_RAX);
    x_loc_load(c, X_R8, 7);
    x_alu_rr(c, 0x29, X_R8, X_RAX);
    x_lea_mem(c, X_R9, X_RSP, 64 + 10 * 8);
    x_loc_zero(c, 10);                    /* nwritten */
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_call_iat(c, XIMP_WRITE_FILE);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, save_fail);
    x_loc_load(c, X_RAX, 10);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, save_fail);
    x_loc_load(c, X_RDX, 9);
    x_alu_rr(c, 0x01, X_RDX, X_RAX);
    x_loc_store(c, X_RDX, 9);
    x_jmp(c, save_loop);
    x_set_label(c, save_next);
    x_loc_load(c, X_RAX, 8);
    size_t save_ok = x_new_label(c);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, save_ok);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 8);
    x_loc_load(c, X_RAX, 0);
    x_lea_mem(c, X_RDX, X_RAX, 32);
    x_loc_store(c, X_RDX, 6);
    x_load_mem(c, X_RAX, X_RAX, 0);
    x_mov_ri(c, X_RDX, 3);
    x_imul_rr(c, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 7);
    x_jmp(c, save_write);
    x_set_label(c, save_ok);
    x_mov_ri(c, X_RAX, 1);
    x_loc_store(c, X_RAX, 2);
    x_jmp(c, save_close);
    x_set_label(c, save_fail);
    x_set_label(c, save_close);
    x_loc_load(c, X_RCX, 3);
    x_call(c, io[IO_FILE_CLOSE]);
    x_loc_load(c, X_RDX, 2);
    x_alu_rr(c, 0x21, X_RAX, X_RDX);
    x_loc_store(c, X_RAX, 2);
    x_set_label(c, save_done);
    x_loc_load(c, X_RAX, 2);
    x_io_epilogue(c);
}


/* Windows window runtime, emitted x86-64 (iteration 21).
   user32 and gdi32 imports exist only in window programs.
   The window procedure reads the open window from the
   allocator state page through r14, which every Machina
   helper preserves and Windows preserves for callee-saved
   registers; messages only arrive while our own code pumps
   or creates the window, so r14 is always the state page.
   Globals at r14+256: open window, key head, key tail,
   64-key ring, class-ready flag at 792.
   Window object: [0 width][8 height][16 dummy][24 kind]
   [32 hwnd][40 closed][48 image][56 image cap], pixels
   RGBX at 64. The image buffer holds the BGRA frame for
   StretchDIBits and WM_PAINT redraws. */
enum { XW_HWND = 32, XW_CLOSED = 40, XW_IMAGE = 48,
       XW_IMAGE_CAP = 56, XW_PIXELS = 64 };
enum { XG_OPEN = 256, XG_HEAD = 264, XG_TAIL = 272,
       XG_KEYS = 280, XG_CLASS_READY = 792 };

static void xw_loc_load(X64Code *c, int reg, int idx) {
    x_load_mem(c, reg, X_RSP, 160 + idx * 8);
}
static void xw_loc_store(X64Code *c, int reg, int idx) {
    x_store_mem(c, reg, X_RSP, 160 + idx * 8);
}
static void xw_loc_zero(X64Code *c, int idx) {
    x_mov_ri(c, X_RAX, 0);
    xw_loc_store(c, X_RAX, idx);
}

static void x_emit_window_windows(X64Code *c, const size_t *heap,
                                  size_t *win,
                                  size_t win_str_base) {
    /* enqueue(rcx key): 64-key ring, drops newest when full.
       Clobbers rax, r10, r11 only, for the window procedure. */
    x_set_label(c, win[XWIN_ENQUEUE]);
    x_load_mem(c, X_RAX, X_R14, XG_HEAD);
    x_load_mem(c, X_R10, X_R14, XG_TAIL);
    x_mov_rr(c, X_R11, X_R10);
    x_alu_ri(c, 0, X_R11, 1);
    x_alu_ri(c, 4, X_R11, 63);            /* and 63 */
    x_alu_rr(c, 0x39, X_R11, X_RAX);
    size_t enq_done = x_new_label(c);
    x_jcc(c, XCC_E, enq_done);
    x_lea_mem(c, X_RAX, X_R14, XG_KEYS);
    x_shl_imm(c, X_R10, 3);
    x_alu_rr(c, 0x01, X_RAX, X_R10);
    x_store_mem(c, X_RCX, X_RAX, 0);
    x_store_mem(c, X_R11, X_R14, XG_TAIL);
    x_set_label(c, enq_done);
    x_ret(c);

    /* Window procedure: rcx hwnd, rdx message, r8 wparam,
       r9 lparam, Windows ABI. Only caller-saved registers
       and the stack are touched. */
    x_set_label(c, win[XWIN_WNDPROC]);
    x_io_prologue(c, 640);
    xw_loc_store(c, X_RCX, 0);            /* hwnd */
    xw_loc_store(c, X_RDX, 1);            /* message */
    xw_loc_store(c, X_R8, 2);             /* wparam */
    xw_loc_store(c, X_R9, 3);             /* lparam */
    size_t proc_default = x_new_label(c);
    size_t proc_zero = x_new_label(c);
    /* WM_KEYDOWN 0x0100, WM_SYSKEYDOWN 0x0104 */
    x_alu_ri(c, 7, X_RDX, 0x0100);
    size_t proc_key = x_new_label(c);
    x_jcc(c, XCC_E, proc_key);
    x_alu_ri(c, 7, X_RDX, 0x0104);
    x_jcc(c, XCC_E, proc_key);
    x_alu_ri(c, 7, X_RDX, 0x0010);        /* WM_CLOSE */
    size_t proc_close = x_new_label(c);
    x_jcc(c, XCC_E, proc_close);
    x_alu_ri(c, 7, X_RDX, 0x0002);        /* WM_DESTROY */
    size_t proc_destroy = x_new_label(c);
    x_jcc(c, XCC_E, proc_destroy);
    x_alu_ri(c, 7, X_RDX, 0x0014);        /* WM_ERASEBKGND */
    size_t proc_erase = x_new_label(c);
    x_jcc(c, XCC_E, proc_erase);
    x_alu_ri(c, 7, X_RDX, 0x000F);        /* WM_PAINT */
    size_t proc_paint = x_new_label(c);
    x_jcc(c, XCC_E, proc_paint);
    x_jmp(c, proc_default);
    x_set_label(c, proc_key);
    x_load_mem(c, X_RAX, X_R14, XG_OPEN);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, proc_zero);
    xw_loc_load(c, X_R8, 2);              /* virtual key */
    {
        static const struct { int vk; int key; } table[] = {
            {0x1B, 27}, {0x0D, 13}, {0x09, 9}, {0x08, 8},
            {0x20, 32}, {0x25, 1001}, {0x27, 1002},
            {0x26, 1003}, {0x28, 1004}
        };
        size_t key_done = x_new_label(c);
        for (size_t i = 0; i < sizeof(table) / sizeof(table[0]);
             i++) {
            x_alu_ri(c, 7, X_R8, table[i].vk);
            size_t next = x_new_label(c);
            x_jcc(c, XCC_NE, next);
            x_mov_ri(c, X_RCX, (uint64_t)table[i].key);
            x_jmp(c, key_done);
            x_set_label(c, next);
        }
        x_alu_ri(c, 7, X_R8, 'A');
        size_t not_letter = x_new_label(c);
        x_jcc(c, XCC_B, not_letter);
        x_alu_ri(c, 7, X_R8, 'Z');
        x_jcc(c, XCC_A, not_letter);
        x_mov_rr(c, X_RCX, X_R8);
        x_alu_ri(c, 0, X_RCX, 32);
        x_jmp(c, key_done);
        x_set_label(c, not_letter);
        x_alu_ri(c, 7, X_R8, '0');
        size_t not_digit = x_new_label(c);
        x_jcc(c, XCC_B, not_digit);
        x_alu_ri(c, 7, X_R8, '9');
        x_jcc(c, XCC_A, not_digit);
        x_mov_rr(c, X_RCX, X_R8);
        x_jmp(c, key_done);
        x_set_label(c, not_digit);
        x_mov_ri(c, X_RCX, 0);
        x_set_label(c, key_done);
    }
    x_call(c, win[XWIN_ENQUEUE]);
    x_jmp(c, proc_zero);
    x_set_label(c, proc_close);
    x_load_mem(c, X_RAX, X_R14, XG_OPEN);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t close_destroy = x_new_label(c);
    x_jcc(c, XCC_E, close_destroy);
    x_mov_ri(c, X_R10, 1);
    x_store_mem(c, X_R10, X_RAX, XW_CLOSED);
    x_set_label(c, close_destroy);
    xw_loc_load(c, X_RCX, 0);
    x_call_iat(c, XIMP_DESTROY_WINDOW);
    x_jmp(c, proc_zero);
    x_set_label(c, proc_destroy);
    x_load_mem(c, X_RAX, X_R14, XG_OPEN);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, proc_zero);
    x_mov_ri(c, X_R10, 1);
    x_store_mem(c, X_R10, X_RAX, XW_CLOSED);
    x_load_mem(c, X_R10, X_RAX, XW_HWND);
    xw_loc_load(c, X_RCX, 0);
    x_alu_rr(c, 0x39, X_R10, X_RCX);
    x_jcc(c, XCC_NE, proc_zero);
    x_mov_ri(c, X_R10, 0);
    x_store_mem(c, X_R10, X_RAX, XW_HWND);
    x_jmp(c, proc_zero);
    x_set_label(c, proc_erase);
    x_mov_ri(c, X_RAX, 1);
    size_t proc_out = x_new_label(c);
    x_jmp(c, proc_out);
    x_set_label(c, proc_paint);
    /* PAINTSTRUCT at rsp+320, BITMAPINFO rsp+416, RECT rsp+472. */
    xw_loc_load(c, X_RCX, 0);
    x_lea_rsp(c, X_RDX, 320);
    x_call_iat(c, XIMP_BEGIN_PAINT);
    xw_loc_store(c, X_RAX, 4);            /* dc */
    x_load_mem(c, X_RAX, X_R14, XG_OPEN);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t paint_end = x_new_label(c);
    x_jcc(c, XCC_E, paint_end);
    xw_loc_store(c, X_RAX, 5);            /* win */
    x_load_mem(c, X_R10, X_RAX, XW_IMAGE);
    x_alu_rr(c, 0x85, X_R10, X_R10);
    x_jcc(c, XCC_E, paint_end);
    xw_loc_load(c, X_R10, 4);
    x_alu_rr(c, 0x85, X_R10, X_R10);
    x_jcc(c, XCC_E, paint_end);
    xw_loc_load(c, X_RCX, 0);
    x_lea_rsp(c, X_RDX, 472);
    x_call_iat(c, XIMP_GET_CLIENT_RECT);
    /* BITMAPINFOHEADER, zeroed then filled. */
    x_lea_rsp(c, X_RCX, 416);
    x_mov_ri(c, X_RDX, 40);
    x_call(c, heap[HEAP_MEMSET0]);
    x_store_dword_imm(c, X_RSP, 416, 40);
    xw_loc_load(c, X_RAX, 5);
    x_load_mem(c, X_R10, X_RAX, 0);
    x_store_dword_reg(c, X_R10, X_RSP, 420);
    x_load_mem(c, X_R10, X_RAX, 8);
    x_rex(c, 1, 0, 0, 0); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 3, X_R10));      /* neg r10 */
    x_store_dword_reg(c, X_R10, X_RSP, 424);
    x_store_word_imm(c, X_RSP, 428, 1);   /* planes */
    x_store_word_imm(c, X_RSP, 430, 32);  /* bit count */
    /* StretchDIBits(dc, 0, 0, rect.right, rect.bottom,
       0, 0, width, height, image, info, 0, SRCCOPY) */
    xw_loc_load(c, X_RCX, 4);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_load_dword_disp(c, X_R9, X_RSP, 480);
    x_load_dword_disp(c, X_RAX, X_RSP, 484);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_store_mem(c, X_RAX, X_RSP, 48);
    xw_loc_load(c, X_RAX, 5);
    x_load_mem(c, X_R10, X_RAX, 0);
    x_store_mem(c, X_R10, X_RSP, 56);
    x_load_mem(c, X_R10, X_RAX, 8);
    x_store_mem(c, X_R10, X_RSP, 64);
    x_load_mem(c, X_R10, X_RAX, XW_IMAGE);
    x_store_mem(c, X_R10, X_RSP, 72);
    x_lea_rsp(c, X_RAX, 416);
    x_store_mem(c, X_RAX, X_RSP, 80);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 88);
    x_mov_ri(c, X_RAX, 0x00CC0020);
    x_store_mem(c, X_RAX, X_RSP, 96);
    x_call_iat(c, XIMP_STRETCH_DIBITS);
    x_set_label(c, paint_end);
    xw_loc_load(c, X_RCX, 0);
    x_lea_rsp(c, X_RDX, 320);
    x_call_iat(c, XIMP_END_PAINT);
    x_jmp(c, proc_zero);
    x_set_label(c, proc_default);
    xw_loc_load(c, X_RCX, 0);
    xw_loc_load(c, X_RDX, 1);
    xw_loc_load(c, X_R8, 2);
    xw_loc_load(c, X_R9, 3);
    x_call_iat(c, XIMP_DEF_WINDOW_PROC);
    x_jmp(c, proc_out);
    x_set_label(c, proc_zero);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, proc_out);
    x_io_epilogue(c);

    /* pump(rcx win): drain messages without blocking. */
    x_set_label(c, win[XWIN_PUMP]);
    x_io_prologue(c, 512);
    xw_loc_store(c, X_RCX, 0);
    size_t pump_loop = x_new_label(c);
    size_t pump_done = x_new_label(c);
    x_set_label(c, pump_loop);
    x_lea_rsp(c, X_RCX, 320);             /* MSG */
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_mov_ri(c, X_R9, 0);
    x_mov_ri(c, X_RAX, 1);                /* PM_REMOVE */
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_call_iat(c, XIMP_PEEK_MESSAGE);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, pump_done);
    x_load_dword_disp(c, X_RAX, X_RSP, 328);
    x_alu_ri(c, 7, X_RAX, 0x0012);        /* WM_QUIT */
    size_t pump_dispatch = x_new_label(c);
    x_jcc(c, XCC_NE, pump_dispatch);
    xw_loc_load(c, X_RAX, 0);
    x_mov_ri(c, X_R10, 1);
    x_store_mem(c, X_R10, X_RAX, XW_CLOSED);
    x_jmp(c, pump_loop);
    x_set_label(c, pump_dispatch);
    x_lea_rsp(c, X_RCX, 320);
    x_call_iat(c, XIMP_TRANSLATE_MESSAGE);
    x_lea_rsp(c, X_RCX, 320);
    x_call_iat(c, XIMP_DISPATCH_MESSAGE);
    x_jmp(c, pump_loop);
    x_set_label(c, pump_done);
    x_io_epilogue(c);

    /* destroy(rcx win): DestroyWindow once, free the image,
       clear the open global when it points here. */
    x_set_label(c, win[XWIN_DESTROY]);
    x_io_prologue(c, 512);
    xw_loc_store(c, X_RCX, 0);
    size_t destroy_done = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, destroy_done);
    x_load_mem(c, X_RAX, X_RCX, XW_HWND);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t destroy_image = x_new_label(c);
    x_jcc(c, XCC_E, destroy_image);
    x_mov_ri(c, X_R10, 0);
    x_store_mem(c, X_R10, X_RCX, XW_HWND);
    x_mov_rr(c, X_RCX, X_RAX);
    x_call_iat(c, XIMP_DESTROY_WINDOW);
    x_set_label(c, destroy_image);
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, XW_IMAGE);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t destroy_global = x_new_label(c);
    x_jcc(c, XCC_E, destroy_global);
    x_call(c, heap[HEAP_FREE]);
    xw_loc_load(c, X_RAX, 0);
    x_mov_ri(c, X_R10, 0);
    x_store_mem(c, X_R10, X_RAX, XW_IMAGE);
    x_set_label(c, destroy_global);
    x_load_mem(c, X_RAX, X_R14, XG_OPEN);
    xw_loc_load(c, X_R10, 0);
    x_alu_rr(c, 0x39, X_RAX, X_R10);
    x_jcc(c, XCC_NE, destroy_done);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_R14, XG_OPEN);
    x_set_label(c, destroy_done);
    x_io_epilogue(c);

    /* drop and close. */
    x_set_label(c, win[XWIN_DROP]);
    x_io_prologue(c, 512);
    xw_loc_store(c, X_RCX, 0);
    size_t drop_done = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, drop_done);
    x_call(c, win[XWIN_DESTROY]);
    xw_loc_load(c, X_RCX, 0);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, drop_done);
    x_io_epilogue(c);

    x_set_label(c, win[XWIN_CLOSE]);
    x_io_prologue(c, 512);
    x_call(c, win[XWIN_DROP]);
    x_mov_ri(c, X_RAX, 1);
    x_io_epilogue(c);

    /* poll(rcx win) -> rax key, rdx ok. */
    x_set_label(c, win[XWIN_POLL]);
    x_io_prologue(c, 512);
    xw_loc_store(c, X_RCX, 0);
    size_t poll_false = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, poll_false);
    x_load_mem(c, X_RAX, X_RCX, 16);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, poll_false);
    x_load_mem(c, X_RAX, X_RCX, XW_CLOSED);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, poll_false);
    x_call(c, win[XWIN_PUMP]);
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RAX, X_RAX, XW_CLOSED);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, poll_false);
    x_load_mem(c, X_RAX, X_R14, XG_HEAD);
    x_load_mem(c, X_R10, X_R14, XG_TAIL);
    x_alu_rr(c, 0x39, X_RAX, X_R10);
    x_jcc(c, XCC_E, poll_false);
    x_lea_mem(c, X_R10, X_R14, XG_KEYS);
    x_mov_rr(c, X_R11, X_RAX);
    x_shl_imm(c, X_R11, 3);
    x_alu_rr(c, 0x01, X_R10, X_R11);
    x_load_mem(c, X_RAX, X_R10, 0);
    xw_loc_store(c, X_RAX, 1);            /* key */
    x_load_mem(c, X_RAX, X_R14, XG_HEAD);
    x_alu_ri(c, 0, X_RAX, 1);
    x_alu_ri(c, 4, X_RAX, 63);
    x_store_mem(c, X_RAX, X_R14, XG_HEAD);
    xw_loc_load(c, X_RAX, 1);
    x_mov_ri(c, X_RDX, 1);
    size_t poll_done = x_new_label(c);
    x_jmp(c, poll_done);
    x_set_label(c, poll_false);
    x_mov_ri(c, X_RAX, (uint64_t)-1);
    x_mov_ri(c, X_RDX, 0);
    x_set_label(c, poll_done);
    x_io_epilogue(c);

    /* sleep(rcx milliseconds), clamped, Sleep import. */
    x_set_label(c, win[XWIN_SLEEP]);
    x_io_prologue(c, 512);
    x_alu_ri(c, 7, X_RCX, 0);
    size_t sleep_hi = x_new_label(c);
    x_jcc(c, XCC_GE, sleep_hi);
    x_mov_ri(c, X_RCX, 0);
    x_set_label(c, sleep_hi);
    x_alu_ri(c, 7, X_RCX, 60000);
    size_t sleep_go = x_new_label(c);
    x_jcc(c, XCC_LE, sleep_go);
    x_mov_ri(c, X_RCX, 60000);
    x_set_label(c, sleep_go);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t sleep_done = x_new_label(c);
    x_jcc(c, XCC_E, sleep_done);
    x_call_iat(c, XIMP_SLEEP);
    x_set_label(c, sleep_done);
    x_io_epilogue(c);

    /* open(rcx title, rdx width, r8 height) -> rax window,
       rdx ok. One window at a time; any failure is a dummy. */
    x_set_label(c, win[XWIN_OPEN]);
    x_io_prologue(c, 768);
    xw_loc_store(c, X_RCX, 0);            /* title */
    xw_loc_store(c, X_RDX, 1);            /* width */
    xw_loc_store(c, X_R8, 2);             /* height */
    xw_loc_zero(c, 4);                    /* ok */
    xw_loc_zero(c, 6);                    /* wide title */
    size_t open_dummy_alloc = x_new_label(c);
    size_t open_fail = x_new_label(c);
    size_t open_dummyize = x_new_label(c);
    size_t open_done = x_new_label(c);
    x_load_mem(c, X_RAX, X_R14, XG_OPEN);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, open_dummy_alloc);
    x_alu_ri(c, 7, X_RDX, 64);
    x_jcc(c, XCC_L, open_dummy_alloc);
    x_alu_ri(c, 7, X_RDX, 4096);
    x_jcc(c, XCC_G, open_dummy_alloc);
    x_alu_ri(c, 7, X_R8, 64);
    x_jcc(c, XCC_L, open_dummy_alloc);
    x_alu_ri(c, 7, X_R8, 4096);
    x_jcc(c, XCC_G, open_dummy_alloc);
    x_mov_rr(c, X_RAX, X_RDX);
    x_imul_rr(c, X_RAX, X_R8);
    x_alu_ri(c, 7, X_RAX, 16777216);
    x_jcc(c, XCC_G, open_dummy_alloc);
    x_shl_imm(c, X_RAX, 2);
    x_alu_ri(c, 0, X_RAX, XW_PIXELS);
    xw_loc_store(c, X_RAX, 5);            /* size */
    x_mov_rr(c, X_RCX, X_RAX);
    x_call(c, heap[HEAP_ALLOC]);
    xw_loc_store(c, X_RAX, 3);            /* win */
    x_mov_rr(c, X_RCX, X_RAX);
    xw_loc_load(c, X_RDX, 5);
    x_call(c, heap[HEAP_MEMSET0]);
    xw_loc_load(c, X_RAX, 3);
    xw_loc_load(c, X_R10, 1);
    x_store_mem(c, X_R10, X_RAX, 0);
    xw_loc_load(c, X_R10, 2);
    x_store_mem(c, X_R10, X_RAX, 8);
    x_mov_ri(c, X_R10, T_WINDOW);
    x_store_mem(c, X_R10, X_RAX, 24);
    /* BGRA image buffer, raw allocation, zeroed. */
    xw_loc_load(c, X_RCX, 1);
    xw_loc_load(c, X_RAX, 2);
    x_imul_rr(c, X_RCX, X_RAX);
    x_shl_imm(c, X_RCX, 2);
    xw_loc_store(c, X_RCX, 7);            /* image bytes */
    x_call(c, heap[HEAP_ALLOC_RAW]);
    xw_loc_load(c, X_R10, 3);
    x_store_mem(c, X_RAX, X_R10, XW_IMAGE);
    xw_loc_load(c, X_RCX, 7);
    x_store_mem(c, X_RCX, X_R10, XW_IMAGE_CAP);
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_rr(c, X_RDX, X_RCX);
    xw_loc_load(c, X_RDX, 7);
    x_call(c, heap[HEAP_MEMSET0]);
    /* Instance handle. */
    x_mov_ri(c, X_RCX, 0);
    x_call_iat(c, XIMP_GET_MODULE_HANDLE);
    xw_loc_store(c, X_RAX, 8);            /* instance */
    /* Register the class once. WNDCLASSEX at rsp+320. */
    x_load_mem(c, X_RAX, X_R14, XG_CLASS_READY);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t open_class_done = x_new_label(c);
    x_jcc(c, XCC_NE, open_class_done);
    x_lea_rsp(c, X_RCX, 320);
    x_mov_ri(c, X_RDX, 80);
    x_call(c, heap[HEAP_MEMSET0]);
    x_store_dword_imm(c, X_RSP, 320, 80); /* cbSize */
    x_store_dword_imm(c, X_RSP, 324, 3);  /* style */
    x_lea_code(c, X_RAX, win[XWIN_WNDPROC]);
    x_store_mem(c, X_RAX, X_RSP, 328);    /* lpfnWndProc */
    xw_loc_load(c, X_RAX, 8);
    x_store_mem(c, X_RAX, X_RSP, 344);    /* hInstance */
    x_mov_ri(c, X_RCX, 0);
    x_mov_ri(c, X_RDX, 32512);            /* IDC_ARROW */
    x_call_iat(c, XIMP_LOAD_CURSOR);
    x_store_mem(c, X_RAX, X_RSP, 360);    /* hCursor */
    x_lea_data(c, X_RAX, win_str_base);
    x_store_mem(c, X_RAX, X_RSP, 384);    /* lpszClassName */
    x_lea_rsp(c, X_RCX, 320);
    x_call_iat(c, XIMP_REGISTER_CLASS);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, open_fail);
    x_mov_ri(c, X_RAX, 1);
    x_store_mem(c, X_RAX, X_R14, XG_CLASS_READY);
    x_set_label(c, open_class_done);
    /* Title to wide characters. */
    x_mov_ri(c, X_RCX, 65001);            /* CP_UTF8 */
    x_mov_ri(c, X_RDX, 0);
    xw_loc_load(c, X_R8, 0);
    x_lea_mem(c, X_R8, X_R8, 32);
    x_mov_ri(c, X_R9, (uint64_t)-1);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_call_iat(c, XIMP_MULTI_BYTE_TO_WIDE);
    x_alu_ri(c, 7, X_RAX, 1);
    size_t title_len_ok = x_new_label(c);
    x_jcc(c, XCC_GE, title_len_ok);
    x_mov_ri(c, X_RAX, 1);
    x_set_label(c, title_len_ok);
    x_alu_ri(c, 7, X_RAX, 1025);
    size_t title_len_clamped = x_new_label(c);
    x_jcc(c, XCC_LE, title_len_clamped);
    x_mov_ri(c, X_RAX, 1025);
    x_set_label(c, title_len_clamped);
    xw_loc_store(c, X_RAX, 9);            /* wide length */
    x_mov_rr(c, X_RCX, X_RAX);
    x_shl_imm(c, X_RCX, 1);
    x_call(c, heap[HEAP_ALLOC_RAW]);
    xw_loc_store(c, X_RAX, 6);            /* wide title */
    x_mov_ri(c, X_RCX, 65001);
    x_mov_ri(c, X_RDX, 0);
    xw_loc_load(c, X_R8, 0);
    x_lea_mem(c, X_R8, X_R8, 32);
    x_mov_ri(c, X_R9, (uint64_t)-1);
    xw_loc_load(c, X_RAX, 6);
    x_store_mem(c, X_RAX, X_RSP, 32);
    xw_loc_load(c, X_RAX, 9);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_call_iat(c, XIMP_MULTI_BYTE_TO_WIDE);
    /* Client size rect, adjusted for the frame. RECT rsp+416. */
    x_lea_rsp(c, X_RCX, 416);
    x_mov_ri(c, X_RDX, 16);
    x_call(c, heap[HEAP_MEMSET0]);
    xw_loc_load(c, X_RAX, 1);
    x_store_dword_reg(c, X_RAX, X_RSP, 424);
    xw_loc_load(c, X_RAX, 2);
    x_store_dword_reg(c, X_RAX, X_RSP, 428);
    x_lea_rsp(c, X_RCX, 416);
    x_mov_ri(c, X_RDX, 0x00CF0000);       /* WS_OVERLAPPEDWINDOW */
    x_mov_ri(c, X_R8, 0);
    x_mov_ri(c, X_R9, 0);
    x_call_iat(c, XIMP_ADJUST_WINDOW_RECT);
    /* The open global is set before creation so the window
       procedure finds the window during WM_CREATE and paint. */
    xw_loc_load(c, X_RAX, 3);
    x_store_mem(c, X_RAX, X_R14, XG_OPEN);
    /* CreateWindowExW(0, class, title, style, CW_USEDEFAULT,
       CW_USEDEFAULT, width, height, 0, 0, instance, 0) */
    x_mov_ri(c, X_RCX, 0);
    x_lea_data(c, X_RDX, win_str_base);
    xw_loc_load(c, X_R8, 6);
    x_mov_ri(c, X_R9, 0x00CF0000);
    x_mov_ri(c, X_RAX, (uint64_t)(int64_t)(int32_t)0x80000000);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_load_dword_disp(c, X_RAX, X_RSP, 424);
    x_load_dword_disp(c, X_R10, X_RSP, 416);
    x_alu_rr(c, 0x29, X_RAX, X_R10);
    x_store_mem(c, X_RAX, X_RSP, 48);
    x_load_dword_disp(c, X_RAX, X_RSP, 428);
    x_load_dword_disp(c, X_R10, X_RSP, 420);
    x_alu_rr(c, 0x29, X_RAX, X_R10);
    x_store_mem(c, X_RAX, X_RSP, 56);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 64);
    x_store_mem(c, X_RAX, X_RSP, 72);
    xw_loc_load(c, X_RAX, 8);
    x_store_mem(c, X_RAX, X_RSP, 80);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 88);
    x_call_iat(c, XIMP_CREATE_WINDOW);
    xw_loc_store(c, X_RAX, 10);           /* hwnd */
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, open_fail);
    xw_loc_load(c, X_R10, 3);
    x_store_mem(c, X_RAX, X_R10, XW_HWND);
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_ri(c, X_RDX, 5);                /* SW_SHOW */
    x_call_iat(c, XIMP_SHOW_WINDOW);
    xw_loc_load(c, X_RCX, 10);
    x_call_iat(c, XIMP_UPDATE_WINDOW);
    xw_loc_load(c, X_RCX, 6);
    x_call(c, heap[HEAP_FREE]);
    xw_loc_zero(c, 6);
    x_mov_ri(c, X_RAX, 1);
    xw_loc_store(c, X_RAX, 4);            /* ok */
    x_jmp(c, open_done);
    x_set_label(c, open_fail);
    xw_loc_load(c, X_RCX, 6);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    size_t open_fail_destroy = x_new_label(c);
    x_jcc(c, XCC_E, open_fail_destroy);
    x_call(c, heap[HEAP_FREE]);
    x_set_label(c, open_fail_destroy);
    xw_loc_load(c, X_RCX, 3);
    x_call(c, win[XWIN_DESTROY]);
    x_set_label(c, open_dummyize);
    xw_loc_load(c, X_RAX, 3);
    x_mov_ri(c, X_R10, 0);
    x_store_mem(c, X_R10, X_RAX, 0);
    x_store_mem(c, X_R10, X_RAX, 8);
    x_mov_ri(c, X_R10, 1);
    x_store_mem(c, X_R10, X_RAX, 16);     /* dummy */
    x_store_mem(c, X_R10, X_RAX, XW_CLOSED);
    x_mov_ri(c, X_R10, T_WINDOW);
    x_store_mem(c, X_R10, X_RAX, 24);
    x_mov_ri(c, X_R10, 0);
    x_store_mem(c, X_R10, X_RAX, XW_HWND);
    xw_loc_zero(c, 4);
    x_jmp(c, open_done);
    x_set_label(c, open_dummy_alloc);
    x_mov_ri(c, X_RCX, XW_PIXELS);
    x_call(c, heap[HEAP_ALLOC]);
    xw_loc_store(c, X_RAX, 3);
    x_mov_rr(c, X_RCX, X_RAX);
    x_mov_ri(c, X_RDX, XW_PIXELS);
    x_call(c, heap[HEAP_MEMSET0]);
    x_jmp(c, open_dummyize);
    x_set_label(c, open_done);
    xw_loc_load(c, X_RAX, 3);
    xw_loc_load(c, X_RDX, 4);
    x_io_epilogue(c);

    /* present(rcx win, rdx framebuffer) -> rax ok. Pump, copy
       scaled into the window pixels, convert to BGRA, stretch
       to the client rectangle, pump again. */
    x_set_label(c, win[XWIN_PRESENT]);
    x_io_prologue(c, 768);
    xw_loc_store(c, X_RCX, 0);
    xw_loc_store(c, X_RDX, 1);
    size_t present_false = x_new_label(c);
    x_alu_rr(c, 0x85, X_RCX, X_RCX);
    x_jcc(c, XCC_E, present_false);
    x_load_mem(c, X_RAX, X_RCX, 16);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, present_false);
    x_load_mem(c, X_RAX, X_RCX, XW_CLOSED);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, present_false);
    x_alu_rr(c, 0x85, X_RDX, X_RDX);
    x_jcc(c, XCC_E, present_false);
    x_load_mem(c, X_RAX, X_RDX, 8);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_LE, present_false);
    x_load_mem(c, X_RAX, X_RDX, 16);
    x_alu_ri(c, 7, X_RAX, 0);
    x_jcc(c, XCC_LE, present_false);
    x_call(c, win[XWIN_PUMP]);
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RAX, X_RAX, XW_CLOSED);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_NE, present_false);
    /* Copy scaled, nearest-neighbor. Locals: 2 y, 3 x, 4 sy,
       5 sx. */
    xw_loc_zero(c, 2);
    size_t present_y = x_new_label(c);
    size_t present_copy_done = x_new_label(c);
    x_set_label(c, present_y);
    xw_loc_load(c, X_RAX, 2);
    xw_loc_load(c, X_R10, 0);
    x_load_mem(c, X_R10, X_R10, 8);
    x_alu_rr(c, 0x39, X_RAX, X_R10);
    x_jcc(c, XCC_AE, present_copy_done);
    xw_loc_load(c, X_R10, 1);
    x_load_mem(c, X_R10, X_R10, 16);
    x_imul_rr(c, X_RAX, X_R10);
    xw_loc_load(c, X_R10, 0);
    x_load_mem(c, X_R10, X_R10, 8);
    x_byte(c, 0x48); x_byte(c, 0x99);     /* cqo */
    x_rex(c, 1, 0, 0, 1); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 7, X_R10));      /* idiv r10 */
    xw_loc_store(c, X_RAX, 4);            /* sy */
    xw_loc_zero(c, 3);
    size_t present_x = x_new_label(c);
    size_t present_x_done = x_new_label(c);
    x_set_label(c, present_x);
    xw_loc_load(c, X_RAX, 3);
    xw_loc_load(c, X_R10, 0);
    x_load_mem(c, X_R10, X_R10, 0);
    x_alu_rr(c, 0x39, X_RAX, X_R10);
    x_jcc(c, XCC_AE, present_x_done);
    xw_loc_load(c, X_R10, 1);
    x_load_mem(c, X_R10, X_R10, 8);
    x_imul_rr(c, X_RAX, X_R10);
    xw_loc_load(c, X_R10, 0);
    x_load_mem(c, X_R10, X_R10, 0);
    x_byte(c, 0x48); x_byte(c, 0x99);
    x_rex(c, 1, 0, 0, 1); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 7, X_R10));
    xw_loc_store(c, X_RAX, 5);            /* sx */
    /* src = fb + 32 + (sy * fb width + sx) * 3 */
    xw_loc_load(c, X_RAX, 4);
    xw_loc_load(c, X_R10, 1);
    x_load_mem(c, X_R11, X_R10, 8);
    x_imul_rr(c, X_RAX, X_R11);
    xw_loc_load(c, X_R11, 5);
    x_alu_rr(c, 0x01, X_RAX, X_R11);
    x_mov_ri(c, X_R11, 3);
    x_imul_rr(c, X_RAX, X_R11);
    x_alu_rr(c, 0x01, X_RAX, X_R10);
    x_lea_mem(c, X_RAX, X_RAX, 32);
    xw_loc_store(c, X_RAX, 6);            /* src */
    /* dst = win + pixels + (y * win width + x) * 4 */
    xw_loc_load(c, X_RAX, 2);
    xw_loc_load(c, X_R10, 0);
    x_load_mem(c, X_R11, X_R10, 0);
    x_imul_rr(c, X_RAX, X_R11);
    xw_loc_load(c, X_R11, 3);
    x_alu_rr(c, 0x01, X_RAX, X_R11);
    x_shl_imm(c, X_RAX, 2);
    x_alu_rr(c, 0x01, X_RAX, X_R10);
    x_lea_mem(c, X_RAX, X_RAX, XW_PIXELS);
    xw_loc_store(c, X_RAX, 7);            /* dst */
    for (int ch = 0; ch < 3; ch++) {
        xw_loc_load(c, X_R10, 6);
        x_load_byte_disp(c, X_RAX, X_R10, ch);
        xw_loc_load(c, X_R10, 7);
        x_store_byte_imm(c, X_R10, ch, X_RAX);
    }
    xw_loc_load(c, X_R10, 7);
    x_mov_ri(c, X_RAX, 255);
    x_store_byte_imm(c, X_R10, 3, X_RAX);
    xw_loc_load(c, X_RAX, 3);
    x_alu_ri(c, 0, X_RAX, 1);
    xw_loc_store(c, X_RAX, 3);
    x_jmp(c, present_x);
    x_set_label(c, present_x_done);
    xw_loc_load(c, X_RAX, 2);
    x_alu_ri(c, 0, X_RAX, 1);
    xw_loc_store(c, X_RAX, 2);
    x_jmp(c, present_y);
    x_set_label(c, present_copy_done);
    /* Convert RGBX to BGRA in the image buffer. */
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_R10, X_RAX, 0);
    x_load_mem(c, X_R11, X_RAX, 8);
    x_imul_rr(c, X_R10, X_R11);
    xw_loc_store(c, X_R10, 2);            /* pixel count */
    xw_loc_zero(c, 3);                    /* index */
    size_t convert_loop = x_new_label(c);
    size_t convert_done = x_new_label(c);
    x_set_label(c, convert_loop);
    xw_loc_load(c, X_RAX, 3);
    xw_loc_load(c, X_R10, 2);
    x_alu_rr(c, 0x39, X_RAX, X_R10);
    x_jcc(c, XCC_AE, convert_done);
    x_shl_imm(c, X_RAX, 2);
    xw_loc_store(c, X_RAX, 4);            /* byte offset */
    xw_loc_load(c, X_R10, 0);
    x_lea_mem(c, X_R11, X_R10, XW_PIXELS);
    x_alu_rr(c, 0x01, X_R11, X_RAX);      /* src pixel */
    x_load_mem(c, X_R10, X_R10, XW_IMAGE);
    x_alu_rr(c, 0x01, X_R10, X_RAX);      /* dst pixel */
    xw_loc_store(c, X_R11, 5);
    xw_loc_store(c, X_R10, 6);
    x_load_byte_disp(c, X_RAX, X_R11, 2);
    x_store_byte_imm(c, X_R10, 0, X_RAX);
    xw_loc_load(c, X_R11, 5);
    xw_loc_load(c, X_R10, 6);
    x_load_byte_disp(c, X_RAX, X_R11, 1);
    x_store_byte_imm(c, X_R10, 1, X_RAX);
    xw_loc_load(c, X_R11, 5);
    xw_loc_load(c, X_R10, 6);
    x_load_byte_disp(c, X_RAX, X_R11, 0);
    x_store_byte_imm(c, X_R10, 2, X_RAX);
    x_mov_ri(c, X_RAX, 0);
    x_store_byte_imm(c, X_R10, 3, X_RAX);
    xw_loc_load(c, X_RAX, 3);
    x_alu_ri(c, 0, X_RAX, 1);
    xw_loc_store(c, X_RAX, 3);
    x_jmp(c, convert_loop);
    x_set_label(c, convert_done);
    /* Client rect and device context. RECT rsp+416,
       BITMAPINFO rsp+320. */
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RCX, X_RAX, XW_HWND);
    xw_loc_store(c, X_RCX, 7);            /* hwnd */
    x_lea_rsp(c, X_RDX, 416);
    x_call_iat(c, XIMP_GET_CLIENT_RECT);
    xw_loc_load(c, X_RCX, 7);
    x_call_iat(c, XIMP_GET_DC);
    xw_loc_store(c, X_RAX, 8);            /* dc */
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, present_false);
    x_lea_rsp(c, X_RCX, 320);
    x_mov_ri(c, X_RDX, 40);
    x_call(c, heap[HEAP_MEMSET0]);
    x_store_dword_imm(c, X_RSP, 320, 40);
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_R10, X_RAX, 0);
    x_store_dword_reg(c, X_R10, X_RSP, 324);
    x_load_mem(c, X_R10, X_RAX, 8);
    x_rex(c, 1, 0, 0, 0); x_byte(c, 0xF7);
    x_byte(c, x_modrm(3, 3, X_R10));
    x_store_dword_reg(c, X_R10, X_RSP, 328);
    x_store_word_imm(c, X_RSP, 332, 1);
    x_store_word_imm(c, X_RSP, 334, 32);
    xw_loc_load(c, X_RCX, 8);
    x_mov_ri(c, X_RDX, 0);
    x_mov_ri(c, X_R8, 0);
    x_load_dword_disp(c, X_R9, X_RSP, 424);
    x_load_dword_disp(c, X_RAX, X_RSP, 428);
    x_store_mem(c, X_RAX, X_RSP, 32);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 40);
    x_store_mem(c, X_RAX, X_RSP, 48);
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_R10, X_RAX, 0);
    x_store_mem(c, X_R10, X_RSP, 56);
    x_load_mem(c, X_R10, X_RAX, 8);
    x_store_mem(c, X_R10, X_RSP, 64);
    x_load_mem(c, X_R10, X_RAX, XW_IMAGE);
    x_store_mem(c, X_R10, X_RSP, 72);
    x_lea_rsp(c, X_RAX, 320);
    x_store_mem(c, X_RAX, X_RSP, 80);
    x_mov_ri(c, X_RAX, 0);
    x_store_mem(c, X_RAX, X_RSP, 88);
    x_mov_ri(c, X_RAX, 0x00CC0020);
    x_store_mem(c, X_RAX, X_RSP, 96);
    x_call_iat(c, XIMP_STRETCH_DIBITS);
    xw_loc_store(c, X_RAX, 9);            /* lines */
    xw_loc_load(c, X_RCX, 7);
    xw_loc_load(c, X_RDX, 8);
    x_call_iat(c, XIMP_RELEASE_DC);
    xw_loc_load(c, X_RAX, 9);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    x_jcc(c, XCC_E, present_false);
    xw_loc_load(c, X_RCX, 0);
    x_call(c, win[XWIN_PUMP]);
    xw_loc_load(c, X_RAX, 0);
    x_load_mem(c, X_RAX, X_RAX, XW_CLOSED);
    x_alu_rr(c, 0x85, X_RAX, X_RAX);
    size_t present_true = x_new_label(c);
    x_jcc(c, XCC_E, present_true);
    x_jmp(c, present_false);
    x_set_label(c, present_true);
    x_mov_ri(c, X_RAX, 1);
    size_t present_done = x_new_label(c);
    x_jmp(c, present_done);
    x_set_label(c, present_false);
    x_mov_ri(c, X_RAX, 0);
    x_set_label(c, present_done);
    x_io_epilogue(c);
}

static int emit_bin_windows(Program *prog, const char *out_path) {
    bool uses_maps = prog_uses_maps(prog);
    bool uses_input = prog_uses_input(prog);
    bool uses_files = prog_uses_files(prog);
    bool uses_clock = prog_uses_clock(prog);
    bool uses_random = prog_uses_random(prog);
    bool uses_window = prog_uses_window(prog);
    bool uses_io = prog_uses_io(prog);
    /* Input and files need the heap runtime. Clock and random
       helpers sit beside it, so any host service brings it. */
    bool uses_heap = prog_uses_heap(prog) || uses_io;
    /* Import surface grows only with the features used. The base
       five kernel32 names are always present, as before. */
    bool imp_enabled[XIMP_COUNT] = { false };
    imp_enabled[XIMP_GET_STD_HANDLE] = true;
    imp_enabled[XIMP_WRITE_FILE] = true;
    imp_enabled[XIMP_EXIT_PROCESS] = true;
    imp_enabled[XIMP_VIRTUAL_ALLOC] = true;
    imp_enabled[XIMP_VIRTUAL_FREE] = true;
    if (uses_input || uses_files) imp_enabled[XIMP_READ_FILE] = true;
    if (uses_files) {
        imp_enabled[XIMP_CLOSE_HANDLE] = true;
        imp_enabled[XIMP_CREATE_FILE_W] = true;
        imp_enabled[XIMP_GET_FINAL_PATH] = true;
        imp_enabled[XIMP_GET_CURRENT_DIR] = true;
    }
    if (uses_clock) imp_enabled[XIMP_GET_TICK_COUNT64] = true;
    if (uses_window) {
        for (int i = XIMP_GET_MODULE_HANDLE;
             i < XIMP_BCRYPT_GEN_RANDOM; i++) {
            imp_enabled[i] = true;
        }
    }
    if (uses_maps || uses_random) {
        imp_enabled[XIMP_BCRYPT_GEN_RANDOM] = true;
    }
    /* Slots per DLL group in descriptor order: kernel32, then
       user32 and gdi32 for window programs, then bcrypt. Each
       group ends with a null terminator. A plain program keeps
       the exact old layout: kernel names, null, bcrypt, null. */
    static const int imp_groups[4][2] = {
        {XIMP_KERNEL_FIRST, XIMP_USER32_FIRST},
        {XIMP_USER32_FIRST, XIMP_GDI32_FIRST},
        {XIMP_GDI32_FIRST, XIMP_BCRYPT_GEN_RANDOM},
        {XIMP_BCRYPT_GEN_RANDOM, XIMP_COUNT}
    };
    int imp_group_first[4] = {-1, -1, -1, -1};
    int imp_entries_total = 0;
    for (int g = 0; g < 4; g++) {
        int first = -1;
        for (int i = imp_groups[g][0]; i < imp_groups[g][1];
             i++) {
            if (!imp_enabled[i]) continue;
            if (first < 0) first = imp_entries_total;
            x_imp_slot[i] = imp_entries_total++;
        }
        if (first >= 0) {
            imp_group_first[g] = first;
            imp_entries_total++;           /* null terminator */
        }
    }
    X64Code c;
    memset(&c, 0, sizeof c);
    size_t lbl_trap = x_new_label(&c);
    size_t lbl_write = x_new_label(&c);
    size_t lbl_write_to = x_new_label(&c);
    size_t lbl_print_int = x_new_label(&c);
    size_t lbl_print_float = x_new_label(&c);
    size_t lbl_trap_stub[TRAP_COUNT];
    for (int i = 0; i < TRAP_COUNT; i++) lbl_trap_stub[i] = x_new_label(&c);
    size_t heap[HEAP_COUNT];
    for (int i = 0; i < HEAP_COUNT; i++) heap[i] = x_new_label(&c);
    size_t io[IO_COUNT];
    for (int i = 0; i < IO_COUNT; i++) io[i] = x_new_label(&c);
    size_t gfx[GFX_COUNT];
    for (int i = 0; i < GFX_COUNT; i++) gfx[i] = x_new_label(&c);
    size_t win[XWIN_COUNT];
    for (int i = 0; i < XWIN_COUNT; i++) win[i] = x_new_label(&c);
    size_t *lbl_fn = xmalloc(prog->func_count * sizeof(size_t));
    size_t **lbl_instr = xmalloc(prog->func_count * sizeof(size_t *));
    for (size_t i = 0; i < prog->func_count; i++) {
        lbl_fn[i] = x_new_label(&c);
        lbl_instr[i] = xmalloc(prog->funcs[i].instr_count *
                               sizeof(size_t));
        for (size_t pc = 0; pc < prog->funcs[i].instr_count; pc++) {
            lbl_instr[i][pc] = x_new_label(&c);
        }
    }
    size_t string_count = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        for (size_t pc = 0; pc < prog->funcs[i].instr_count; pc++) {
            if (prog->funcs[i].instrs[pc].op == OP_PUSH_STRING) {
                string_count++;
            }
        }
    }
    size_t *string_label = xmalloc((string_count ? string_count : 1) *
                                   sizeof(size_t));
    for (size_t i = 0; i < string_count; i++) {
        string_label[i] = DATA_FIXED_COUNT + i;
    }

    /* Entry: call the entry function, exit with its return value
       as the exit code (void entry returns 0). */
    size_t entry_index = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        if (prog->funcs[i].id == prog->entry_id) entry_index = i;
    }
    if (uses_heap) x_call(&c, heap[HEAP_INIT]);
    x_call(&c, lbl_fn[entry_index]);
    x_exit_with(&c, X_RAX);

    /* Write helper: rcx buffer, rdx length, r8d standard handle
       id (-11 stdout, -12 stderr). GetStdHandle then WriteFile.
       The frame is rebuilt from rbp, so alignment is exact no
       matter what state the caller stack was in. */
    x_set_label(&c, lbl_write_to);
    x_push(&c, X_RBP);
    x_mov_rr(&c, X_RBP, X_RSP);
    x_byte(&c, 0x48); x_byte(&c, 0x83); x_byte(&c, 0xE4);
    x_byte(&c, 0xF0);                    /* and rsp, -16 */
    x_alu_ri(&c, 5, X_RSP, 64);
    /* mov [rsp+40], rcx ; mov [rsp+48], rdx */
    x_byte(&c, 0x48); x_byte(&c, 0x89); x_byte(&c, 0x4C);
    x_byte(&c, 0x24); x_byte(&c, 40);
    x_byte(&c, 0x48); x_byte(&c, 0x89); x_byte(&c, 0x54);
    x_byte(&c, 0x24); x_byte(&c, 48);
    /* mov ecx, r8d */
    x_byte(&c, 0x44); x_byte(&c, 0x89); x_byte(&c, 0xC1);
    x_call_iat(&c, XIMP_GET_STD_HANDLE);
    x_mov_rr(&c, X_RCX, X_RAX);
    /* mov rdx, [rsp+40] ; mov r8, [rsp+48] ; lea r9, [rsp+56] */
    x_byte(&c, 0x48); x_byte(&c, 0x8B); x_byte(&c, 0x54);
    x_byte(&c, 0x24); x_byte(&c, 40);
    x_byte(&c, 0x4C); x_byte(&c, 0x8B); x_byte(&c, 0x44);
    x_byte(&c, 0x24); x_byte(&c, 48);
    x_byte(&c, 0x4C); x_byte(&c, 0x8D); x_byte(&c, 0x4C);
    x_byte(&c, 0x24); x_byte(&c, 56);
    /* mov qword [rsp+32], 0 : the overlapped argument */
    x_byte(&c, 0x48); x_byte(&c, 0xC7); x_byte(&c, 0x44);
    x_byte(&c, 0x24); x_byte(&c, 32); x_u32(&c, 0);
    x_call_iat(&c, XIMP_WRITE_FILE);
    x_mov_rr(&c, X_RSP, X_RBP);
    x_pop(&c, X_RBP);
    x_ret(&c);

    /* Write to stdout: rcx buffer, rdx length. */
    x_set_label(&c, lbl_write);
    x_byte(&c, 0x41); x_byte(&c, 0xB8); x_u32(&c, (uint32_t)-11);
    x_jmp(&c, lbl_write_to);

    /* Trap helper: rcx message, rdx length. Write to stderr,
       exit 1. */
    x_set_label(&c, lbl_trap);
    x_byte(&c, 0x41); x_byte(&c, 0xB8); x_u32(&c, (uint32_t)-12);
    x_call(&c, lbl_write_to);
    x_mov_ri(&c, X_RAX, 1);
    x_exit_with(&c, X_RAX);

    /* Print int helper: rax value, decimal, no newline. Digits
       are built backwards in a stack buffer. INT64_MIN negates
       to itself, which read unsigned is the right magnitude. */
    x_set_label(&c, lbl_print_int);
    size_t pi_pos = x_new_label(&c);
    size_t pi_digits = x_new_label(&c);
    size_t pi_loop = x_new_label(&c);
    size_t pi_write = x_new_label(&c);
    x_push(&c, X_RBP);
    x_mov_rr(&c, X_RBP, X_RSP);
    x_byte(&c, 0x48); x_byte(&c, 0x83); x_byte(&c, 0xE4);
    x_byte(&c, 0xF0);                    /* and rsp, -16 */
    x_alu_ri(&c, 5, X_RSP, 80);
    x_lea_rsp(&c, X_RSI, 72);            /* cursor at buffer end */
    x_alu_ri(&c, 7, X_RAX, 0);           /* cmp rax, 0 */
    x_jcc(&c, XCC_GE, pi_pos);
    x_rex(&c, 1, 0, 0, 0); x_byte(&c, 0xF7);
    x_byte(&c, x_modrm(3, 3, X_RAX));    /* neg rax */
    x_byte(&c, 0x41); x_byte(&c, 0xB9); x_u32(&c, 1);
    x_jmp(&c, pi_digits);
    x_set_label(&c, pi_pos);
    x_byte(&c, 0x45); x_byte(&c, 0x31); x_byte(&c, 0xC9);
    x_set_label(&c, pi_digits);
    x_mov_ri(&c, X_R8, 10);
    x_set_label(&c, pi_loop);
    x_byte(&c, 0x31); x_byte(&c, 0xD2);  /* xor edx, edx */
    x_byte(&c, 0x49); x_byte(&c, 0xF7); x_byte(&c, 0xF0);
    /* div r8: quotient rax, remainder rdx */
    x_byte(&c, 0x80); x_byte(&c, 0xC2); x_byte(&c, 48);
    x_alu_ri(&c, 5, X_RSI, 1);
    x_byte(&c, 0x88); x_byte(&c, 0x16);  /* mov [rsi], dl */
    x_alu_rr(&c, 0x85, X_RAX, X_RAX);    /* test rax, rax */
    x_jcc(&c, XCC_NE, pi_loop);
    x_alu_ri(&c, 7, X_R9, 0);           /* cmp r9, 0 */
    x_jcc(&c, XCC_E, pi_write);
    x_alu_ri(&c, 5, X_RSI, 1);
    x_byte(&c, 0xC6); x_byte(&c, 0x06); x_byte(&c, 45);
    x_set_label(&c, pi_write);
    x_lea_rsp(&c, X_RDX, 72);
    x_alu_rr(&c, 0x29, X_RDX, X_RSI);    /* length */
    x_mov_rr(&c, X_RCX, X_RSI);
    x_call(&c, lbl_write);
    x_mov_rr(&c, X_RSP, X_RBP);
    x_pop(&c, X_RBP);
    x_ret(&c);

    /* Print float helper, only when PRINT_FLOAT is used, so
       programs without it keep their exact size and shape. */
    if (prog_uses_print_float(prog)) {
        x_emit_print_float(&c, lbl_print_float, lbl_write);
    }

    /* Heap runtime, only when the program uses heap types. */
    size_t shape_meta_label = DATA_FIXED_COUNT + string_count;
    size_t win_str_base = shape_meta_label + 1;
    if (uses_heap) {
        x_emit_heap(&c, lbl_trap_stub, heap, shape_meta_label,
                    uses_maps, io, uses_files, win, uses_window);
    }
    if (uses_io) {
        x_emit_io(&c, lbl_trap_stub, heap, io);
    } else if (prog_uses_gfx(prog)) {
        /* The graphics save helper references the file helpers.
           A program that saves declares the file effect, which
           brings the IO runtime above; without it those calls
           are dead code, pointed at a trap so every label is
           set and no import surface grows. */
        for (int i = 0; i < IO_COUNT; i++) {
            x_set_label(&c, io[i]);
            x_jmp(&c, lbl_trap_stub[TRAP_ASSERT]);
        }
    }
    if (prog_uses_gfx(prog)) {
        x_emit_gfx(&c, heap, io, gfx);
    }
    if (uses_window) {
        x_emit_window_windows(&c, heap, win, win_str_base);
    }

    /* One numeric function per Machina function. Internal calling
       convention: arguments in rcx, rdx, r8, r9, r10, r11, rsi,
       rdi; result in rax. This is our own convention between
       Machina functions; only Windows system calls follow the Windows
       ABI, and those happen inside the helpers above. */
    static const int arg_regs[8] = { X_RCX, X_RDX, X_R8, X_R9,
                                     X_R10, X_R11, X_RSI, X_RDI };
    size_t string_seen = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        int slots = fn->total_slots;
        int depth_cap = fn->max_depth + 8;
        int frame = (slots + depth_cap + 4) * 8;
        frame = (frame + 15) & ~15;
        x_set_label(&c, lbl_fn[i]);
        x_push(&c, X_RBP);
        x_mov_rr(&c, X_RBP, X_RSP);
        x_push(&c, X_RBX);
        x_push(&c, X_R12);
        x_push(&c, X_R13);
        x_push(&c, X_R14);
        x_alu_ri(&c, 5, X_RSP, frame);
        x_mov_rr(&c, X_R13, X_RSP);
        x_lea_rsp(&c, X_RBX, slots * 8);
        x_mov_ri(&c, X_R12, 0);
        for (int p = 0; p < fn->param_count; p++) {
            x_store_local(&c, arg_regs[p], (uint64_t)p * 8);
        }
        /* Heap locals start null, so storing over a slot frees
           the old value or nothing, never frame garbage. */
        if (fn->slot_types) {
            for (int s = fn->param_count; s < fn->total_slots; s++) {
                if (is_native_heap(fn->slot_types[s])) {
                    x_zero_local(&c, (uint64_t)s * 8);
                }
            }
        }
        /* Stack types from the shared propagation, which
           uses checker-proved slot types for LOAD. */
        size_t n = fn->instr_count;
        int *depths = xmalloc(n * sizeof(int));
        uint8_t *types = xcalloc(n * (size_t)depth_cap, 1);
        propagate_stack_types(prog, fn, depth_cap, depths,
                              types);
        for (size_t pc = 0; pc < n; pc++) {
            Instr *in = &fn->instrs[pc];
            int d = depths[pc] < 0 ? 0 : depths[pc];
            uint8_t *cur = types + pc * (size_t)depth_cap;
            int top = d > 0 ? cur[d - 1] : T_INT;
            int second = d > 1 ? cur[d - 2] : T_INT;
            (void)second;
            x_set_label(&c, lbl_instr[i][pc]);
            switch (in->op) {
                case OP_PUSH_INT:
                    x_mov_ri(&c, X_RAX, in->ops[0]
                        ? (uint64_t)(-(int64_t)in->ops[1])
                        : in->ops[1]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_PUSH_FLOAT: {
                    double v = (double)in->ops[1];
                    for (uint64_t k = 0; k < in->ops[2]; k++) v /= 10.0;
                    if (in->ops[0]) v = -v;
                    uint64_t bits;
                    memcpy(&bits, &v, 8);
                    x_mov_ri(&c, X_RAX, bits);
                    x_push_val(&c, X_RAX);
                    break;
                }
                case OP_PUSH_BOOL:
                    x_mov_ri(&c, X_RAX, in->ops[0]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_PUSH_STRING: {
                    /* Heap copy of the literal: the program owns
                       it and frees it exactly once. */
                    size_t byte_len = 0;
                    for (size_t k = 0; k < in->str_len; k++) {
                        uint64_t cp = in->str[k];
                        byte_len += cp < 0x80 ? 1 : cp < 0x800 ? 2
                                    : cp < 0x10000 ? 3 : 4;
                    }
                    x_lea_data(&c, X_RCX,
                               string_label[string_seen++]);
                    x_mov_ri(&c, X_RDX, byte_len);
                    x_mov_ri(&c, X_R8, in->str_len);
                    x_call(&c, heap[HEAP_STR_FROM]);
                    x_push_val(&c, X_RAX);
                    break;
                }
                case OP_POP:
                    if (is_native_heap(top)) {
                        x_pop_val(&c, X_RCX);
                        x_call(&c, heap[HEAP_DROP]);
                    } else {
                        x_alu_ri(&c, 5, X_R12, 1);
                    }
                    break;
                case OP_CLONE:
                    x_top_val(&c, X_RCX);
                    x_mov_ri(&c, X_RDX, (uint64_t)top);
                    x_call(&c, heap[HEAP_CLONE]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_DUP:
                    x_top_val(&c, X_RAX);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_SWAP:
                    x_mov_rr(&c, X_R10, X_R12);
                    x_alu_ri(&c, 5, X_R10, 1);
                    x_load_stack(&c, X_RAX, X_R10);
                    x_mov_rr(&c, X_R11, X_R12);
                    x_alu_ri(&c, 5, X_R11, 2);
                    x_load_stack(&c, X_RCX, X_R11);
                    x_store_stack(&c, X_RCX, X_R10);
                    x_store_stack(&c, X_RAX, X_R11);
                    break;
                case OP_ADD: case OP_SUB: case OP_MUL:
                case OP_DIV: case OP_MOD:
                    x_pop_val(&c, X_RCX);
                    x_top_val(&c, X_RAX);
                    if (top == T_FLOAT && in->op == OP_MOD) {
                        /* The checker rejects float MOD (E141), so
                           this is unreachable in a checked program.
                           Trap rather than silently divide. */
                        x_jmp(&c, lbl_trap_stub[TRAP_ASSERT]);
                    } else if (top == T_FLOAT) {
                        uint8_t op = in->op == OP_ADD ? 0x58 :
                            in->op == OP_SUB ? 0x5C :
                            in->op == OP_MUL ? 0x59 : 0x5E;
                        /* movq xmm0, rax ; movq xmm1, rcx */
                        x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0x0F); x_byte(&c, 0x6E);
                        x_byte(&c, x_modrm(3, 0, X_RAX));
                        x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0x0F); x_byte(&c, 0x6E);
                        x_byte(&c, x_modrm(3, 1, X_RCX));
                        /* addsd/subsd/mulsd/divsd xmm0, xmm1 */
                        x_byte(&c, 0xF2); x_byte(&c, 0x0F);
                        x_byte(&c, op); x_byte(&c, 0xC1);
                        /* movq rax, xmm0 */
                        x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0x0F); x_byte(&c, 0x7E);
                        x_byte(&c, x_modrm(3, 0, X_RAX));
                    } else if (in->op == OP_ADD) {
                        x_alu_rr(&c, 0x01, X_RAX, X_RCX);
                        x_jcc(&c, XCC_O, lbl_trap_stub[0]);
                    } else if (in->op == OP_SUB) {
                        x_alu_rr(&c, 0x29, X_RAX, X_RCX);
                        x_jcc(&c, XCC_O, lbl_trap_stub[0]);
                    } else if (in->op == OP_MUL) {
                        x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0x0F); x_byte(&c, 0xAF);
                        x_byte(&c, x_modrm(3, X_RAX, X_RCX));
                        x_jcc(&c, XCC_O, lbl_trap_stub[0]);
                    } else {
                        x_alu_ri(&c, 7, X_RCX, 0);
                        x_jcc(&c, XCC_E, lbl_trap_stub[1]);
                        size_t ok = x_new_label(&c);
                        x_alu_ri(&c, 7, X_RCX, -1);
                        x_jcc(&c, XCC_NE, ok);
                        x_mov_ri(&c, X_RDX,
                                 0x8000000000000000ULL);
                        x_alu_rr(&c, 0x39, X_RAX, X_RDX);
                        x_jcc(&c, XCC_E, lbl_trap_stub[0]);
                        x_set_label(&c, ok);
                        x_byte(&c, 0x48); x_byte(&c, 0x99);
                        /* cqo */
                        x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0xF7);
                        x_byte(&c, x_modrm(3, 7, X_RCX));
                        /* idiv rcx */
                        if (in->op == OP_MOD) {
                            x_mov_rr(&c, X_RAX, X_RDX);
                        }
                    }
                    x_store_top(&c, X_RAX);
                    break;
                case OP_NEG:
                    x_top_val(&c, X_RAX);
                    if (top == T_FLOAT) {
                        x_mov_ri(&c, X_RCX,
                                 0x8000000000000000ULL);
                        x_alu_rr(&c, 0x31, X_RAX, X_RCX);
                    } else {
                        x_mov_ri(&c, X_RCX,
                                 0x8000000000000000ULL);
                        x_alu_rr(&c, 0x39, X_RAX, X_RCX);
                        x_jcc(&c, XCC_E, lbl_trap_stub[0]);
                        x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0xF7);
                        x_byte(&c, x_modrm(3, 3, X_RAX));
                    }
                    x_store_top(&c, X_RAX);
                    break;
                case OP_EQ: case OP_NE: case OP_LT: case OP_LE:
                case OP_GT: case OP_GE: {
                    if (top == T_STRING) {
                        /* String equality compares bytes, then
                           frees both owners exactly once. */
                        x_load_at(&c, X_RCX, 2);
                        x_load_at(&c, X_RDX, 1);
                        x_call(&c, heap[HEAP_STR_EQ]);
                        if (in->op == OP_NE) {
                            x_alu_ri(&c, 6, X_RAX, 1);
                        }
                        x_push(&c, X_RAX);
                        x_load_at(&c, X_RCX, 2);
                        x_call(&c, heap[HEAP_DROP]);
                        x_load_at(&c, X_RCX, 1);
                        x_call(&c, heap[HEAP_DROP]);
                        x_pop(&c, X_RAX);
                        x_alu_ri(&c, 5, X_R12, 1);
                        x_store_top(&c, X_RAX);
                        break;
                    }
                    x_pop_val(&c, X_RCX);
                    x_top_val(&c, X_RAX);
                    if (top == T_FLOAT) {
                        /* comisd sets EFLAGS like an unsigned
                           compare, with PF set when unordered.
                           Ordered results must mask NaN out to
                           match the interpreter. */
                        x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0x0F); x_byte(&c, 0x6E);
                        x_byte(&c, x_modrm(3, 0, X_RAX));
                        x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                        x_byte(&c, 0x0F); x_byte(&c, 0x6E);
                        x_byte(&c, x_modrm(3, 1, X_RCX));
                        x_byte(&c, 0x66); x_byte(&c, 0x0F);
                        x_byte(&c, 0x2F); x_byte(&c, 0xC1);
                        int cond = in->op == OP_EQ ? XCC_E :
                            in->op == OP_NE ? XCC_NE :
                            in->op == OP_LT ? XCC_B :
                            in->op == OP_LE ? XCC_BE :
                            in->op == OP_GT ? XCC_A : XCC_AE;
                        x_setcc(&c, cond, X_RAX);
                        if (in->op == OP_EQ || in->op == OP_LT ||
                            in->op == OP_LE) {
                            x_setcc(&c, XCC_NP, X_RCX);
                            x_alu_rr(&c, 0x21, X_RAX, X_RCX);
                        } else if (in->op == OP_NE) {
                            x_setcc(&c, XCC_P, X_RCX);
                            x_alu_rr(&c, 0x09, X_RAX, X_RCX);
                        }
                    } else {
                        x_alu_rr(&c, 0x39, X_RAX, X_RCX);
                        int cond = in->op == OP_EQ ? XCC_E :
                            in->op == OP_NE ? XCC_NE :
                            in->op == OP_LT ? XCC_L :
                            in->op == OP_LE ? XCC_LE :
                            in->op == OP_GT ? XCC_G : XCC_GE;
                        x_setcc(&c, cond, X_RAX);
                    }
                    x_store_top(&c, X_RAX);
                    break;
                }
                case OP_AND: case OP_OR:
                    x_pop_val(&c, X_RCX);
                    x_top_val(&c, X_RAX);
                    x_alu_rr(&c, in->op == OP_AND ? 0x21 : 0x09,
                             X_RAX, X_RCX);
                    x_alu_ri(&c, 4, X_RAX, 1);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_NOT:
                    x_top_val(&c, X_RAX);
                    x_alu_ri(&c, 6, X_RAX, 1);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_LOAD: {
                    x_load_local(&c, X_RAX, in->ops[0] * 8);
                    x_push_val(&c, X_RAX);
                    int slot_type = fn->slot_types &&
                        in->ops[0] < (uint64_t)fn->total_slots
                        ? fn->slot_types[in->ops[0]] : T_INT;
                    if (is_native_heap(slot_type)) {
                        /* Move: the slot no longer owns it. */
                        x_zero_local(&c, in->ops[0] * 8);
                    }
                    break;
                }
                case OP_STORE: {
                    x_pop_val(&c, X_RAX);
                    int slot_type = fn->slot_types &&
                        in->ops[0] < (uint64_t)fn->total_slots
                        ? fn->slot_types[in->ops[0]] : T_INT;
                    if (is_native_heap(slot_type)) {
                        /* Storing over a held value frees the old
                           owner first, like the interpreter. */
                        x_push(&c, X_RAX);
                        x_load_local(&c, X_RCX, in->ops[0] * 8);
                        x_call(&c, heap[HEAP_DROP]);
                        x_pop(&c, X_RAX);
                    }
                    x_store_local(&c, X_RAX, in->ops[0] * 8);
                    break;
                }
                case OP_DROP_LOCAL: {
                    int slot_type = fn->slot_types &&
                        in->ops[0] < (uint64_t)fn->total_slots
                        ? fn->slot_types[in->ops[0]] : T_INT;
                    if (is_native_heap(slot_type)) {
                        x_load_local(&c, X_RCX, in->ops[0] * 8);
                        x_call(&c, heap[HEAP_DROP]);
                    }
                    x_zero_local(&c, in->ops[0] * 8);
                    break;
                }
                case OP_JMP:
                    x_jmp(&c, lbl_instr[i][in->ops[0]]);
                    break;
                case OP_JMP_IF_FALSE:
                    x_pop_val(&c, X_RAX);
                    x_alu_ri(&c, 7, X_RAX, 0);
                    x_jcc(&c, XCC_E, lbl_instr[i][in->ops[0]]);
                    break;
                case OP_CALL: {
                    Function *callee =
                        find_function(prog, in->ops[0]);
                    int argc_ = (int)in->ops[1];
                    size_t callee_index =
                        (size_t)(callee - prog->funcs);
                    for (int k = 0; k < argc_; k++) {
                        x_mov_rr(&c, X_RAX, X_R12);
                        x_alu_ri(&c, 5, X_RAX, argc_ - k);
                        x_load_stack(&c, arg_regs[k], X_RAX);
                    }
                    x_alu_ri(&c, 5, X_R12, argc_);
                    x_call(&c, lbl_fn[callee_index]);
                    if (callee->return_type != T_VOID) {
                        x_push_val(&c, X_RAX);
                    }
                    break;
                }
                case OP_RETURN:
                    if (fn->return_type != T_VOID) {
                        x_top_val(&c, X_RAX);
                    } else {
                        x_mov_ri(&c, X_RAX, 0);
                    }
                    x_alu_ri(&c, 0, X_RSP, frame);
                    x_pop(&c, X_R14);
                    x_pop(&c, X_R13);
                    x_pop(&c, X_R12);
                    x_pop(&c, X_RBX);
                    x_pop(&c, X_RBP);
                    x_ret(&c);
                    break;
                case OP_HALT:
                    x_mov_ri(&c, X_RAX, 0);
                    x_exit_with(&c, X_RAX);
                    break;
                case OP_PRINT_INT:
                    x_pop_val(&c, X_RAX);
                    x_call(&c, lbl_print_int);
                    break;
                case OP_PRINT_FLOAT:
                    x_pop_val(&c, X_RAX);
                    x_call(&c, lbl_print_float);
                    break;
                case OP_PRINT_BOOL: {
                    size_t is_false = x_new_label(&c);
                    size_t done = x_new_label(&c);
                    x_pop_val(&c, X_RAX);
                    x_alu_ri(&c, 7, X_RAX, 0);
                    x_jcc(&c, XCC_E, is_false);
                    x_lea_data(&c, X_RCX, DATA_TRUE);
                    x_mov_ri(&c, X_RDX, 4);
                    x_jmp(&c, done);
                    x_set_label(&c, is_false);
                    x_lea_data(&c, X_RCX, DATA_FALSE);
                    x_mov_ri(&c, X_RDX, 5);
                    x_set_label(&c, done);
                    x_call(&c, lbl_write);
                    break;
                }
                case OP_PRINT_STRING:
                    /* Borrowed: print byte_len bytes from the heap
                       object, owner stays on the stack. Embedded
                       zero codepoints print too. */
                    x_top_val(&c, X_RCX);
                    x_load_mem(&c, X_RDX, X_RCX, 0);
                    x_lea_mem(&c, X_RCX, X_RCX, 32);
                    x_call(&c, lbl_write);
                    break;
                case OP_PRINT_NEWLINE:
                    x_lea_data(&c, X_RCX, DATA_NEWLINE);
                    x_mov_ri(&c, X_RDX, 1);
                    x_call(&c, lbl_write);
                    break;
                case OP_INT_TO_FLOAT:
                    x_top_val(&c, X_RAX);
                    /* cvtsi2sd xmm0, rax ; movq rax, xmm0 */
                    x_byte(&c, 0xF2); x_rex(&c, 1, 0, 0, 0);
                    x_byte(&c, 0x0F); x_byte(&c, 0x2A);
                    x_byte(&c, x_modrm(3, 0, X_RAX));
                    x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                    x_byte(&c, 0x0F); x_byte(&c, 0x7E);
                    x_byte(&c, x_modrm(3, 0, X_RAX));
                    x_store_top(&c, X_RAX);
                    break;
                case OP_FLOAT_TO_INT:
                    x_top_val(&c, X_RAX);
                    /* movq xmm0, rax ; cvttsd2si rax, xmm0.
                       Out of range gives the x86 indefinite
                       value; the interpreter and ARM64 differ
                       there, noted in SECURITY.md. */
                    x_byte(&c, 0x66); x_rex(&c, 1, 0, 0, 0);
                    x_byte(&c, 0x0F); x_byte(&c, 0x6E);
                    x_byte(&c, x_modrm(3, 0, X_RAX));
                    x_byte(&c, 0xF2); x_rex(&c, 1, 0, 0, 0);
                    x_byte(&c, 0x0F); x_byte(&c, 0x2C);
                    x_byte(&c, x_modrm(3, X_RAX, 0));
                    x_store_top(&c, X_RAX);
                    break;
                case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE: {
                    size_t stub = in->op == OP_ASSERT
                        ? lbl_trap_stub[2] : in->op == OP_REQUIRE
                        ? lbl_trap_stub[3] : lbl_trap_stub[4];
                    x_pop_val(&c, X_RAX);
                    x_alu_ri(&c, 7, X_RAX, 0);
                    x_jcc(&c, XCC_E, stub);
                    break;
                }
                case OP_REFINE_RANGE: case OP_CHECK_RANGE: {
                    uint64_t lo = in->ops[0]
                        ? (uint64_t)(-(int64_t)in->ops[1])
                        : in->ops[1];
                    uint64_t hi = in->ops[2]
                        ? (uint64_t)(-(int64_t)in->ops[3])
                        : in->ops[3];
                    x_top_val(&c, X_RAX);
                    x_mov_ri(&c, X_RCX, lo);
                    x_alu_rr(&c, 0x39, X_RAX, X_RCX);
                    if (in->op == OP_REFINE_RANGE) {
                        x_jcc(&c, XCC_L, lbl_trap_stub[5]);
                        x_mov_ri(&c, X_RCX, hi);
                        x_alu_rr(&c, 0x39, X_RAX, X_RCX);
                        x_jcc(&c, XCC_G, lbl_trap_stub[5]);
                    } else {
                        x_setcc(&c, XCC_GE, X_RDX);
                        x_mov_ri(&c, X_RCX, hi);
                        x_alu_rr(&c, 0x39, X_RAX, X_RCX);
                        x_setcc(&c, XCC_LE, X_RAX);
                        x_alu_rr(&c, 0x21, X_RAX, X_RDX);
                        x_push_val(&c, X_RAX);
                    }
                    break;
                }
                case OP_ARRAY_NEW: case OP_FARRAY_NEW:
                    x_top_val(&c, X_RCX);
                    x_mov_ri(&c, X_RDX, in->op == OP_ARRAY_NEW
                                 ? T_ARRAY : T_FARRAY);
                    x_call(&c, heap[HEAP_ARRAY_NEW]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_ARRAY_GET: case OP_FARRAY_GET:
                    /* Borrow: array stays below the result. */
                    x_load_at(&c, X_RCX, 1);    /* index */
                    x_load_at(&c, X_RDX, 2);    /* array */
                    x_load_mem(&c, X_R8, X_RDX, 0);
                    x_alu_rr(&c, 0x39, X_RCX, X_R8);
                    x_jcc(&c, XCC_AE,
                          lbl_trap_stub[TRAP_ARRAY_INDEX]);
                    x_shl_imm(&c, X_RCX, 3);
                    x_lea_mem(&c, X_RDX, X_RDX, 32);
                    x_alu_rr(&c, 0x01, X_RDX, X_RCX);
                    x_load_mem(&c, X_RAX, X_RDX, 0);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_ARRAY_SET: case OP_FARRAY_SET:
                    x_load_at(&c, X_RAX, 1);    /* value */
                    x_load_at(&c, X_RCX, 2);    /* index */
                    x_load_at(&c, X_RDX, 3);    /* array */
                    x_load_mem(&c, X_R8, X_RDX, 0);
                    x_alu_rr(&c, 0x39, X_RCX, X_R8);
                    x_jcc(&c, XCC_AE,
                          lbl_trap_stub[TRAP_ARRAY_INDEX]);
                    x_shl_imm(&c, X_RCX, 3);
                    x_lea_mem(&c, X_RDX, X_RDX, 32);
                    x_alu_rr(&c, 0x01, X_RDX, X_RCX);
                    x_store_mem(&c, X_RAX, X_RDX, 0);
                    x_alu_ri(&c, 5, X_R12, 2);
                    break;
                case OP_ARRAY_LEN: case OP_FARRAY_LEN:
                case OP_STRING_LEN: {
                    x_top_val(&c, X_RAX);
                    int off = in->op == OP_STRING_LEN ? 16 : 0;
                    x_load_mem(&c, X_RAX, X_RAX, off);
                    x_push_val(&c, X_RAX);
                    break;
                }
                case OP_STRING_GET:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_STRING_GET]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_STRING_CONCAT:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_CONCAT]);
                    x_alu_ri(&c, 5, X_R12, 1);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_STRING_PUSH:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_STR_PUSH]);
                    x_alu_ri(&c, 5, X_R12, 1);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_INT_TO_STRING:
                    x_top_val(&c, X_RCX);
                    x_call(&c, heap[HEAP_INT_STR]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_BUILDER_NEW:
                    x_top_val(&c, X_RCX);
                    x_call(&c, heap[HEAP_BUILDER_NEW]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_BUILDER_PUSH_STRING:
                    /* Both stay; builder slot gets the possibly
                       moved builder pointer back. */
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_BUILDER_PUSH_STR]);
                    x_store_at(&c, X_RAX, 2);
                    break;
                case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[in->op == OP_BUILDER_PUSH_INT
                                    ? HEAP_BUILDER_PUSH_INT
                                    : HEAP_BUILDER_PUSH_CP]);
                    x_alu_ri(&c, 5, X_R12, 1);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_BUILDER_FINISH:
                    /* Same allocation becomes the string. */
                    x_top_val(&c, X_RAX);
                    x_load_mem(&c, X_RCX, X_RAX, 0);
                    x_store_mem(&c, X_RCX, X_RAX, 8);
                    x_mov_ri(&c, X_RCX, T_STRING);
                    x_store_mem(&c, X_RCX, X_RAX, 24);
                    break;
                case OP_ARRAY_PUSH: case OP_FARRAY_PUSH:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_ARRAY_PUSH]);
                    x_alu_ri(&c, 5, X_R12, 1);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_ARRAY_POP: case OP_FARRAY_POP: {
                    /* Borrow: array stays below value and ok. */
                    size_t pop_empty = x_new_label(&c);
                    size_t pop_done = x_new_label(&c);
                    x_top_val(&c, X_RDX);
                    x_load_mem(&c, X_RCX, X_RDX, 0);
                    x_alu_rr(&c, 0x85, X_RCX, X_RCX);
                    x_jcc(&c, XCC_E, pop_empty);
                    x_alu_ri(&c, 5, X_RCX, 1);
                    x_store_mem(&c, X_RCX, X_RDX, 0);
                    x_shl_imm(&c, X_RCX, 3);
                    x_lea_mem(&c, X_RDX, X_RDX, 32);
                    x_alu_rr(&c, 0x01, X_RDX, X_RCX);
                    x_load_mem(&c, X_RAX, X_RDX, 0);
                    x_push_val(&c, X_RAX);
                    x_mov_ri(&c, X_RAX, 1);
                    x_push_val(&c, X_RAX);
                    x_jmp(&c, pop_done);
                    x_set_label(&c, pop_empty);
                    x_mov_ri(&c, X_RAX, 0);
                    x_push_val(&c, X_RAX);
                    x_push_val(&c, X_RAX);
                    x_set_label(&c, pop_done);
                    break;
                }
                case OP_ARRAY_SORT:
                    x_top_val(&c, X_RCX);
                    x_call(&c, heap[HEAP_ARRAY_SORT]);
                    break;
                case OP_RECORD_NEW: {
                    Shape *shape = find_shape(prog, in->ops[0]);
                    int shape_index =
                        (int)(shape - prog->shapes);
                    int fc = shape->field_count;
                    x_mov_ri(&c, X_R8, 1);
                    for (int f = 0; f < fc; f++) {
                        if (shape->field_types[f] <
                                RECORD_TYPE_BASE) {
                            continue;
                        }
                        x_load_at(&c, X_RAX, fc - f);
                        x_load_mem(&c, X_RCX, X_RAX, 16);
                        x_alu_ri(&c, 0, X_RCX, 1);
                        x_alu_rr(&c, 0x39, X_R8, X_RCX);
                        size_t keep = x_new_label(&c);
                        x_jcc(&c, XCC_GE, keep);
                        x_mov_rr(&c, X_R8, X_RCX);
                        x_set_label(&c, keep);
                    }
                    x_alu_ri(&c, 7, X_R8, 256);
                    x_jcc(&c, XCC_G,
                          lbl_trap_stub[TRAP_RECORD_DEPTH]);
                    x_push(&c, X_R8);
                    x_mov_ri(&c, X_RCX, 32 + fc * 8);
                    x_call(&c, heap[HEAP_ALLOC]);
                    x_pop(&c, X_R8);
                    for (int f = 0; f < fc; f++) {
                        x_load_at(&c, X_RCX, fc - f);
                        x_store_mem(&c, X_RCX, X_RAX,
                                    32 + f * 8);
                    }
                    x_mov_ri(&c, X_RDX, fc);
                    x_store_mem(&c, X_RDX, X_RAX, 0);
                    x_store_mem(&c, X_RDX, X_RAX, 8);
                    x_store_mem(&c, X_R8, X_RAX, 16);
                    x_mov_ri(&c, X_RDX,
                             RECORD_TYPE_BASE + shape_index);
                    x_store_mem(&c, X_RDX, X_RAX, 24);
                    if (fc > 1) x_alu_ri(&c, 5, X_R12, fc - 1);
                    x_store_top(&c, X_RAX);
                    break;
                }
                case OP_RECORD_GET:
                    x_top_val(&c, X_RAX);
                    x_load_mem(&c, X_RAX, X_RAX,
                               32 + (int)in->ops[0] * 8);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_RECORD_SET: {
                    Shape *shape =
                        &prog->shapes[second - RECORD_TYPE_BASE];
                    if (is_native_heap(
                            shape->field_types[in->ops[0]])) {
                        x_load_at(&c, X_RAX, 2);
                        x_load_mem(&c, X_RCX, X_RAX,
                                   32 + (int)in->ops[0] * 8);
                        x_call(&c, heap[HEAP_DROP]);
                    }
                    x_load_at(&c, X_RAX, 2);
                    x_load_at(&c, X_RCX, 1);
                    x_store_mem(&c, X_RCX, X_RAX,
                                32 + (int)in->ops[0] * 8);
                    x_alu_ri(&c, 5, X_R12, 1);
                    break;
                }
                case OP_RECORD_SPLIT: {
                    Shape *shape =
                        &prog->shapes[top - RECORD_TYPE_BASE];
                    int fc = shape->field_count;
                    x_top_val(&c, X_RAX);
                    for (int f = 0; f < fc; f++) {
                        x_load_mem(&c, X_RCX, X_RAX, 32 + f * 8);
                        if (f == 0) x_store_top(&c, X_RCX);
                        else x_push_val(&c, X_RCX);
                    }
                    x_mov_rr(&c, X_RCX, X_RAX);
                    x_call(&c, heap[HEAP_FREE]);
                    break;
                }
                case OP_MAP_NEW:
                    x_top_val(&c, X_RCX);
                    x_call(&c, heap[HEAP_MAP_NEW]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_MAP_PUT:
                    x_load_at(&c, X_RCX, 3);
                    x_load_at(&c, X_RDX, 2);
                    x_load_at(&c, X_R8, 1);
                    x_call(&c, heap[HEAP_MAP_PUT]);
                    x_store_at(&c, X_RDX, 3);
                    x_store_at(&c, X_RAX, 1);
                    break;
                case OP_MAP_GET:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_MAP_GET]);
                    x_push_val(&c, X_RAX);
                    x_push_val(&c, X_RDX);
                    break;
                case OP_MAP_REMOVE:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, heap[HEAP_MAP_REMOVE]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_MAP_LEN:
                    x_top_val(&c, X_RAX);
                    x_load_mem(&c, X_RAX, X_RAX, 0);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_CLOCK_MS:
                    x_call(&c, io[IO_CLOCK]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_RANDOM_INT:
                    x_top_val(&c, X_RCX);
                    x_call(&c, io[IO_RANDOM]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_READ_LINE:
                    x_mov_ri(&c, X_RCX, 0);
                    x_call(&c, io[IO_READ_STDIN]);
                    x_push_val(&c, X_RAX);
                    x_push_val(&c, X_RDX);
                    break;
                case OP_READ_INT:
                    x_call(&c, io[IO_READ_INT]);
                    x_push_val(&c, X_RAX);
                    x_push_val(&c, X_RDX);
                    break;
                case OP_FILE_OPEN:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, io[IO_FILE_OPEN]);
                    x_store_at(&c, X_RAX, 2);
                    x_store_at(&c, X_RDX, 1);
                    break;
                case OP_FILE_READ_LINE:
                    x_top_val(&c, X_RCX);
                    x_call(&c, io[IO_FILE_READ]);
                    x_push_val(&c, X_RAX);
                    x_push_val(&c, X_RDX);
                    break;
                case OP_FILE_WRITE_STRING:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, io[IO_FILE_WRITE]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_FILE_CLOSE:
                    x_top_val(&c, X_RCX);
                    x_call(&c, io[IO_FILE_CLOSE]);
                    x_store_top(&c, X_RAX);
                    break;

                case OP_GFX_NEW: case OP_GFX_CLEAR: case OP_GFX_SET:
                case OP_GFX_RECT: case OP_GFX_LINE: case OP_GFX_DISC:
                case OP_GFX_GET: case OP_GFX_SAVE_PPM:
                case OP_GFX_BLIT: {
                    static const int gfx_arg_regs[6] = {
                        X_RCX, X_RDX, X_R8, X_R9, X_R10, X_R11
                    };
                    int nargs = in->op == OP_GFX_NEW ||
                                in->op == OP_GFX_CLEAR ||
                                in->op == OP_GFX_SAVE_PPM ? 2 :
                                in->op == OP_GFX_GET ? 3 :
                                in->op == OP_GFX_SET ||
                                in->op == OP_GFX_BLIT ? 4 :
                                in->op == OP_GFX_DISC ? 5 : 6;
                    for (int k = 0; k < nargs; k++) {
                        x_load_at(&c, gfx_arg_regs[k], nargs - k);
                    }
                    x_call(&c, gfx[in->op == OP_GFX_NEW ? GFX_NEW :
                                   in->op == OP_GFX_CLEAR ? GFX_CLEAR :
                                   in->op == OP_GFX_SET ? GFX_PUT :
                                   in->op == OP_GFX_RECT ? GFX_RECT :
                                   in->op == OP_GFX_LINE ? GFX_LINE :
                                   in->op == OP_GFX_DISC ? GFX_DISC :
                                   in->op == OP_GFX_GET ? GFX_GET :
                                   in->op == OP_GFX_SAVE_PPM ? GFX_SAVE :
                                   GFX_BLIT]);
                    if (in->op == OP_GFX_NEW) {
                        x_store_at(&c, X_RAX, 2);
                        x_store_at(&c, X_RDX, 1);
                    } else if (in->op == OP_GFX_GET) {
                        x_store_at(&c, X_RAX, 2);
                        x_alu_ri(&c, 5, X_R12, 1);
                    } else if (in->op == OP_GFX_SAVE_PPM) {
                        x_push_val(&c, X_RAX);
                    } else {
                        int drop = in->op == OP_GFX_CLEAR ? 1 :
                                   in->op == OP_GFX_BLIT ? 2 :
                                   in->op == OP_GFX_SET ? 3 :
                                   in->op == OP_GFX_DISC ? 4 : 5;
                        x_alu_ri(&c, 5, X_R12, drop);
                    }
                    break;
                }
                case OP_GFX_WIDTH: case OP_GFX_HEIGHT:
                    x_top_val(&c, X_RAX);
                    x_load_mem(&c, X_RAX, X_RAX,
                               in->op == OP_GFX_WIDTH ? 8 : 16);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_GFX_WINDOW_OPEN:
                    /* Title stays; width and height slots become
                       window and ok. */
                    x_load_at(&c, X_RCX, 3);
                    x_load_at(&c, X_RDX, 2);
                    x_load_at(&c, X_R8, 1);
                    x_call(&c, win[XWIN_OPEN]);
                    x_store_at(&c, X_RAX, 2);
                    x_store_at(&c, X_RDX, 1);
                    break;
                case OP_GFX_PRESENT:
                    x_load_at(&c, X_RCX, 2);
                    x_load_at(&c, X_RDX, 1);
                    x_call(&c, win[XWIN_PRESENT]);
                    x_push_val(&c, X_RAX);
                    break;
                case OP_GFX_POLL_KEY:
                    x_top_val(&c, X_RCX);
                    x_call(&c, win[XWIN_POLL]);
                    x_push_val(&c, X_RAX);
                    x_push_val(&c, X_RDX);
                    break;
                case OP_GFX_WINDOW_CLOSE:
                    x_top_val(&c, X_RCX);
                    x_call(&c, win[XWIN_CLOSE]);
                    x_store_top(&c, X_RAX);
                    break;
                case OP_GFX_SLEEP_MS:
                    x_top_val(&c, X_RCX);
                    x_call(&c, win[XWIN_SLEEP]);
                    x_alu_ri(&c, 5, X_R12, 1);
                    break;
                default:
                    break;
            }
        }
        free(depths); free(types);
        /* Fall-off-the-end return, like the ARM64 emitter. */
        x_mov_ri(&c, X_RAX, 0);
        x_alu_ri(&c, 0, X_RSP, frame);
        x_pop(&c, X_R14);
        x_pop(&c, X_R13);
        x_pop(&c, X_R12);
        x_pop(&c, X_RBX);
        x_pop(&c, X_RBP);
        x_ret(&c);
    }

    /* Trap stubs: load message and length, branch to trap. */
    for (int i = 0; i < TRAP_COUNT; i++) {
        x_set_label(&c, lbl_trap_stub[i]);
        x_lea_data(&c, X_RCX, DATA_MSG_OVERFLOW + (size_t)i);
        x_mov_ri(&c, X_RDX,
                 strlen(bin_messages[DATA_MSG_OVERFLOW + i]));
        x_jmp(&c, lbl_trap);
    }

    /* Data bytes: fixed strings, then program string literals. */
    size_t data_cap = 256, data_len = 0;
    uint8_t *data = xmalloc(data_cap);
    size_t data_total = DATA_FIXED_COUNT + string_count + 1 +
                        (uses_window ? 1 : 0);
    size_t *data_offset = xmalloc(data_total * sizeof(size_t));
    #define XDATA_PUSH(byte) do { \
        if (data_len == data_cap) { \
            data_cap *= 2; data = xrealloc(data, data_cap); \
        } \
        data[data_len++] = (uint8_t)(byte); \
    } while (0)
    for (int i = 0; i < DATA_FIXED_COUNT; i++) {
        data_offset[i] = data_len;
        for (const char *p = bin_messages[i]; *p; p++) {
            XDATA_PUSH(*p);
        }
        XDATA_PUSH(0);
    }
    size_t string_index = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            if (in->op != OP_PUSH_STRING) continue;
            data_offset[DATA_FIXED_COUNT + string_index++] =
                data_len;
            for (size_t k = 0; k < in->str_len; k++) {
                char buf[8];
                int len = encode_utf8(in->str[k], buf);
                for (int j = 0; j < len; j++) XDATA_PUSH(buf[j]);
            }
            XDATA_PUSH(0);
        }
    }
    /* Shape metadata after strings, aligned: 72 bytes per shape,
       field count byte, then field type bytes. */
    while (data_len % 8 != 0) XDATA_PUSH(0);
    data_offset[shape_meta_label] = data_len;
    for (size_t i = 0; i < prog->shape_count; i++) {
        Shape *shape = &prog->shapes[i];
        XDATA_PUSH(shape->field_count);
        for (int f = 0; f < 64; f++) {
            XDATA_PUSH(f < shape->field_count
                           ? shape->field_types[f] : 0);
        }
        for (int f = 0; f < 7; f++) XDATA_PUSH(0);
    }
    /* Window class name, wide, only in window programs. */
    if (uses_window) {
        data_offset[win_str_base] = data_len;
        const char *cls = "MachinaWindow";
        for (const char *p = cls; *p; p++) {
            XDATA_PUSH(*p);
            XDATA_PUSH(0);
        }
        XDATA_PUSH(0);
        XDATA_PUSH(0);
    }
    #undef XDATA_PUSH

    /* PE32+ layout. Headers in the first 512 bytes, then .text,
       .rdata (imports first, then strings), and .reloc. Section
       alignment 4096, file alignment 512, the smallest PE file
       alignment Windows accepts. The .reloc block carries one
       ABSOLUTE padding entry and no fixups: every address in the
       code is RIP-relative, so the loader can place the image at
       any base and nothing needs patching. That is what makes
       DYNAMIC_BASE honest here. */
    const uint32_t sect_align = 0x1000;
    const uint32_t file_align = 0x200;
    const uint32_t text_rva = 0x1000;
    uint32_t text_raw_size =
        (uint32_t)((c.count + file_align - 1) & ~(file_align - 1));
    uint32_t rdata_rva = text_rva +
        (uint32_t)((c.count + sect_align - 1) & ~(sect_align - 1));
    /* Import layout inside .rdata. Kernel32 always, with only
       the names this program uses. Bcrypt only when the program
       needs operating system randomness, for map seeds or the
       random instruction. */
    const uint32_t imp_desc_off = 0;
    int imp_desc_count = 1;                /* null descriptor */
    for (int g = 0; g < 4; g++) {
        if (imp_group_first[g] >= 0) imp_desc_count++;
    }
    const uint32_t imp_desc_size = (uint32_t)imp_desc_count * 20;
    const uint32_t imp_entries = (uint32_t)imp_entries_total;
    const uint32_t imp_ilt_off = imp_desc_size;
    const uint32_t imp_iat_off = imp_ilt_off + imp_entries * 8;
    static const char *const imp_names[XIMP_COUNT] = {
        "GetStdHandle", "WriteFile", "ExitProcess",
        "VirtualAlloc", "VirtualFree", "ReadFile",
        "CloseHandle", "CreateFileW",
        "GetFinalPathNameByHandleW", "GetCurrentDirectoryW",
        "GetTickCount64",
        "GetModuleHandleW", "Sleep", "MultiByteToWideChar",
        "RegisterClassExW", "CreateWindowExW",
        "DefWindowProcW", "PeekMessageW", "TranslateMessage",
        "DispatchMessageW", "DestroyWindow", "LoadCursorW",
        "GetClientRect", "ShowWindow", "UpdateWindow",
        "GetDC", "ReleaseDC", "BeginPaint", "EndPaint",
        "AdjustWindowRectEx",
        "StretchDIBits",
        "BCryptGenRandom"
    };
    static const char *const imp_dll_names[4] = {
        "kernel32.dll", "user32.dll", "gdi32.dll", "bcrypt.dll"
    };
    uint32_t imp_name_off[XIMP_COUNT] = { 0 };
    uint32_t cursor = imp_iat_off + imp_entries * 8;
    for (int i = 0; i < XIMP_COUNT; i++) {
        if (!imp_enabled[i]) continue;
        imp_name_off[i] = cursor;
        cursor += 2 + (uint32_t)strlen(imp_names[i]) + 1;
        cursor = (cursor + 1) & ~1u;
    }
    uint32_t imp_dll_off[4] = {0, 0, 0, 0};
    for (int g = 0; g < 4; g++) {
        if (imp_group_first[g] < 0) continue;
        imp_dll_off[g] = cursor;
        cursor += (uint32_t)strlen(imp_dll_names[g]) + 1;
    }
    uint32_t imports_size = (cursor + 7) & ~7u;
    uint32_t rdata_size = imports_size + (uint32_t)data_len;
    uint32_t rdata_raw_size =
        (rdata_size + file_align - 1) & ~(file_align - 1);
    uint32_t reloc_rva = rdata_rva +
        ((rdata_size + sect_align - 1) & ~(sect_align - 1));
    uint32_t size_of_image = reloc_rva + sect_align;
    uint32_t text_file_off = file_align;
    uint32_t rdata_file_off = text_file_off + text_raw_size;
    uint32_t reloc_file_off = rdata_file_off + rdata_raw_size;
    size_t total_size = reloc_file_off + file_align;

    /* Resolve fixups. rel32 and RIP-relative displacements are
       measured from the end of the disp32 field. */
    int rc = 0;
    for (size_t i = 0; i < c.fixup_count && rc == 0; i++) {
        size_t at = c.fixups[i].at;
        int kind = c.fixups[i].kind;
        size_t label = c.fixups[i].label;
        int64_t disp;
        if (kind == 0) {
            if (c.labels[label] < 0) {
                rc = fail("E303: emit-bin internal label missing");
                break;
            }
            disp = c.labels[label] - (int64_t)(at + 4);
        } else if (kind == 1) {
            int64_t target_rva = (int64_t)rdata_rva + imports_size +
                                 (int64_t)data_offset[label];
            disp = target_rva - ((int64_t)text_rva + (int64_t)at + 4);
        } else {
            int64_t target_rva = (int64_t)rdata_rva + imp_iat_off +
                                 (int64_t)label * 8;
            disp = target_rva - ((int64_t)text_rva + (int64_t)at + 4);
        }
        if (disp < INT32_MIN || disp > INT32_MAX) {
            rc = fail("E303: emit-bin program too large for "
                      "relative addressing; the interpreter runs it");
            break;
        }
        uint32_t v = (uint32_t)(int32_t)disp;
        for (int b = 0; b < 4; b++) {
            c.bytes[at + b] = (uint8_t)(v >> (8 * b));
        }
    }

    if (rc == 0) {
        uint8_t *image = xcalloc(total_size, 1);
        #define XPUT16(off, v) do { \
            image[off] = (uint8_t)((v) & 0xff); \
            image[(off) + 1] = (uint8_t)(((v) >> 8) & 0xff); \
        } while (0)
        #define XPUT32(off, v) do { \
            for (int b = 0; b < 4; b++) \
                image[(off) + b] = \
                    (uint8_t)(((uint64_t)(v) >> (8 * b)) & 0xff); \
        } while (0)
        #define XPUT64(off, v) do { \
            for (int b = 0; b < 8; b++) \
                image[(off) + b] = \
                    (uint8_t)(((uint64_t)(v) >> (8 * b)) & 0xff); \
        } while (0)
        /* DOS header and stub: enough for the loader to find the
           PE header at 0x80. The stub program is the classic
           "cannot run in DOS mode" shape, kept minimal. */
        image[0] = 'M'; image[1] = 'Z';
        XPUT16(0x3C, 0);         /* e_lfanew low half below */
        XPUT32(0x3C, 0x80);
        const uint8_t dos_stub[] = {
            0x0E, 0x1F, 0xBA, 0x0E, 0x00, 0xB4, 0x09, 0xCD,
            0x21, 0xB8, 0x01, 0x4C, 0xCD, 0x21,
        };
        memcpy(image + 0x40, dos_stub, sizeof dos_stub);
        memcpy(image + 0x4E, "This program cannot be run in DOS "
                             "mode.\r\r\n$", 40);
        /* PE signature and COFF header. */
        size_t pe = 0x80;
        memcpy(image + pe, "PE\0\0", 4);
        XPUT16(pe + 4, 0x8664);          /* IMAGE_FILE_MACHINE_AMD64 */
        XPUT16(pe + 6, 3);               /* sections */
        XPUT32(pe + 8, 0);               /* timestamp: deterministic */
        XPUT32(pe + 12, 0);              /* symbol table */
        XPUT32(pe + 16, 0);              /* symbols */
        XPUT16(pe + 20, 240);            /* optional header size */
        XPUT16(pe + 22, 0x0022);         /* executable, large addr */
        /* Optional header, PE32+. */
        size_t opt = pe + 24;
        XPUT16(opt, 0x20B);              /* PE32+ magic */
        XPUT32(opt + 4, text_raw_size);  /* SizeOfCode */
        XPUT32(opt + 8, rdata_raw_size + file_align);
        XPUT32(opt + 12, 0);             /* SizeOfUninitializedData */
        XPUT32(opt + 16, text_rva);      /* AddressOfEntryPoint */
        XPUT32(opt + 20, text_rva);      /* BaseOfCode */
        XPUT64(opt + 24, 0x140000000ULL);/* ImageBase */
        XPUT32(opt + 32, sect_align);
        XPUT32(opt + 36, file_align);
        XPUT16(opt + 40, 6);             /* OS version 6.0 */
        XPUT16(opt + 42, 0);
        XPUT16(opt + 44, 0);             /* image version */
        XPUT16(opt + 46, 0);
        XPUT16(opt + 48, 6);             /* subsystem version 6.0 */
        XPUT16(opt + 50, 0);
        XPUT32(opt + 56, size_of_image);
        XPUT32(opt + 60, file_align);    /* SizeOfHeaders */
        XPUT32(opt + 64, 0);             /* checksum: not required */
        XPUT16(opt + 68, 3);             /* console subsystem */
        /* DYNAMIC_BASE | NX_COMPAT | TERMINAL_SERVER_AWARE */
        XPUT16(opt + 70, 0x8140);
        XPUT64(opt + 72, 0x100000);      /* stack reserve */
        XPUT64(opt + 80, 0x1000);        /* stack commit */
        XPUT64(opt + 88, 0x100000);      /* heap reserve */
        XPUT64(opt + 96, 0x1000);        /* heap commit */
        XPUT32(opt + 104, 0);            /* loader flags */
        XPUT32(opt + 108, 16);           /* data directories */
        /* Directory 1: imports. Directory 5: base relocations.
           Directory 12: import address table. */
        XPUT32(opt + 112 + 1 * 8, rdata_rva + imp_desc_off);
        XPUT32(opt + 112 + 1 * 8 + 4, imp_desc_size);
        XPUT32(opt + 112 + 5 * 8, reloc_rva);
        XPUT32(opt + 112 + 5 * 8 + 4, 10);
        XPUT32(opt + 112 + 12 * 8, rdata_rva + imp_iat_off);
        XPUT32(opt + 112 + 12 * 8 + 4, imp_entries * 8);
        /* Section headers. */
        size_t sect = opt + 240;
        struct { const char *name; uint32_t vsize; uint32_t rva;
                 uint32_t raw_size; uint32_t raw_off;
                 uint32_t chars; } sections[3] = {
            { ".text", (uint32_t)c.count, text_rva,
              text_raw_size, text_file_off, 0x60000020u },
            { ".rdata", rdata_size, rdata_rva,
              rdata_raw_size, rdata_file_off, 0x40000040u },
            { ".reloc", 10, reloc_rva,
              file_align, reloc_file_off, 0x42000040u },
        };
        for (int i = 0; i < 3; i++) {
            size_t s = sect + (size_t)i * 40;
            memcpy(image + s, sections[i].name,
                   strlen(sections[i].name));
            XPUT32(s + 8, sections[i].vsize);
            XPUT32(s + 12, sections[i].rva);
            XPUT32(s + 16, sections[i].raw_size);
            XPUT32(s + 20, sections[i].raw_off);
            XPUT32(s + 36, sections[i].chars);
        }
        /* Code and data. */
        memcpy(image + text_file_off, c.bytes, c.count);
        memcpy(image + rdata_file_off + imports_size, data,
               data_len);
        /* Import directory: one descriptor per DLL group used,
           kernel32 always, user32 and gdi32 for window programs,
           bcrypt for randomness, then the null descriptor. ILT
           and IAT start identical; the loader overwrites the IAT
           with real addresses. */
        size_t rd = rdata_file_off;
        int desc_index = 0;
        for (int g = 0; g < 4; g++) {
            if (imp_group_first[g] < 0) continue;
            uint32_t first = (uint32_t)imp_group_first[g];
            size_t desc = rd + imp_desc_off +
                          (size_t)desc_index * 20;
            XPUT32(desc, rdata_rva + imp_ilt_off + first * 8);
            XPUT32(desc + 12, rdata_rva + imp_dll_off[g]);
            XPUT32(desc + 16, rdata_rva + imp_iat_off + first * 8);
            desc_index++;
        }
        for (int i = 0; i < XIMP_COUNT; i++) {
            if (!imp_enabled[i]) continue;
            int slot = x_imp_slot[i];
            uint64_t entry = rdata_rva + imp_name_off[i];
            XPUT64(rd + imp_ilt_off + (size_t)slot * 8, entry);
            XPUT64(rd + imp_iat_off + (size_t)slot * 8, entry);
            /* Hint 0, then the name. The loader searches by name
               when the hint misses, so 0 is always correct. */
            memcpy(image + rd + imp_name_off[i] + 2, imp_names[i],
                   strlen(imp_names[i]) + 1);
        }
        for (int g = 0; g < 4; g++) {
            if (imp_group_first[g] < 0) continue;
            memcpy(image + rd + imp_dll_off[g], imp_dll_names[g],
                   strlen(imp_dll_names[g]) + 1);
        }
        /* Relocation block: one ABSOLUTE entry, zero fixups. */
        XPUT32(reloc_file_off, text_rva);
        XPUT32(reloc_file_off + 4, 10);
        XPUT16(reloc_file_off + 8, 0);
        #undef XPUT16
        #undef XPUT32
        #undef XPUT64
        FILE *out = fopen(out_path, "wb");
        if (!out) {
            rc = fail("cannot write %s", out_path);
        } else {
            if (fwrite(image, 1, total_size, out) != total_size) {
                rc = fail("cannot write %s", out_path);
            }
            fclose(out);
            if (rc == 0) chmod(out_path, 0755);
        }
        free(image);
    }
    free(data);
    free(data_offset);
    free(string_label);
    for (size_t i = 0; i < prog->func_count; i++) free(lbl_instr[i]);
    free(lbl_instr);
    free(lbl_fn);
    free(c.bytes);
    free(c.labels);
    free(c.fixups);
    return rc;
}

static int emit_bin(Program *prog, const char *out_path,
                    const char *target) {
    bool macos = strcmp(target, "macos-arm64") == 0;
    bool windows = strcmp(target, "windows-x64") == 0;
    if (!macos && !windows && strcmp(target, "linux-arm64") != 0) {
        return fail("E302: emit-bin target %s is not built yet; "
                    "linux-arm64, macos-arm64, and windows-x64 "
                    "work now", target);
    }
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        if (fn->param_count > 8) {
            return fail("E301: emit-bin supports at most 8 parameters");
        }
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            uint64_t op = fn->instrs[pc].op;
            if (!emit_bin_supported_target(op,
                    macos ? 1 : windows ? 2 : 0)) {
                return fail("E300: emit-bin does not support %s (%"
                            PRIu64 ") yet; the interpreter runs it",
                            opcode_name(op), op);
            }
        }
    }

    if (windows) return emit_bin_windows(prog, out_path);

    /* Input and files need the heap runtime. Clock and random
       helpers sit beside it, so any host service brings it. */
    bool uses_heap = prog_uses_heap(prog) || prog_uses_io(prog);
    /* Window runtime on both ARM targets: AppKit binding in the
       macos-arm64 Mach-O, X11 wire protocol in the linux-arm64
       ELF. mac_window gates the Mach-O layout changes only. */
    bool uses_window = prog_uses_window(prog);
    bool mac_window = macos && uses_window;
    BinCode c;
    memset(&c, 0, sizeof c);
    size_t lbl_trap = bin_new_label(&c);
    size_t lbl_write = bin_new_label(&c);
    size_t lbl_print_int = bin_new_label(&c);
    size_t lbl_print_float = bin_new_label(&c);
    size_t heap[HEAP_COUNT];
    for (int i = 0; i < HEAP_COUNT; i++) heap[i] = bin_new_label(&c);
    size_t io[IO_COUNT];
    for (int i = 0; i < IO_COUNT; i++) io[i] = bin_new_label(&c);
    size_t gfx[GFX_COUNT];
    for (int i = 0; i < GFX_COUNT; i++) gfx[i] = bin_new_label(&c);
    size_t win[WIN_COUNT];
    for (int i = 0; i < WIN_COUNT; i++) win[i] = bin_new_label(&c);
    size_t lbl_trap_stub[TRAP_COUNT];
    for (int i = 0; i < TRAP_COUNT; i++) lbl_trap_stub[i] = bin_new_label(&c);
    size_t *lbl_fn = xmalloc(prog->func_count * sizeof(size_t));
    size_t **lbl_instr = xmalloc(prog->func_count * sizeof(size_t *));
    for (size_t i = 0; i < prog->func_count; i++) {
        lbl_fn[i] = bin_new_label(&c);
        lbl_instr[i] = xmalloc(prog->funcs[i].instr_count *
                               sizeof(size_t));
        for (size_t pc = 0; pc < prog->funcs[i].instr_count; pc++) {
            lbl_instr[i][pc] = bin_new_label(&c);
        }
    }
    /* String literal data labels, in scan order. */
    size_t string_count = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        for (size_t pc = 0; pc < prog->funcs[i].instr_count; pc++) {
            if (prog->funcs[i].instrs[pc].op == OP_PUSH_STRING) {
                string_count++;
            }
        }
    }
    size_t *string_label = xmalloc((string_count ? string_count : 1) *
                                   sizeof(size_t));
    for (size_t i = 0; i < string_count; i++) {
        string_label[i] = DATA_FIXED_COUNT + i;
    }

    /* Entry: call the entry function, exit with its return value
       as the exit code (void entry returns 0). Linux _start has no
       return address and macOS LC_MAIN entry could return to dyld,
       but exit is a syscall on both, so behavior is identical and
       depends on no runtime wrapper. */
    size_t entry_index = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        if (prog->funcs[i].id == prog->entry_id) entry_index = i;
    }
    if (!macos && uses_window) {
        /* Capture envp into x23 for DISPLAY: the initial stack
           is argc, argv pointers, null, envp pointers, null. */
        bin_ldr_off(&c, 9, 31, 0);         /* argc */
        bin_add_imm(&c, 9, 9, 2);
        bin_lsl_imm(&c, 9, 9, 3);
        bin_add_reg(&c, 23, 31, 9);
    }
    if (uses_heap) bin_bl(&c, heap[HEAP_INIT]);
    bin_bl(&c, lbl_fn[entry_index]);
    bin_syscall(&c, macos, 93, 1);   /* exit(x0) */

    /* Trap helper: x0 message, x1 length. Write to stderr, exit 1. */
    bin_set_label(&c, lbl_trap);
    bin_mov_reg(&c, 2, 1);
    bin_mov_reg(&c, 1, 0);
    bin_movz(&c, 0, 2, 0);
    bin_syscall(&c, macos, 64, 4);   /* write(2, msg, len) */
    bin_movz(&c, 0, 1, 0);
    bin_syscall(&c, macos, 93, 1);   /* exit(1) */

    /* Write helper: x0 buffer, x1 length, to stdout. */
    bin_set_label(&c, lbl_write);
    bin_mov_reg(&c, 2, 1);
    bin_mov_reg(&c, 1, 0);
    bin_movz(&c, 0, 1, 0);
    bin_syscall(&c, macos, 64, 4);   /* write(1, buf, len) */
    bin_ret(&c);

    /* Print int helper: x0 value, decimal, no newline. Digits are
       built backwards in a 48 byte stack buffer. INT64_MIN negates
       to itself, which read unsigned is the right magnitude. */
    bin_set_label(&c, lbl_print_int);
    size_t pi_pos = bin_new_label(&c);
    size_t pi_digits = bin_new_label(&c);
    size_t pi_loop = bin_new_label(&c);
    size_t pi_write = bin_new_label(&c);
    bin_sub_imm(&c, 31, 31, 48);
    bin_add_imm(&c, 1, 31, 47);
    bin_movz(&c, 2, 0, 0);
    bin_word(&c, 0x39000000u | (1u << 5) | 2u);      /* strb w2,[x1] */
    bin_cmp_imm0(&c, 0);
    bin_bcond(&c, CC_GE, pi_pos);
    bin_word(&c, 0xCB0003E0u | (0u << 16) | 0u);     /* neg x0,x0 */
    bin_movz(&c, 3, 1, 0);
    bin_b(&c, pi_digits);
    bin_set_label(&c, pi_pos);
    bin_movz(&c, 3, 0, 0);
    bin_set_label(&c, pi_digits);
    bin_movz(&c, 4, 10, 0);
    bin_set_label(&c, pi_loop);
    bin_word(&c, 0x9AC00800u | (4u << 16) | (0u << 5) | 5u);
    bin_word(&c, 0x9B008000u | (4u << 16) | (0u << 10) |
             (5u << 5) | 6u);                        /* msub x6,x5,x4,x0 */
    bin_add_imm(&c, 6, 6, 48);
    bin_sub_imm(&c, 1, 1, 1);
    bin_word(&c, 0x39000000u | (1u << 5) | 6u);      /* strb w6,[x1] */
    bin_mov_reg(&c, 0, 5);
    bin_cmp_imm0(&c, 0);
    bin_bcond(&c, CC_NE, pi_loop);
    bin_cmp_imm0(&c, 3);
    bin_bcond(&c, CC_EQ, pi_write);
    bin_sub_imm(&c, 1, 1, 1);
    bin_movz(&c, 6, 45, 0);
    bin_word(&c, 0x39000000u | (1u << 5) | 6u);
    bin_set_label(&c, pi_write);
    bin_add_imm(&c, 2, 31, 47);
    bin_word(&c, 0xCB000000u | (1u << 16) | (2u << 5) | 2u);
    bin_movz(&c, 0, 1, 0);
    bin_syscall(&c, macos, 64, 4);   /* write(1, buf, len) */
    bin_add_imm(&c, 31, 31, 48);
    bin_ret(&c);

    /* Print float helper, only when PRINT_FLOAT is used, so
       programs without it keep their exact size and shape. */
    if (prog_uses_print_float(prog)) {
        bin_emit_print_float(&c, macos, lbl_print_float);
    }

    /* Heap runtime, only when the program uses heap types, so
       scalar programs stay as small as before. */
    size_t shape_meta_label = DATA_FIXED_COUNT + string_count;
    size_t win_str_base = shape_meta_label + 1;
    if (uses_heap) {
        bin_emit_heap(&c, macos, lbl_trap_stub, heap,
                      shape_meta_label, prog_uses_maps(prog),
                      io, prog_uses_files(prog),
                      win, uses_window);
    }
    /* Input, files, clock, and random helpers, only when used.
       Input and files imply the heap runtime above. The graphics
       save helper also calls the file helpers, so a framebuffer
       program without file use still needs this runtime. */
    if (prog_uses_io(prog) || prog_uses_gfx(prog)) {
        bin_emit_io(&c, macos, lbl_trap_stub, heap, io);
    }
    if (prog_uses_gfx(prog)) {
        bin_emit_gfx(&c, macos, heap, io, gfx);
    }
    if (uses_window && macos) {
        bin_emit_window(&c, heap, win, win_str_base);
    }
    if (uses_window && !macos) {
        bin_emit_window_linux(&c, heap, win, win_str_base);
    }

    /* One numeric function per Machina function. Value stack lives
       in the frame: x19 stack base, x20 stack count, x21 locals. */
    size_t string_seen = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        int slots = fn->total_slots;
        int depth_cap = fn->max_depth + 8;
        int frame = (slots + depth_cap + 4) * 8;
        frame = (frame + 15) & ~15;
        bin_set_label(&c, lbl_fn[i]);
        bin_stp_pre(&c, 29, 30);
        bin_stp_pre(&c, 19, 20);
        bin_stp_pre(&c, 21, 22);
        bin_mov_reg(&c, 29, 31);
        bin_sp_adjust(&c, frame, true);
        bin_mov_reg(&c, 21, 31);
        if (slots * 8 <= 4095) {
            bin_add_imm(&c, 19, 31, slots * 8);
        } else {
            bin_imm(&c, 9, (uint64_t)(slots * 8));
            bin_word(&c, 0x8B000000u | (9u << 16) | (31u << 5) | 19u);
        }
        bin_movz(&c, 20, 0, 0);
        for (int p = 0; p < fn->param_count; p++) {
            bin_local(&c, false, p, (uint64_t)p * 8);
        }
        /* Heap locals start null, so storing over a slot frees
           the old value or nothing, never frame garbage. */
        if (fn->slot_types) {
            for (int s = fn->param_count; s < fn->total_slots; s++) {
                if (is_native_heap(fn->slot_types[s])) {
                    bin_local(&c, false, 31, (uint64_t)s * 8);
                }
            }
        }
        /* Stack types per instruction, propagated like the checker,
           so arithmetic and ownership know each slot type. */
        size_t n = fn->instr_count;
        int *depths = xmalloc(n * sizeof(int));
        uint8_t *types = xcalloc(n * (size_t)depth_cap, 1);
        propagate_stack_types(prog, fn, depth_cap, depths, types);
        for (size_t pc = 0; pc < n; pc++) {
            Instr *in = &fn->instrs[pc];
            int d = depths[pc] < 0 ? 0 : depths[pc];
            uint8_t *cur = types + pc * (size_t)depth_cap;
            int top = d > 0 ? cur[d - 1] : T_INT;
            int second = d > 1 ? cur[d - 2] : T_INT;
            (void)second;
            bin_set_label(&c, lbl_instr[i][pc]);
            switch (in->op) {
                case OP_PUSH_INT:
                    bin_imm(&c, 9, in->ops[0]
                        ? (uint64_t)(-(int64_t)in->ops[1])
                        : in->ops[1]);
                    bin_str_stack(&c, 9, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_PUSH_FLOAT: {
                    double v = (double)in->ops[1];
                    for (uint64_t k = 0; k < in->ops[2]; k++) v /= 10.0;
                    if (in->ops[0]) v = -v;
                    uint64_t bits;
                    memcpy(&bits, &v, 8);
                    bin_imm(&c, 9, bits);
                    bin_str_stack(&c, 9, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                }
                case OP_PUSH_BOOL:
                    bin_movz(&c, 9, in->ops[0], 0);
                    bin_str_stack(&c, 9, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_PUSH_STRING: {
                    /* Heap copy of the literal: the program owns
                       it and frees it exactly once. */
                    size_t byte_len = 0;
                    for (size_t k = 0; k < in->str_len; k++) {
                        uint64_t cp = in->str[k];
                        byte_len += cp < 0x80 ? 1 : cp < 0x800 ? 2
                                    : cp < 0x10000 ? 3 : 4;
                    }
                    bin_adr_data(&c, 0, string_label[string_seen++]);
                    bin_imm(&c, 1, byte_len);
                    bin_imm(&c, 2, in->str_len);
                    bin_bl(&c, heap[HEAP_STR_FROM]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                }
                case OP_POP:
                    bin_sub_imm(&c, 20, 20, 1);
                    if (is_native_heap(top)) {
                        bin_ldr_stack(&c, 0, 19, 20);
                        bin_bl(&c, heap[HEAP_DROP]);
                    }
                    break;
                case OP_CLONE:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_movz(&c, 1, (uint64_t)top, 0);
                    bin_bl(&c, heap[HEAP_CLONE]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_DUP:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_SWAP:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_sub_imm(&c, 10, 20, 2);
                    bin_ldr_stack(&c, 11, 19, 9);
                    bin_ldr_stack(&c, 12, 19, 10);
                    bin_str_stack(&c, 12, 19, 9);
                    bin_str_stack(&c, 11, 19, 10);
                    break;
                case OP_ADD: case OP_SUB: case OP_MUL:
                case OP_DIV: case OP_MOD:
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 20);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 11, 19, 9);
                    if (top == T_FLOAT && in->op == OP_MOD) {
                        /* The checker rejects float MOD (E141), so
                           this is unreachable in a checked program.
                           Trap rather than silently divide. */
                        bin_b(&c, lbl_trap_stub[TRAP_ASSERT]);
                    } else if (top == T_FLOAT) {
                        uint32_t base = in->op == OP_ADD ? 0x1E602800u :
                            in->op == OP_SUB ? 0x1E603800u :
                            in->op == OP_MUL ? 0x1E600800u : 0x1E601800u;
                        bin_word(&c, 0x9E670000u | (11u << 5) | 0u);
                        bin_word(&c, 0x9E670000u | (10u << 5) | 1u);
                        bin_word(&c, base | (1u << 16) | (0u << 5) | 0u);
                        bin_word(&c, 0x9E660000u | (0u << 5) | 11u);
                    } else if (in->op == OP_ADD) {
                        bin_word(&c, 0xAB000000u | (10u << 16) |
                                 (11u << 5) | 11u);
                        bin_bcond(&c, CC_VS, lbl_trap_stub[0]);
                    } else if (in->op == OP_SUB) {
                        bin_word(&c, 0xEB000000u | (10u << 16) |
                                 (11u << 5) | 11u);
                        bin_bcond(&c, CC_VS, lbl_trap_stub[0]);
                    } else if (in->op == OP_MUL) {
                        bin_word(&c, 0x9B007C00u | (10u << 16) |
                                 (11u << 5) | 12u);   /* mul */
                        bin_word(&c, 0x9B407C00u | (10u << 16) |
                                 (11u << 5) | 13u);   /* smulh */
                        bin_word(&c, 0x937FFC00u | (12u << 5) | 14u);
                        bin_cmp_reg(&c, 13, 14);
                        bin_bcond(&c, CC_NE, lbl_trap_stub[0]);
                        bin_mov_reg(&c, 11, 12);
                    } else {
                        bin_cmp_imm0(&c, 10);
                        bin_bcond(&c, CC_EQ, lbl_trap_stub[1]);
                        if (in->op == OP_DIV) {
                            size_t ok = bin_new_label(&c);
                            bin_word(&c, 0x92800000u | 12u);
                            bin_cmp_reg(&c, 10, 12);
                            bin_bcond(&c, CC_NE, ok);
                            bin_imm(&c, 12, 0x8000000000000000ULL);
                            bin_cmp_reg(&c, 11, 12);
                            bin_bcond(&c, CC_EQ, lbl_trap_stub[0]);
                            bin_set_label(&c, ok);
                            bin_word(&c, 0x9AC00C00u | (10u << 16) |
                                     (11u << 5) | 11u);  /* sdiv */
                        } else {
                            bin_word(&c, 0x9AC00C00u | (10u << 16) |
                                     (11u << 5) | 12u);
                            bin_word(&c, 0x9B008000u | (10u << 16) |
                                     (11u << 10) | (12u << 5) | 11u);
                        }
                    }
                    bin_str_stack(&c, 11, 19, 9);
                    break;
                case OP_NEG:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    if (top == T_FLOAT) {
                        bin_word(&c, 0x9E670000u | (10u << 5) | 0u);
                        bin_word(&c, 0x1E614000u);
                        bin_word(&c, 0x9E660000u | (0u << 5) | 10u);
                    } else {
                        bin_imm(&c, 11, 0x8000000000000000ULL);
                        bin_cmp_reg(&c, 10, 11);
                        bin_bcond(&c, CC_EQ, lbl_trap_stub[0]);
                        bin_word(&c, 0xCB0003E0u | (10u << 16) | 10u);
                    }
                    bin_str_stack(&c, 10, 19, 9);
                    break;
                case OP_EQ: case OP_NE: case OP_LT: case OP_LE:
                case OP_GT: case OP_GE: {
                    if (top == T_STRING) {
                        /* String equality compares bytes, then
                           frees both owners exactly once. */
                        bin_sub_imm(&c, 9, 20, 2);
                        bin_ldr_stack(&c, 0, 19, 9);
                        bin_sub_imm(&c, 9, 20, 1);
                        bin_ldr_stack(&c, 1, 19, 9);
                        bin_bl(&c, heap[HEAP_STR_EQ]);
                        if (in->op == OP_NE) {
                            bin_word(&c, 0xD2400000u | (0u << 5) | 0u);
                        }
                        bin_sub_imm(&c, 31, 31, 16);
                        bin_str_off(&c, 0, 31, 0);
                        bin_sub_imm(&c, 9, 20, 2);
                        bin_ldr_stack(&c, 0, 19, 9);
                        bin_bl(&c, heap[HEAP_DROP]);
                        bin_sub_imm(&c, 9, 20, 1);
                        bin_ldr_stack(&c, 0, 19, 9);
                        bin_bl(&c, heap[HEAP_DROP]);
                        bin_ldr_off(&c, 0, 31, 0);
                        bin_add_imm(&c, 31, 31, 16);
                        bin_sub_imm(&c, 20, 20, 1);
                        bin_sub_imm(&c, 9, 20, 1);
                        bin_str_stack(&c, 0, 19, 9);
                        break;
                    }
                    int cond = in->op == OP_EQ ? CC_EQ :
                        in->op == OP_NE ? CC_NE :
                        in->op == OP_LT ? CC_LT :
                        in->op == OP_LE ? CC_LE :
                        in->op == OP_GT ? CC_GT : CC_GE;
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 20);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 11, 19, 9);
                    if (top == T_FLOAT) {
                        bin_word(&c, 0x9E670000u | (11u << 5) | 0u);
                        bin_word(&c, 0x9E670000u | (10u << 5) | 1u);
                        bin_word(&c, 0x1E602000u | (1u << 16) |
                                 (0u << 5));
                    } else {
                        bin_cmp_reg(&c, 11, 10);
                    }
                    bin_cset(&c, 11, cond);
                    bin_str_stack(&c, 11, 19, 9);
                    break;
                }
                case OP_AND: case OP_OR:
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 20);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 11, 19, 9);
                    bin_word(&c, (in->op == OP_AND ? 0x8A000000u
                                                   : 0xAA000000u) |
                             (10u << 16) | (11u << 5) | 11u);
                    bin_word(&c, 0x92400000u | (11u << 5) | 11u);
                    bin_str_stack(&c, 11, 19, 9);
                    break;
                case OP_NOT:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_word(&c, 0xD2400000u | (10u << 5) | 10u);
                    bin_str_stack(&c, 10, 19, 9);
                    break;
                case OP_LOAD: {
                    bin_local(&c, true, 9, in->ops[0] * 8);
                    bin_str_stack(&c, 9, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    int slot_type = fn->slot_types &&
                        in->ops[0] < (uint64_t)fn->total_slots
                        ? fn->slot_types[in->ops[0]] : T_INT;
                    if (is_native_heap(slot_type)) {
                        /* Move: the slot no longer owns it. */
                        bin_local(&c, false, 31, in->ops[0] * 8);
                    }
                    break;
                }
                case OP_STORE: {
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 9, 19, 20);
                    int slot_type = fn->slot_types &&
                        in->ops[0] < (uint64_t)fn->total_slots
                        ? fn->slot_types[in->ops[0]] : T_INT;
                    if (is_native_heap(slot_type)) {
                        /* Storing over a held value frees the old
                           owner first, like the interpreter. The
                           new value waits on the machine stack. */
                        bin_sub_imm(&c, 31, 31, 16);
                        bin_str_off(&c, 9, 31, 0);
                        bin_local(&c, true, 0, in->ops[0] * 8);
                        bin_bl(&c, heap[HEAP_DROP]);
                        bin_ldr_off(&c, 9, 31, 0);
                        bin_add_imm(&c, 31, 31, 16);
                    }
                    bin_local(&c, false, 9, in->ops[0] * 8);
                    break;
                }
                case OP_DROP_LOCAL: {
                    int slot_type = fn->slot_types &&
                        in->ops[0] < (uint64_t)fn->total_slots
                        ? fn->slot_types[in->ops[0]] : T_INT;
                    if (is_native_heap(slot_type)) {
                        bin_local(&c, true, 0, in->ops[0] * 8);
                        bin_bl(&c, heap[HEAP_DROP]);
                    }
                    bin_local(&c, false, 31, in->ops[0] * 8);
                    break;
                }
                case OP_JMP:
                    bin_b(&c, lbl_instr[i][in->ops[0]]);
                    break;
                case OP_JMP_IF_FALSE:
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 9, 19, 20);
                    bin_cmp_imm0(&c, 9);
                    bin_bcond(&c, CC_EQ, lbl_instr[i][in->ops[0]]);
                    break;
                case OP_CALL: {
                    Function *callee = find_function(prog, in->ops[0]);
                    int argc_ = (int)in->ops[1];
                    size_t callee_index = (size_t)(callee - prog->funcs);
                    for (int k = 0; k < argc_; k++) {
                        bin_sub_imm(&c, 9, 20, argc_ - k);
                        bin_ldr_stack(&c, k, 19, 9);
                    }
                    bin_sub_imm(&c, 20, 20, argc_);
                    bin_bl(&c, lbl_fn[callee_index]);
                    if (callee->return_type != T_VOID) {
                        bin_str_stack(&c, 0, 19, 20);
                        bin_add_imm(&c, 20, 20, 1);
                    }
                    break;
                }
                case OP_RETURN:
                    if (fn->return_type != T_VOID) {
                        bin_sub_imm(&c, 9, 20, 1);
                        bin_ldr_stack(&c, 0, 19, 9);
                    } else {
                        bin_movz(&c, 0, 0, 0);
                    }
                    bin_sp_adjust(&c, frame, false);
                    bin_ldp_post(&c, 21, 22);
                    bin_ldp_post(&c, 19, 20);
                    bin_ldp_post(&c, 29, 30);
                    bin_ret(&c);
                    break;
                case OP_HALT:
                    bin_movz(&c, 0, 0, 0);
                    bin_syscall(&c, macos, 93, 1);   /* exit(0) */
                    break;
                case OP_PRINT_INT:
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 20);
                    bin_bl(&c, lbl_print_int);
                    break;
                case OP_PRINT_FLOAT:
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 20);
                    bin_bl(&c, lbl_print_float);
                    break;
                case OP_PRINT_BOOL: {
                    size_t is_false = bin_new_label(&c);
                    size_t done = bin_new_label(&c);
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 9, 19, 20);
                    bin_cmp_imm0(&c, 9);
                    bin_bcond(&c, CC_EQ, is_false);
                    bin_adr_data(&c, 0, DATA_TRUE);
                    bin_movz(&c, 1, 4, 0);
                    bin_b(&c, done);
                    bin_set_label(&c, is_false);
                    bin_adr_data(&c, 0, DATA_FALSE);
                    bin_movz(&c, 1, 5, 0);
                    bin_set_label(&c, done);
                    bin_bl(&c, lbl_write);
                    break;
                }
                case OP_PRINT_STRING:
                    /* Borrowed: print byte_len bytes from the heap
                       object, owner stays on the stack. Embedded
                       zero codepoints print too. */
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_ldr_off(&c, 1, 0, 0);
                    bin_add_imm(&c, 0, 0, 32);
                    bin_bl(&c, lbl_write);
                    break;
                case OP_PRINT_NEWLINE:
                    bin_adr_data(&c, 0, DATA_NEWLINE);
                    bin_movz(&c, 1, 1, 0);
                    bin_bl(&c, lbl_write);
                    break;
                case OP_INT_TO_FLOAT:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_word(&c, 0x9E620000u | (10u << 5) | 0u);
                    bin_word(&c, 0x9E660000u | (0u << 5) | 10u);
                    bin_str_stack(&c, 10, 19, 9);
                    break;
                case OP_FLOAT_TO_INT:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_word(&c, 0x9E670000u | (10u << 5) | 0u);
                    bin_word(&c, 0x9E780000u | (0u << 5) | 10u);
                    bin_str_stack(&c, 10, 19, 9);
                    break;
                case OP_ASSERT: case OP_REQUIRE: case OP_ENSURE: {
                    size_t stub = in->op == OP_ASSERT
                        ? lbl_trap_stub[2] : in->op == OP_REQUIRE
                        ? lbl_trap_stub[3] : lbl_trap_stub[4];
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_ldr_stack(&c, 9, 19, 20);
                    bin_cmp_imm0(&c, 9);
                    bin_bcond(&c, CC_EQ, stub);
                    break;
                }
                case OP_REFINE_RANGE: case OP_CHECK_RANGE: {
                    uint64_t lo = in->ops[0]
                        ? (uint64_t)(-(int64_t)in->ops[1]) : in->ops[1];
                    uint64_t hi = in->ops[2]
                        ? (uint64_t)(-(int64_t)in->ops[3]) : in->ops[3];
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_imm(&c, 11, lo);
                    bin_imm(&c, 12, hi);
                    if (in->op == OP_REFINE_RANGE) {
                        bin_cmp_reg(&c, 10, 11);
                        bin_bcond(&c, CC_LT, lbl_trap_stub[5]);
                        bin_cmp_reg(&c, 10, 12);
                        bin_bcond(&c, CC_GT, lbl_trap_stub[5]);
                    } else {
                        bin_cmp_reg(&c, 10, 11);
                        bin_cset(&c, 13, CC_GE);
                        bin_cmp_reg(&c, 10, 12);
                        bin_cset(&c, 14, CC_LE);
                        bin_word(&c, 0x8A000000u | (14u << 16) |
                                 (13u << 5) | 13u);
                        bin_str_stack(&c, 13, 19, 20);
                        bin_add_imm(&c, 20, 20, 1);
                    }
                    break;
                }
                case OP_ARRAY_NEW: case OP_FARRAY_NEW:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_movz(&c, 1, in->op == OP_ARRAY_NEW
                                 ? T_ARRAY : T_FARRAY, 0);
                    bin_bl(&c, heap[HEAP_ARRAY_NEW]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_ARRAY_GET: case OP_FARRAY_GET:
                    /* Borrow: array stays below the result. */
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);   /* index */
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 11, 19, 9);   /* array */
                    bin_ldr_off(&c, 12, 11, 0);
                    bin_cmp_reg(&c, 10, 12);
                    bin_bcond(&c, CC_HS,
                              lbl_trap_stub[TRAP_ARRAY_INDEX]);
                    bin_add_imm(&c, 11, 11, 32);
                    bin_ldr_stack(&c, 10, 11, 10);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 10, 19, 9);
                    break;
                case OP_ARRAY_SET: case OP_FARRAY_SET:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);   /* value */
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 11, 19, 9);   /* index */
                    bin_sub_imm(&c, 9, 20, 3);
                    bin_ldr_stack(&c, 12, 19, 9);   /* array */
                    bin_ldr_off(&c, 13, 12, 0);
                    bin_cmp_reg(&c, 11, 13);
                    bin_bcond(&c, CC_HS,
                              lbl_trap_stub[TRAP_ARRAY_INDEX]);
                    bin_add_imm(&c, 12, 12, 32);
                    bin_str_stack(&c, 10, 12, 11);
                    bin_sub_imm(&c, 20, 20, 2);
                    break;
                case OP_ARRAY_LEN: case OP_FARRAY_LEN:
                case OP_STRING_LEN: {
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    int off = in->op == OP_STRING_LEN ? 16 : 0;
                    bin_ldr_off(&c, 10, 10, off);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                }
                case OP_STRING_GET:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_STRING_GET]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_STRING_CONCAT:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_CONCAT]);
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_STRING_PUSH:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_STR_PUSH]);
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_INT_TO_STRING:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, heap[HEAP_INT_STR]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_BUILDER_NEW:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, heap[HEAP_BUILDER_NEW]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_BUILDER_PUSH_STRING:
                    /* Both stay; builder slot gets the possibly
                       moved builder pointer back. */
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_BUILDER_PUSH_STR]);
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_BUILDER_PUSH_INT: case OP_BUILDER_PUSH_CP:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[in->op == OP_BUILDER_PUSH_INT
                                    ? HEAP_BUILDER_PUSH_INT
                                    : HEAP_BUILDER_PUSH_CP]);
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_BUILDER_FINISH:
                    /* Same allocation becomes the string. */
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_ldr_off(&c, 11, 10, 0);
                    bin_str_off(&c, 11, 10, 8);
                    bin_movz(&c, 11, T_STRING, 0);
                    bin_str_off(&c, 11, 10, 24);
                    break;
                case OP_ARRAY_PUSH: case OP_FARRAY_PUSH:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_ARRAY_PUSH]);
                    bin_sub_imm(&c, 20, 20, 1);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_ARRAY_POP: case OP_FARRAY_POP: {
                    /* Borrow: array stays below value and ok. */
                    size_t pop_empty = bin_new_label(&c);
                    size_t pop_done = bin_new_label(&c);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 11, 19, 9);
                    bin_ldr_off(&c, 12, 11, 0);
                    bin_cbz(&c, 12, pop_empty);
                    bin_sub_imm(&c, 12, 12, 1);
                    bin_str_off(&c, 12, 11, 0);
                    bin_add_imm(&c, 11, 11, 32);
                    bin_ldr_stack(&c, 10, 11, 12);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_movz(&c, 10, 1, 0);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_b(&c, pop_done);
                    bin_set_label(&c, pop_empty);
                    bin_movz(&c, 10, 0, 0);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_set_label(&c, pop_done);
                    break;
                }
                case OP_ARRAY_SORT:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, heap[HEAP_ARRAY_SORT]);
                    break;
                case OP_RECORD_NEW: {
                    Shape *shape = find_shape(prog, in->ops[0]);
                    int shape_index =
                        (int)(shape - prog->shapes);
                    int fc = shape->field_count;
                    /* Depth is one plus the deepest nested record
                       field, capped at 256 like the interpreter. */
                    bin_movz(&c, 10, 1, 0);
                    for (int f = 0; f < fc; f++) {
                        if (shape->field_types[f] <
                                RECORD_TYPE_BASE) {
                            continue;
                        }
                        bin_sub_imm(&c, 9, 20, fc - f);
                        bin_ldr_stack(&c, 11, 19, 9);
                        bin_ldr_off(&c, 11, 11, 16);
                        bin_add_imm(&c, 11, 11, 1);
                        bin_cmp_reg(&c, 10, 11);
                        size_t keep = bin_new_label(&c);
                        bin_bcond(&c, CC_GE, keep);
                        bin_mov_reg(&c, 10, 11);
                        bin_set_label(&c, keep);
                    }
                    bin_cmp_imm(&c, 10, 256);
                    bin_bcond(&c, CC_GT,
                              lbl_trap_stub[TRAP_RECORD_DEPTH]);
                    bin_sub_imm(&c, 31, 31, 16);
                    bin_str_off(&c, 10, 31, 0);
                    bin_movz(&c, 0, 32 + fc * 8, 0);
                    bin_bl(&c, heap[HEAP_ALLOC]);
                    for (int f = 0; f < fc; f++) {
                        bin_sub_imm(&c, 9, 20, fc - f);
                        bin_ldr_stack(&c, 11, 19, 9);
                        bin_str_off(&c, 11, 0, 32 + f * 8);
                    }
                    bin_movz(&c, 11, fc, 0);
                    bin_str_off(&c, 11, 0, 0);
                    bin_str_off(&c, 11, 0, 8);
                    bin_ldr_off(&c, 11, 31, 0);
                    bin_str_off(&c, 11, 0, 16);
                    bin_add_imm(&c, 31, 31, 16);
                    bin_movz(&c, 11,
                             RECORD_TYPE_BASE + shape_index, 0);
                    bin_str_off(&c, 11, 0, 24);
                    if (fc > 1) bin_sub_imm(&c, 20, 20, fc - 1);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                }
                case OP_RECORD_GET:
                    /* Borrow: record stays below the copy field. */
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_ldr_off(&c, 10, 10,
                                32 + (int)in->ops[0] * 8);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_RECORD_SET: {
                    /* Borrow record, consume value, drop old owned
                       field through any nesting. Scalar fields are
                       simply overwritten. */
                    Shape *shape =
                        &prog->shapes[second - RECORD_TYPE_BASE];
                    if (is_native_heap(
                            shape->field_types[in->ops[0]])) {
                        bin_sub_imm(&c, 9, 20, 2);
                        bin_ldr_stack(&c, 10, 19, 9);
                        bin_ldr_off(&c, 0, 10,
                                    32 + (int)in->ops[0] * 8);
                        bin_bl(&c, heap[HEAP_DROP]);
                    }
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 11, 19, 9);
                    bin_str_off(&c, 11, 10,
                                32 + (int)in->ops[0] * 8);
                    bin_sub_imm(&c, 20, 20, 1);
                    break;
                }
                case OP_RECORD_SPLIT: {
                    int rec_type = top;
                    Shape *shape =
                        &prog->shapes[rec_type - RECORD_TYPE_BASE];
                    int fc = shape->field_count;
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    for (int f = 0; f < fc; f++) {
                        bin_ldr_off(&c, 11, 10, 32 + f * 8);
                        if (f == 0) {
                            bin_sub_imm(&c, 9, 20, 1);
                        } else {
                            bin_add_imm(&c, 9, 20, f - 1);
                        }
                        bin_str_stack(&c, 11, 19, 9);
                    }
                    bin_mov_reg(&c, 0, 10);
                    bin_bl(&c, heap[HEAP_FREE]);
                    if (fc > 1) bin_add_imm(&c, 20, 20, fc - 1);
                    break;
                }
                case OP_MAP_NEW:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, heap[HEAP_MAP_NEW]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_MAP_PUT:
                    /* Map and key stay, value slot becomes found.
                       Growth may move the map, so store it back. */
                    bin_sub_imm(&c, 9, 20, 3);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 2, 19, 9);
                    bin_bl(&c, heap[HEAP_MAP_PUT]);
                    bin_sub_imm(&c, 9, 20, 3);
                    bin_str_stack(&c, 1, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_MAP_GET:
                    /* Map and key stay below value and found. */
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_MAP_GET]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_str_stack(&c, 1, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_MAP_REMOVE:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, heap[HEAP_MAP_REMOVE]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_MAP_LEN:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 10, 19, 9);
                    bin_ldr_off(&c, 10, 10, 0);
                    bin_str_stack(&c, 10, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_CLOCK_MS:
                    bin_bl(&c, io[IO_CLOCK]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_RANDOM_INT:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, io[IO_RANDOM]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_READ_LINE:
                    bin_movz(&c, 0, 0, 0);
                    bin_bl(&c, io[IO_READ_STDIN]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_str_stack(&c, 1, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_READ_INT:
                    bin_bl(&c, io[IO_READ_INT]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_str_stack(&c, 1, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_FILE_OPEN:
                    /* Path below mode; both consumed, file and
                       ok take their place. */
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, io[IO_FILE_OPEN]);
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_str_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 1, 19, 9);
                    break;
                case OP_FILE_READ_LINE:
                    /* File stays below string and ok. */
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, io[IO_FILE_READ]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_str_stack(&c, 1, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_FILE_WRITE_STRING:
                    /* File and string stay below ok. */
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, io[IO_FILE_WRITE]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_FILE_CLOSE:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, io[IO_FILE_CLOSE]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;

                case OP_GFX_NEW: case OP_GFX_CLEAR: case OP_GFX_SET:
                case OP_GFX_RECT: case OP_GFX_LINE: case OP_GFX_DISC:
                case OP_GFX_GET: case OP_GFX_SAVE_PPM:
                case OP_GFX_BLIT: {
                    int nargs = in->op == OP_GFX_NEW ||
                                in->op == OP_GFX_CLEAR ||
                                in->op == OP_GFX_SAVE_PPM ? 2 :
                                in->op == OP_GFX_GET ? 3 :
                                in->op == OP_GFX_SET ||
                                in->op == OP_GFX_BLIT ? 4 :
                                in->op == OP_GFX_DISC ? 5 : 6;
                    for (int k = 0; k < nargs; k++) {
                        bin_sub_imm(&c, 9, 20, nargs - k);
                        bin_ldr_stack(&c, k, 19, 9);
                    }
                    bin_bl(&c, gfx[in->op == OP_GFX_NEW ? GFX_NEW :
                                   in->op == OP_GFX_CLEAR ? GFX_CLEAR :
                                   in->op == OP_GFX_SET ? GFX_PUT :
                                   in->op == OP_GFX_RECT ? GFX_RECT :
                                   in->op == OP_GFX_LINE ? GFX_LINE :
                                   in->op == OP_GFX_DISC ? GFX_DISC :
                                   in->op == OP_GFX_GET ? GFX_GET :
                                   in->op == OP_GFX_SAVE_PPM ? GFX_SAVE :
                                   GFX_BLIT]);
                    if (in->op == OP_GFX_NEW) {
                        bin_sub_imm(&c, 9, 20, 2);
                        bin_str_stack(&c, 0, 19, 9);
                        bin_sub_imm(&c, 9, 20, 1);
                        bin_str_stack(&c, 1, 19, 9);
                    } else if (in->op == OP_GFX_GET) {
                        bin_sub_imm(&c, 9, 20, 2);
                        bin_str_stack(&c, 0, 19, 9);
                        bin_sub_imm(&c, 20, 20, 1);
                    } else if (in->op == OP_GFX_SAVE_PPM) {
                        bin_str_stack(&c, 0, 19, 20);
                        bin_add_imm(&c, 20, 20, 1);
                    } else {
                        int drop = in->op == OP_GFX_CLEAR ? 1 :
                                   in->op == OP_GFX_BLIT ? 2 :
                                   in->op == OP_GFX_SET ? 3 :
                                   in->op == OP_GFX_DISC ? 4 : 5;
                        bin_sub_imm(&c, 20, 20, drop);
                    }
                    break;
                }
                case OP_GFX_WIDTH: case OP_GFX_HEIGHT:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_ldr_off(&c, 0, 0,
                                in->op == OP_GFX_WIDTH ? 8 : 16);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_GFX_WINDOW_OPEN:
                    /* Title stays; width and height slots become
                       window and ok. */
                    bin_sub_imm(&c, 9, 20, 3);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 2, 19, 9);
                    bin_bl(&c, win[WIN_OPEN]);
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_str_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 1, 19, 9);
                    break;
                case OP_GFX_PRESENT:
                    bin_sub_imm(&c, 9, 20, 2);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 1, 19, 9);
                    bin_bl(&c, win[WIN_PRESENT]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_GFX_POLL_KEY:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, win[WIN_POLL]);
                    bin_str_stack(&c, 0, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    bin_str_stack(&c, 1, 19, 20);
                    bin_add_imm(&c, 20, 20, 1);
                    break;
                case OP_GFX_WINDOW_CLOSE:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, win[WIN_CLOSE]);
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_str_stack(&c, 0, 19, 9);
                    break;
                case OP_GFX_SLEEP_MS:
                    bin_sub_imm(&c, 9, 20, 1);
                    bin_ldr_stack(&c, 0, 19, 9);
                    bin_bl(&c, win[WIN_SLEEP]);
                    bin_sub_imm(&c, 20, 20, 1);
                    break;
                default:
                    break;
            }
        }
        free(depths); free(types);
        /* Fall-off-the-end return, like emit-asm. */
        bin_movz(&c, 0, 0, 0);
        bin_sp_adjust(&c, frame, false);
        bin_ldp_post(&c, 21, 22);
        bin_ldp_post(&c, 19, 20);
        bin_ldp_post(&c, 29, 30);
        bin_ret(&c);
    }

    /* Trap stubs: load message and length, branch to trap helper. */
    for (int i = 0; i < TRAP_COUNT; i++) {
        bin_set_label(&c, lbl_trap_stub[i]);
        bin_adr_data(&c, 0, DATA_MSG_OVERFLOW + (size_t)i);
        bin_movz(&c, 1, strlen(bin_messages[DATA_MSG_OVERFLOW + i]), 0);
        bin_b(&c, lbl_trap);
    }

    /* Data bytes: fixed strings, then program string literals as
       UTF-8 with a zero terminator, in the same scan order. */
    size_t data_cap = 256, data_len = 0;
    uint8_t *data = xmalloc(data_cap);
    size_t data_total = DATA_FIXED_COUNT + string_count + 1 +
                        (mac_window ? WS_COUNT
                                    : uses_window ? LS_COUNT : 0);
    size_t *data_offset = xmalloc(data_total * sizeof(size_t));
    #define DATA_PUSH(byte) do { \
        if (data_len == data_cap) { \
            data_cap *= 2; data = xrealloc(data, data_cap); \
        } \
        data[data_len++] = (uint8_t)(byte); \
    } while (0)
    for (int i = 0; i < DATA_FIXED_COUNT; i++) {
        data_offset[i] = data_len;
        for (const char *p = bin_messages[i]; *p; p++) DATA_PUSH(*p);
        DATA_PUSH(0);
    }
    size_t string_index = 0;
    for (size_t i = 0; i < prog->func_count; i++) {
        Function *fn = &prog->funcs[i];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            if (in->op != OP_PUSH_STRING) continue;
            data_offset[DATA_FIXED_COUNT + string_index++] = data_len;
            for (size_t k = 0; k < in->str_len; k++) {
                char buf[8];
                int len = encode_utf8(in->str[k], buf);
                for (int j = 0; j < len; j++) DATA_PUSH(buf[j]);
            }
            DATA_PUSH(0);
        }
    }
    /* Shape metadata after strings, aligned: 72 bytes per shape,
       field count byte, then field type bytes. */
    while (data_len % 8 != 0) DATA_PUSH(0);
    data_offset[shape_meta_label] = data_len;
    for (size_t i = 0; i < prog->shape_count; i++) {
        Shape *shape = &prog->shapes[i];
        DATA_PUSH(shape->field_count);
        for (int f = 0; f < 64; f++) {
            DATA_PUSH(f < shape->field_count
                          ? shape->field_types[f] : 0);
        }
        for (int f = 0; f < 7; f++) DATA_PUSH(0);
    }
    /* Window runtime strings, only in window-using binaries,
       so every other program keeps its exact data layout. */
    if (uses_window) {
        int count = macos ? WS_COUNT : LS_COUNT;
        for (int i = 0; i < count; i++) {
            data_offset[win_str_base + (size_t)i] = data_len;
            const char *s = macos ? win_strings[i]
                                  : linux_win_strings[i];
            for (const char *p = s; *p; p++) DATA_PUSH(*p);
            DATA_PUSH(0);
        }
    }
    #undef DATA_PUSH

    /* Layout. ELF: header 64, program header 56, code, padding to
       8, data; one PT_LOAD covers the file at 0x400000.
       Mach-O without a window: header 32 plus 344 bytes of load
       commands, code, padding to 8, data, padding to a 16384
       byte page (the Apple Silicon page size), then the ad-hoc
       code signature in __LINKEDIT, exactly as before.
       Mach-O with a window (iteration 19): 680 bytes of load
       commands, __TEXT as above, then one __DATA page (GOT slots
       and window globals, read-write, never executable), then
       __LINKEDIT holding the 24 byte dyld bind stream and the
       signature. The signature hashes every page before it,
       including the bind stream, so codeLimit is the signature
       offset; execSegLimit stays the __TEXT size. */
    const uint64_t base = 0x400000;
    const size_t header_size = macos ? (mac_window ? 712 : 376)
                                     : 64 + 56;
    size_t code_offset = header_size;
    size_t code_bytes = c.count * 4;
    size_t data_file_offset = (code_offset + code_bytes + 7) & ~(size_t)7;
    size_t content_end = data_file_offset + data_len;
    /* Mach-O signature geometry, fixed before hashing: the
       CodeDirectory header is 96 bytes (version 0x20400), then the
       identifier, then one SHA-256 hash per 16384 byte page. The
       last page may be partial when bind data precedes the
       signature; its hash covers the bytes up to codeLimit. */
    const size_t macho_page = 16384;
    size_t text_size = (content_end + macho_page - 1) &
                       ~(macho_page - 1);
    size_t data_seg_size = mac_window ? macho_page : 0;
    size_t linkedit_off = text_size + data_seg_size;
    size_t bind_len = mac_window ? 24 : 0;
    size_t sig_offset = (linkedit_off + bind_len + 15) & ~(size_t)15;
    size_t code_slots = (sig_offset + macho_page - 1) / macho_page;
    const char *sign_ident = "machina";
    size_t ident_len = strlen(sign_ident) + 1;
    size_t hash_offset = 96 + ident_len;
    size_t cd_length = hash_offset + code_slots * 32;
    size_t sig_size = 20 + cd_length;   /* superblob header+index+CD */
    size_t total_size = macos ? sig_offset + sig_size : content_end;

    /* Resolve every fixup numerically. Branch offsets are in
       instruction units from the branch itself. ADR offset is a
       byte offset from the ADR instruction to the data. */
    int rc = 0;
    for (size_t i = 0; i < c.fixup_count && rc == 0; i++) {
        size_t at = c.fixups[i].at;
        int kind = c.fixups[i].kind;
        size_t label = c.fixups[i].label;
        if (kind == 5) {
            /* adrp to the __DATA globals page: the page of
               text_size, where the GOT slots and globals live.
               The segment is page aligned in file and memory, so
               file offsets give the page distance directly. */
            int64_t target = (int64_t)text_size;
            int64_t here = (int64_t)(code_offset + at * 4);
            int64_t pages = (target >> 12) - (here >> 12);
            if (pages < -(1 << 20) || pages >= (1 << 20)) {
                rc = fail("E303: emit-bin program too large for "
                          "ADRP addressing; the interpreter runs it");
                break;
            }
            uint64_t u = (uint64_t)pages & 0x1FFFFF;
            c.words[at] |= (uint32_t)((u & 3) << 29) |
                           (uint32_t)(((u >> 2) & 0x7FFFF) << 5);
        } else if (kind == 6) {
            /* adr to a code label: the drawRect and delegate
               method implementations. */
            int64_t target = c.labels[label];
            if (target < 0) {
                rc = fail("E303: emit-bin internal label missing");
                break;
            }
            int64_t off = (int64_t)(code_offset + (size_t)target * 4) -
                          (int64_t)(code_offset + at * 4);
            if (off < -(1 << 20) || off >= (1 << 20)) {
                rc = fail("E303: emit-bin program too large for ADR "
                          "addressing; the interpreter runs it");
                break;
            }
            uint64_t u = (uint64_t)off & 0x1FFFFF;
            c.words[at] |= (uint32_t)((u & 3) << 29) |
                           (uint32_t)(((u >> 2) & 0x7FFFF) << 5);
        } else if (kind == 3) {
            int64_t target = (int64_t)(data_file_offset +
                                       data_offset[label]);
            int64_t here = (int64_t)(code_offset + at * 4);
            int64_t off = target - here;
            if (off < -(1 << 20) || off >= (1 << 20)) {
                rc = fail("E303: emit-bin program too large for ADR "
                          "addressing; the interpreter runs it");
                break;
            }
            uint64_t u = (uint64_t)off & 0x1FFFFF;
            c.words[at] |= (uint32_t)((u & 3) << 29) |
                           (uint32_t)(((u >> 2) & 0x7FFFF) << 5);
        } else {
            int64_t target = c.labels[label];
            if (target < 0) {
                rc = fail("E303: emit-bin internal label missing");
                break;
            }
            int64_t off = target - (int64_t)at;
            if (kind == 2 || kind == 4) {
                if (off < -(1 << 18) || off >= (1 << 18)) {
                    rc = fail("E303: emit-bin branch out of range");
                    break;
                }
                c.words[at] |= (uint32_t)((uint64_t)off & 0x7FFFF) << 5;
            } else {
                if (off < -(1 << 25) || off >= (1 << 25)) {
                    rc = fail("E303: emit-bin branch out of range");
                    break;
                }
                c.words[at] |= (uint32_t)((uint64_t)off & 0x3FFFFFF);
            }
        }
    }

    if (rc == 0) {
        uint8_t *image = xcalloc(total_size, 1);
        #define PUT16(off, v) do { \
            image[off] = (uint8_t)((v) & 0xff); \
            image[(off) + 1] = (uint8_t)(((v) >> 8) & 0xff); \
        } while (0)
        #define PUT32(off, v) do { \
            for (int b = 0; b < 4; b++) \
                image[(off) + b] = (uint8_t)(((uint64_t)(v) >> (8 * b)) & 0xff); \
        } while (0)
        #define PUT64(off, v) do { \
            for (int b = 0; b < 8; b++) \
                image[(off) + b] = (uint8_t)(((uint64_t)(v) >> (8 * b)) & 0xff); \
        } while (0)
        /* Code signing structures are big endian, unlike Mach-O. */
        #define PUT32BE(off, v) do { \
            for (int b = 0; b < 4; b++) \
                image[(off) + b] = (uint8_t)(((uint64_t)(v) >> (8 * (3 - b))) & 0xff); \
        } while (0)
        #define PUT64BE(off, v) do { \
            for (int b = 0; b < 8; b++) \
                image[(off) + b] = (uint8_t)(((uint64_t)(v) >> (8 * (7 - b))) & 0xff); \
        } while (0)
        for (size_t i = 0; i < c.count; i++) {
            PUT32(code_offset + i * 4, c.words[i]);
        }
        memcpy(image + data_file_offset, data, data_len);
        if (macos) {
            /* Mach-O 64, ARM64, written byte by byte. Without a
               window there are no imports: the program talks to
               the kernel with syscalls, so dyld only has to load
               __TEXT and call LC_MAIN. With a window, exactly two
               symbols are bound from libSystem, _dlopen and
               _dlsym, into GOT slots in __DATA; AppKit,
               CoreGraphics, and libobjc are dlopened from fixed
               system paths by the emitted runtime. Nothing else
               is bound, and the bind stream is 24 bytes. */
            const uint64_t vm_base = 0x100000000ULL;
            PUT32(0, 0xFEEDFACFu);       /* MH_MAGIC_64 */
            PUT32(4, 0x0100000Cu);       /* CPU_TYPE_ARM64 */
            PUT32(8, 0);                 /* CPU_SUBTYPE_ARM64_ALL */
            PUT32(12, 2);                /* MH_EXECUTE */
            PUT32(16, mac_window ? 10 : 7);   /* load commands */
            PUT32(20, mac_window ? 680 : 344);
            /* NOUNDEFS only when nothing is bound. */
            PUT32(24, mac_window ? 0x200084u : 0x200085u);
            PUT32(28, 0);                /* reserved */
            size_t lc = 32;              /* load command cursor */
            /* LC_SEGMENT_64 __TEXT with one __text section. */
            PUT32(lc, 0x19); PUT32(lc + 4, 152);
            memcpy(image + lc + 8, "__TEXT", 7);
            PUT64(lc + 24, vm_base);
            PUT64(lc + 32, text_size);   /* vmsize */
            PUT64(lc + 40, 0);           /* fileoff */
            PUT64(lc + 48, text_size);   /* filesize */
            PUT32(lc + 56, 5); PUT32(lc + 60, 5);  /* r-x */
            PUT32(lc + 64, 1);           /* nsects */
            PUT32(lc + 68, 0);           /* flags */
            memcpy(image + lc + 72, "__text", 7);
            memcpy(image + lc + 88, "__TEXT", 7);
            PUT64(lc + 104, vm_base + code_offset);
            PUT64(lc + 112, content_end - code_offset);
            PUT32(lc + 120, code_offset);
            PUT32(lc + 124, 2);          /* align 2^2 */
            PUT32(lc + 128, 0); PUT32(lc + 132, 0);
            PUT32(lc + 136, 0x80000400u);
            lc += 152;
            if (mac_window) {
                /* LC_SEGMENT_64 __DATA: GOT slots then window
                   globals. Read-write, never executable. One
                   page in file and memory, starting zero except
                   the two GOT slots dyld fills. */
                PUT32(lc, 0x19); PUT32(lc + 4, 232);
                memcpy(image + lc + 8, "__DATA", 7);
                PUT64(lc + 24, vm_base + text_size);
                PUT64(lc + 32, macho_page);
                PUT64(lc + 40, text_size);
                PUT64(lc + 48, macho_page);
                PUT32(lc + 56, 3); PUT32(lc + 60, 3);  /* rw- */
                PUT32(lc + 64, 2);       /* nsects */
                PUT32(lc + 68, 0);
                memcpy(image + lc + 72, "__got", 6);
                memcpy(image + lc + 88, "__DATA", 7);
                PUT64(lc + 104, vm_base + text_size);
                PUT64(lc + 112, 16);     /* two GOT slots */
                PUT32(lc + 120, text_size);
                PUT32(lc + 124, 3);      /* align 2^3 */
                PUT32(lc + 128, 0); PUT32(lc + 132, 0);
                PUT32(lc + 136, 6);      /* S_NON_LAZY_SYMBOL_POINTERS */
                memcpy(image + lc + 152, "__data", 7);
                memcpy(image + lc + 168, "__DATA", 7);
                PUT64(lc + 184, vm_base + text_size + 16);
                PUT64(lc + 192, WG_GLOBALS_SIZE - 16);
                PUT32(lc + 200, text_size + 16);
                PUT32(lc + 204, 3);
                PUT32(lc + 208, 0); PUT32(lc + 212, 0);
                PUT32(lc + 216, 0);
                lc += 232;
            }
            /* LC_SEGMENT_64 __LINKEDIT: the bind stream when a
               window is used, then the signature. */
            PUT32(lc, 0x19); PUT32(lc + 4, 72);
            memcpy(image + lc + 8, "__LINKEDIT", 11);
            PUT64(lc + 24, vm_base + linkedit_off);
            PUT64(lc + 32, macho_page);  /* vmsize */
            PUT64(lc + 40, linkedit_off);
            PUT64(lc + 48, sig_offset + sig_size - linkedit_off);
            PUT32(lc + 56, 1); PUT32(lc + 60, 1);  /* read only */
            PUT32(lc + 64, 0); PUT32(lc + 68, 0);
            lc += 72;
            if (mac_window) {
                /* LC_DYLD_INFO_ONLY: bind opcodes only, no
                   rebase, weak, lazy, or export data. The
                   stream, byte by byte:
                     0x11  SET_DYLIB_ORDINAL_IMM, library 1
                     0x40  SET_SYMBOL_TRAILING_FLAGS_IMM, flags 0
                     "_dlopen\0"
                     0x51  SET_TYPE_IMM, BIND_TYPE_POINTER
                     0x71  SET_SEGMENT_AND_OFFSET_ULEB, segment 1
                           (__DATA, the second segment command)
                     0x00  offset ULEB 0, the first GOT slot
                     0x90  DO_BIND, offset advances 8
                     0x40  SET_SYMBOL_TRAILING_FLAGS_IMM, flags 0
                     "_dlsym\0"
                     0x90  DO_BIND at offset 8, the second slot
                     0x00  DONE
                   Library ordinal 1 is libSystem, the first and
                   only dylib load command, in two-level
                   namespace binding. No other symbol is bound. */
                static const uint8_t bind_stream[24] = {
                    0x11, 0x40, '_', 'd', 'l', 'o', 'p', 'e', 'n', 0,
                    0x51, 0x71, 0x00, 0x90,
                    0x40, '_', 'd', 'l', 's', 'y', 'm', 0,
                    0x90, 0x00
                };
                memcpy(image + linkedit_off, bind_stream, 24);
                PUT32(lc, 0x22); PUT32(lc + 4, 48);
                PUT32(lc + 8, 0); PUT32(lc + 12, 0);    /* rebase */
                PUT32(lc + 16, linkedit_off);
                PUT32(lc + 20, 24);                     /* bind */
                PUT32(lc + 24, 0); PUT32(lc + 28, 0);   /* weak */
                PUT32(lc + 32, 0); PUT32(lc + 36, 0);   /* lazy */
                PUT32(lc + 40, 0); PUT32(lc + 44, 0);   /* export */
                lc += 48;
                /* LC_LOAD_DYLIB libSystem, the only library. */
                PUT32(lc, 0xC); PUT32(lc + 4, 56);
                PUT32(lc + 8, 24);       /* name offset */
                PUT32(lc + 12, 2);       /* timestamp */
                PUT32(lc + 16, 0x00010000u);  /* current 1.0.0 */
                PUT32(lc + 20, 0x00010000u);  /* compat 1.0.0 */
                memcpy(image + lc + 24, "/usr/lib/libSystem.B.dylib",
                       27);
                lc += 56;
            }
            /* LC_LOAD_DYLINKER */
            PUT32(lc, 0xE); PUT32(lc + 4, 32); PUT32(lc + 8, 12);
            memcpy(image + lc + 12, "/usr/lib/dyld", 14);
            lc += 32;
            /* LC_UUID, derived from the code and data bytes so the
               same program always gets the same identity. */
            PUT32(lc, 0x1B); PUT32(lc + 4, 24);
            {
                Sha256 hs;
                unsigned char digest[32];
                sha256_init(&hs);
                sha256_update(&hs, image + code_offset,
                              content_end - code_offset);
                sha256_final(&hs, digest);
                memcpy(image + lc + 8, digest, 16);
                image[lc + 8 + 6] =
                    (uint8_t)((image[lc + 8 + 6] & 0x0F) | 0x40);
                image[lc + 8 + 8] =
                    (uint8_t)((image[lc + 8 + 8] & 0x3F) | 0x80);
            }
            lc += 24;
            /* LC_BUILD_VERSION: macOS 11 is the first Apple
               Silicon release, so it is the honest minimum. */
            PUT32(lc, 0x32); PUT32(lc + 4, 24);
            PUT32(lc + 8, 1);            /* PLATFORM_MACOS */
            PUT32(lc + 12, 0x000B0000u); /* minos 11.0 */
            PUT32(lc + 16, 0x000B0000u); /* sdk 11.0 */
            PUT32(lc + 20, 0);           /* ntools */
            lc += 24;
            /* LC_MAIN: dyld calls the entry like main; our stub
               exits by syscall with the entry return as exit code. */
            PUT32(lc, 0x80000028u); PUT32(lc + 4, 24);
            PUT64(lc + 8, code_offset);  /* entryoff */
            PUT64(lc + 16, 0);           /* stacksize: default */
            lc += 24;
            /* LC_CODE_SIGNATURE */
            PUT32(lc, 0x1D); PUT32(lc + 4, 16);
            PUT32(lc + 8, sig_offset);   /* dataoff */
            PUT32(lc + 12, sig_size);    /* datasize */
            lc += 16;
            /* Ad-hoc signature, written by Machina: an embedded
               signature superblob holding one CodeDirectory with
               SHA-256 hashes of every 16384 byte page before it.
               16384 is the Apple Silicon page size, so the hash
               pages match the pages the kernel maps. Ad-hoc means
               no identity and no CMS blob: enough for a locally
               built binary to run, not Developer ID signing and
               not notarization. With a window, codeLimit covers
               __TEXT, the __DATA page as written, and the bind
               stream; execSegLimit stays the executable __TEXT. */
            size_t sig = sig_offset;
            size_t cd = sig + 20;
            PUT32BE(sig, 0xFADE0CC0u);   /* CSMAGIC_EMBEDDED_SIGNATURE */
            PUT32BE(sig + 4, sig_size);
            PUT32BE(sig + 8, 1);         /* one blob */
            PUT32BE(sig + 12, 0);        /* CSSLOT_CODEDIRECTORY */
            PUT32BE(sig + 16, 20);       /* offset of CodeDirectory */
            PUT32BE(cd, 0xFADE0C02u);    /* CSMAGIC_CODEDIRECTORY */
            PUT32BE(cd + 4, cd_length);
            PUT32BE(cd + 8, 0x20400u);   /* version: exec segment */
            PUT32BE(cd + 12, 0x2u);      /* CS_ADHOC */
            PUT32BE(cd + 16, hash_offset);
            PUT32BE(cd + 20, 96);        /* identOffset */
            PUT32BE(cd + 24, 0);         /* nSpecialSlots */
            PUT32BE(cd + 28, code_slots);
            PUT32BE(cd + 32, sig_offset); /* codeLimit */
            image[cd + 36] = 32;         /* hashSize */
            image[cd + 37] = 2;          /* CS_HASHTYPE_SHA256 */
            image[cd + 38] = 0;          /* platform */
            image[cd + 39] = 14;         /* pageSize log2: 16384 */
            /* spare2, scatterOffset, teamOffset, spare3,
               codeLimit64 stay zero. */
            PUT64BE(cd + 64, 0);         /* execSegBase */
            PUT64BE(cd + 72, text_size); /* execSegLimit */
            PUT64BE(cd + 80, 1);         /* CS_EXECSEG_MAIN_BINARY */
            /* runtime and preEncryptOffset stay zero: no hardened
               runtime claim is made. */
            memcpy(image + cd + 96, sign_ident, ident_len);
            for (size_t pg = 0; pg < code_slots; pg++) {
                size_t page_off = pg * macho_page;
                size_t page_len = sig_offset - page_off;
                if (page_len > macho_page) page_len = macho_page;
                Sha256 hs;
                sha256_init(&hs);
                sha256_update(&hs, image + page_off, page_len);
                sha256_final(&hs,
                             image + cd + hash_offset + pg * 32);
            }
        } else {
            /* ELF64 header, little endian, written byte by byte. */
            image[0] = 0x7f; image[1] = 'E'; image[2] = 'L';
            image[3] = 'F';
            image[4] = 2;            /* ELFCLASS64 */
            image[5] = 1;            /* little endian */
            image[6] = 1;            /* version */
            PUT16(16, 2);            /* ET_EXEC */
            PUT16(18, 183);          /* EM_AARCH64 */
            PUT32(20, 1);            /* version */
            PUT64(24, base + code_offset);   /* entry */
            PUT64(32, 64);           /* program header offset */
            PUT64(40, 0);            /* no section headers */
            PUT32(48, 0);            /* flags */
            PUT16(52, 64);           /* ELF header size */
            PUT16(54, 56);           /* program header size */
            PUT16(56, 1);            /* one program header */
            PUT16(58, 0);
            PUT16(60, 0);
            PUT16(62, 0);
            /* Program header: one PT_LOAD, read and execute. */
            PUT32(64, 1);            /* PT_LOAD */
            PUT32(68, 5);            /* PF_R | PF_X */
            PUT64(72, 0);            /* offset */
            PUT64(80, base);         /* virtual address */
            PUT64(88, base);         /* physical address */
            PUT64(96, total_size);   /* file size */
            PUT64(104, total_size);  /* memory size */
            PUT64(112, 0x1000);      /* alignment */
        }
        #undef PUT16
        #undef PUT32
        #undef PUT64
        #undef PUT32BE
        #undef PUT64BE
        FILE *out = fopen(out_path, "wb");
        if (!out) {
            rc = fail("cannot write %s", out_path);
        } else {
            if (fwrite(image, 1, total_size, out) != total_size) {
                rc = fail("cannot write %s", out_path);
            }
            fclose(out);
            if (rc == 0) chmod(out_path, 0755);
        }
        free(image);
    }
    free(data);
    free(data_offset);
    free(string_label);
    for (size_t i = 0; i < prog->func_count; i++) free(lbl_instr[i]);
    free(lbl_instr);
    free(lbl_fn);
    free(c.words);
    free(c.labels);
    free(c.fixups);
    return rc;
}

static int cmd_pack(const char *in_path, const char *out_path) {
    Tokens tokens;
    Program prog;
    if (load_program(in_path, &tokens, &prog) != 0) return -1;
    /* Only a sealed, checked program may be packed for distribution. */
    if (check_program(&prog, &tokens) != 0) {
        free_program(&prog); free_tokens(&tokens);
        return -1;
    }
    /* Dead functions cost zero bytes in distribution: reachability
       over the numeric call graph decides what ships, and the packed
       program is resealed over exactly the numbers it carries. */
    bool *reachable = xcalloc(prog.func_count, sizeof(bool));
    size_t *work = xmalloc(prog.func_count * sizeof(size_t));
    size_t work_count = 0;
    for (size_t i = 0; i < prog.func_count; i++) {
        if (prog.funcs[i].id == prog.entry_id) {
            reachable[i] = true;
            work[work_count++] = i;
        }
    }
    while (work_count > 0) {
        Function *fn = &prog.funcs[work[--work_count]];
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            if (fn->instrs[pc].op != OP_CALL) continue;
            Function *callee = find_function(&prog, fn->instrs[pc].ops[0]);
            size_t ci = (size_t)(callee - prog.funcs);
            if (!reachable[ci]) {
                reachable[ci] = true;
                work[work_count++] = ci;
            }
        }
    }
    free(work);
    size_t kept = 0;
    for (size_t i = 0; i < prog.func_count; i++) {
        if (reachable[i]) kept++;
    }

    /* Rebuild the token stream with only reachable functions. */
    Tokens out = { NULL, NULL, NULL, 0, 0 };
    size_t cap = 0;
    #define EMIT(v) do { \
        if (out.count == cap) { \
            cap = cap ? cap * 2 : 256; \
            out.values = xrealloc(out.values, cap * sizeof(uint64_t)); \
        } \
        out.values[out.count++] = (uint64_t)(v); \
    } while (0)
    /* Shapes used by kept functions, transitively through fields.
       Dead shapes cost zero bytes too. */
    bool *shape_used = xcalloc(prog.shape_count ? prog.shape_count : 1,
                               sizeof(bool));
    for (size_t i = 0; i < prog.func_count; i++) {
        if (!reachable[i]) continue;
        Function *fn = &prog.funcs[i];
        for (int pi = 0; pi < fn->param_count; pi++) {
            if (fn->param_types[pi] >= RECORD_TYPE_BASE) {
                shape_used[fn->param_types[pi] - RECORD_TYPE_BASE] = true;
            }
        }
        if (fn->return_type >= RECORD_TYPE_BASE) {
            shape_used[fn->return_type - RECORD_TYPE_BASE] = true;
        }
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            if (fn->instrs[pc].op == OP_RECORD_NEW) {
                Shape *shape = find_shape(&prog, fn->instrs[pc].ops[0]);
                shape_used[shape - prog.shapes] = true;
            }
        }
    }
    for (bool grew = true; grew;) {
        grew = false;
        for (size_t i = 0; i < prog.shape_count; i++) {
            if (!shape_used[i]) continue;
            for (int fi = 0; fi < prog.shapes[i].field_count; fi++) {
                int code = prog.shapes[i].field_types[fi];
                if (code >= RECORD_TYPE_BASE &&
                    !shape_used[code - RECORD_TYPE_BASE]) {
                    shape_used[code - RECORD_TYPE_BASE] = true;
                    grew = true;
                }
            }
        }
    }
    size_t shapes_kept = 0;
    for (size_t i = 0; i < prog.shape_count; i++) {
        if (shape_used[i]) shapes_kept++;
    }
    EMIT(MACHINA_FORMAT); EMIT(MACHINA_VERSION);
    EMIT(prog.entry_id); EMIT(kept); EMIT(shapes_kept);
    EMIT(0); EMIT(0); EMIT(0); EMIT(0);
    for (size_t i = 0; i < prog.shape_count; i++) {
        if (!shape_used[i]) continue;
        Shape *shape = &prog.shapes[i];
        EMIT(SHAPE_BEGIN); EMIT(shape->id); EMIT(shape->field_count);
        for (int fi = 0; fi < shape->field_count; fi++) {
            EMIT(type_token(&prog, shape->field_types[fi]));
        }
    }
    free(shape_used);
    for (size_t i = 0; i < prog.func_count; i++) {
        if (!reachable[i]) continue;
        Function *fn = &prog.funcs[i];
        EMIT(FUNC_BEGIN); EMIT(fn->id); EMIT(fn->param_count);
        for (int pi = 0; pi < fn->param_count; pi++) {
            EMIT(type_token(&prog, fn->param_types[pi]));
        }
        EMIT(fn->local_count); EMIT(type_token(&prog, fn->return_type));
        EMIT(fn->effects); EMIT(fn->instr_count);
        for (size_t pc = 0; pc < fn->instr_count; pc++) {
            Instr *in = &fn->instrs[pc];
            EMIT(in->op);
            if (in->op == OP_PUSH_STRING) {
                EMIT(in->str_len);
                for (size_t si = 0; si < in->str_len; si++) {
                    EMIT(in->str[si]);
                }
            } else {
                int oc = operand_count(in->op);
                for (int oi = 0; oi < oc; oi++) EMIT(in->ops[oi]);
            }
        }
        EMIT(FUNC_END);
    }
    #undef EMIT
    free(reachable);
    uint64_t digest[4];
    digest_tokens(&out, digest);
    for (int i = 0; i < 4; i++) out.values[5 + i] = digest[i];

    FILE *f = fopen(out_path, "wb");
    if (!f) {
        free(out.values);
        free_program(&prog); free_tokens(&tokens);
        return fail("cannot write %s", out_path);
    }
    fwrite(PACKED_MAGIC, 1, 4, f);
    size_t bytes = 4;
    for (size_t i = 0; i < out.count; i++) {
        uint64_t v = out.values[i];
        do {
            unsigned char byte = (unsigned char)(v & 0x7f);
            v >>= 7;
            if (v) byte |= 0x80;
            fputc(byte, f);
            bytes++;
        } while (v);
    }
    fclose(f);
    printf("packed %s into %s (%zu bytes, %zu of %zu functions)\n",
           in_path, out_path, bytes, kept, prog.func_count);
    free(out.values);
    free_program(&prog);
    free_tokens(&tokens);
    return 0;
}

static int cmd_unpack(const char *in_path, const char *out_path) {
    Tokens tokens;
    Program prog;
    if (load_program(in_path, &tokens, &prog) != 0) return -1;
    if (check_program(&prog, &tokens) != 0) {
        free_program(&prog); free_tokens(&tokens);
        return -1;
    }
    FILE *f = fopen(out_path, "wb");
    if (!f) {
        free_program(&prog); free_tokens(&tokens);
        return fail("cannot write %s", out_path);
    }
    for (size_t i = 0; i < tokens.count; i++) {
        fprintf(f, "%s%" PRIu64, i % 16 ? " " : (i ? "\n" : ""),
                tokens.values[i]);
    }
    fprintf(f, "\n");
    fclose(f);
    printf("unpacked %s into %s\n", in_path, out_path);
    free_program(&prog);
    free_tokens(&tokens);
    return 0;
}

static int cmd_seal(const char *path) {
    size_t len;
    char *src = read_file(path, &len);
    if (!src) return -1;
    if (is_packed(src, len)) {
        free(src);
        return fail("E008: seal works on numeric source; unpack first");
    }
    Tokens tokens;
    if (lex(src, len, &tokens) != 0) { free(src); return -1; }
    if (tokens.count < HEADER_TOKENS + 1 ||
        tokens.values[0] != MACHINA_FORMAT) {
        free(src); free_tokens(&tokens);
        return fail("E011: program must start with 1001 and a full header");
    }
    /* Refuse to seal a program that does not parse and check cleanly,
       apart from the seal itself. */
    Program prog;
    if (parse_program(&tokens, &prog) != 0) {
        free(src); free_tokens(&tokens);
        return -1;
    }
    uint64_t digest[4];
    digest_tokens(&tokens, digest);
    memcpy(prog.digest, digest, sizeof(digest));
    if (check_program(&prog, &tokens) != 0) {
        free_program(&prog); free(src); free_tokens(&tokens);
        return -1;
    }
    free_program(&prog);

    char digest_text[128];
    snprintf(digest_text, sizeof(digest_text),
             "%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64,
             digest[0], digest[1], digest[2], digest[3]);
    FILE *f = fopen(path, "wb");
    if (!f) {
        free(src); free_tokens(&tokens);
        return fail("cannot write %s", path);
    }
    fwrite(src, 1, tokens.span_start[5], f);
    fputs(digest_text, f);
    fwrite(src + tokens.span_end[8], 1, len - tokens.span_end[8], f);
    fclose(f);
    printf("sealed %s\n", path);
    free(src);
    free_tokens(&tokens);
    return 0;
}

/* Hidden test entry: machina selftest-float-format compares the
   exact formatter against the C library %.15g over crafted edge
   values, exact rounding ties, powers, subnormals, arithmetic
   results, and 250000 random bit patterns. It exists so the test
   suite can prove the algorithm; it is not a user command. */
static int selftest_float_format(void) {
    uint64_t compared = 0;
    uint64_t mismatches = 0;
    /* Compare one value; record the first mismatch in detail. */
    #define FLOAT_CHECK(value) do { \
        double v_ = (value); \
        char mine[64], ref[64]; \
        format_float_g15(v_, mine); \
        snprintf(ref, sizeof(ref), "%.15g", v_); \
        compared++; \
        if (strcmp(mine, ref) != 0) { \
            if (mismatches == 0) { \
                uint64_t b_; \
                memcpy(&b_, &v_, 8); \
                fprintf(stderr, "float format mismatch: bits %" \
                        PRIu64 " mine %s ref %s\n", b_, mine, ref); \
            } \
            mismatches++; \
        } \
    } while (0)
    static const uint64_t crafted_bits[] = {
        0x0000000000000000ULL, 0x8000000000000000ULL,
        0x7ff0000000000000ULL, 0xfff0000000000000ULL,
        0x7ff8000000000000ULL, 0xfff8000000000000ULL,
        0x7ff8000000000001ULL, 0xfff8000000000001ULL,
        0x7ff0000000000001ULL, 0xfff0000000000001ULL,
        0x0000000000000001ULL, 0x8000000000000001ULL,
        0x000fffffffffffffULL, 0x0010000000000000ULL,
        0x7fefffffffffffffULL, 0xffefffffffffffffULL,
        0x3ff0000000000000ULL, 0xbff0000000000000ULL,
        0x3fefffffffffffffULL, 0x4000000000000000ULL
    };
    for (size_t i = 0; i < sizeof(crafted_bits) / sizeof(uint64_t);
         i++) {
        double v;
        uint64_t b = crafted_bits[i];
        memcpy(&v, &b, 8);
        FLOAT_CHECK(v);
    }
    static const double crafted[] = {
        0.1, 0.2, 0.3, 1.0 / 3.0, 2.0 / 3.0, 3.141592653589793,
        2.718281828459045, 1e14, 1e15, 1e16, 999999999999999.0,
        9999999999999999.0, 123456789012345.0, 1234567890123456.0,
        0.0001, 0.00001, 0.000123456789012345678, 2.5e-5,
        1.000000000000005, 123.456e100, 123.456e-100,
        32769.0 / 32768.0, 32771.0 / 32768.0,
        -32769.0 / 32768.0, -32771.0 / 32768.0,
        1e308, 1e-308, 5e-324, 2.2250738585072014e-308,
        9007199254740992.0, 4503599627370496.5,
        0.5, 0.25, 0.125, 1024.0, 1048576.0
    };
    for (size_t i = 0; i < sizeof(crafted) / sizeof(double); i++) {
        FLOAT_CHECK(crafted[i]);
        FLOAT_CHECK(-crafted[i]);
    }
    for (int e = -1074; e <= 1023; e++) {
        FLOAT_CHECK(ldexp(1.0, e));
        FLOAT_CHECK(ldexp(1.5, e));
        FLOAT_CHECK(ldexp(1.9999999999999998, e));
    }
    for (int e = -323; e <= 308; e++) {
        double p = pow(10.0, (double)e);
        FLOAT_CHECK(p);
        FLOAT_CHECK(p * 9.99999999999999);
        FLOAT_CHECK(p * 1.23456789012345);
    }
    for (uint64_t k = 1; k <= 100000; k++) {
        uint64_t b = k;
        double v;
        memcpy(&v, &b, 8);
        FLOAT_CHECK(v);
    }
    uint64_t state = 0x9e3779b97f4a7c15ULL;
    for (int i = 0; i < 250000; i++) {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        uint64_t b = state * 0x2545f4914f6cdd1dULL;
        double v;
        memcpy(&v, &b, 8);
        FLOAT_CHECK(v);
        /* Arithmetic result from the same random stream. */
        double a = (double)(int64_t)(b >> 11) / 9007199254740992.0;
        double c = (double)(int64_t)(b & 0xfffff) + 1.0;
        FLOAT_CHECK(a * c);
        FLOAT_CHECK(a / c);
    }
    #undef FLOAT_CHECK
    printf("float format check: %" PRIu64 " compared, %" PRIu64
           " mismatches\n", compared, mismatches);
    return mismatches ? 1 : 0;
}

static void usage(void) {
    printf("Machina, a programming language in full numbers,\n"
           "understood and maintained by AI.\n\n"
           "  machina check   <file.machina|file.machbin>\n"
           "  machina run     [--max-steps N] [--max-allocs N] [--stats]\n"
           "                  [--allow-effects MASK] [--allow-dir DIR]\n"
           "                  <file>\n"
           "  machina explain [--raw] <file>  plain summary and\n"
           "                  readable pseudocode; --raw is the exact\n"
           "                  opcode disassembly\n"
           "  machina seal    <file.machina>\n"
           "  machina pack    <file.machina> <file.machbin>\n"
           "  machina verify  <file.machina>  one gate, one verdict\n"
           "  machina emit-asm [--target macos-arm64|linux-arm64]\n"
           "                   <file.machina> <file.s>  no C\n"
           "  machina emit-bin [--target linux-arm64|macos-arm64|\n"
           "                   windows-x64]\n"
           "                   <file.machina> <program>  no letters,\n"
           "                   no assembler, no linker\n"
           "  machina unpack  <file.machbin> <file.machina>\n"
           "  machina version\n\n"
           "Effects: 1 console, 2 input, 4 clock, 8 random, 16 file,\n"
           "32 graphics, 64 network, 128 audio. A run grants console,\n"
           "clock and random by default; stronger effects need an\n"
           "explicit --allow-effects grant. File effects are confined\n"
           "to --allow-dir, default the current directory.\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    const char *cmd = argv[1];

    if (strcmp(cmd, "version") == 0) {
        printf("machina (language format 3)\n");
        return 0;
    }
    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "--help") == 0) {
        usage();
        return 0;
    }
    if (strcmp(cmd, "selftest-float-format") == 0) {
        return selftest_float_format();
    }

    uint64_t max_steps = DEFAULT_MAX_STEPS;
    bool want_stats = false;
    bool explain_raw = false;
    uint64_t allowed_effects = DEFAULT_ALLOWED_EFFECTS;
    const char *paths[2] = { NULL, NULL };
    int path_count = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--max-steps") == 0 && i + 1 < argc) {
            max_steps = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--max-allocs") == 0 && i + 1 < argc) {
            g_max_allocs = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--stats") == 0) {
            want_stats = true;
        } else if (strcmp(argv[i], "--raw") == 0) {
            explain_raw = true;
        } else if (strcmp(argv[i], "--allow-effects") == 0 && i + 1 < argc) {
            allowed_effects = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--allow-dir") == 0 && i + 1 < argc) {
            g_allow_dir = argv[++i];
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            g_target = argv[++i];
            g_target_set = true;
        } else if (path_count < 2) {
            paths[path_count++] = argv[i];
        } else {
            usage();
            return 2;
        }
    }
    if (path_count < 1) { usage(); return 2; }
    const char *path = paths[0];

    if (strcmp(cmd, "seal") == 0) {
        if (cmd_seal(path) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            return 1;
        }
        return 0;
    }
    if (strcmp(cmd, "verify") == 0) {
        /* One gate, like rangular verify: every stage, one verdict.
           Ship only on PASS. */
        Tokens tokens;
        Program prog;
        printf("machina verify %s\n", path);
        if (load_program(path, &tokens, &prog) != 0) {
            printf("  seal and format  FAIL  %s\n", g_error);
            printf("verify: FAIL\n");
            free_program(&prog); free_tokens(&tokens);
            return 1;
        }
        printf("  seal and format  PASS\n");
        if (check_program(&prog, &tokens) != 0) {
            printf("  checker          FAIL  %s\n", g_error);
            printf("verify: FAIL\n");
            free_program(&prog); free_tokens(&tokens);
            return 1;
        }
        printf("  checker          PASS  types, ownership, effects, "
               "contracts\n");
        Function *entry = find_function(&prog, prog.entry_id);
        uint64_t declared = entry ? entry->effects : 0;
        if (declared & ~13ULL) {
            printf("  effects          NOTE  declared %" PRIu64
                   "; stronger effects need a runner grant\n",
                   declared);
        } else {
            printf("  effects          PASS  within default grant\n");
        }
        /* Native parity is about emit-bin, which covers the heap
           types and window opcodes on all three targets. Name
           every distinct instruction that still runs in the
           interpreter only. */
        uint64_t blocked_ops[64];
        size_t blocked_count = 0;
        for (size_t i = 0; i < prog.func_count; i++) {
            for (size_t pc = 0; pc < prog.funcs[i].instr_count; pc++) {
                uint64_t op = prog.funcs[i].instrs[pc].op;
                if (emit_bin_supported_target(op, 0)) continue;
                bool seen = false;
                for (size_t k = 0; k < blocked_count; k++) {
                    if (blocked_ops[k] == op) seen = true;
                }
                if (!seen && blocked_count < 64) {
                    blocked_ops[blocked_count++] = op;
                }
            }
        }
        if (blocked_count == 0) {
            printf("  native parity    PASS  emit-bin ready for "
                   "linux-arm64, macos-arm64, and windows-x64\n");
        } else {
            printf("  native parity    NOTE  interpreter only, "
                   "for now:");
            for (size_t k = 0; k < blocked_count; k++) {
                printf(" %s (%" PRIu64 ")%s",
                       opcode_name(blocked_ops[k]),
                       blocked_ops[k],
                       k + 1 < blocked_count ? "," : "");
            }
            printf("\n");
        }
        free_program(&prog); free_tokens(&tokens);
        printf("verify: PASS\n");
        return 0;
    }
    if (strcmp(cmd, "emit-bin") == 0) {
        if (path_count < 2) { usage(); return 2; }
        Tokens tokens;
        Program prog;
        if (load_program(paths[0], &tokens, &prog) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            return 1;
        }
        if (check_program(&prog, &tokens) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            free_program(&prog); free_tokens(&tokens);
            return 1;
        }
        const char *target = g_target_set ? g_target : "linux-arm64";
        if (emit_bin(&prog, paths[1], target) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            free_program(&prog); free_tokens(&tokens);
            return 1;
        }
        bool uses_maps = prog_uses_maps(&prog);
        bool uses_window = prog_uses_window(&prog);
        free_program(&prog); free_tokens(&tokens);
        printf("wrote %s\n", paths[1]);
        if (strcmp(target, "windows-x64") == 0) {
            printf("numeric x86-64 PE32+, no assembler, no linker, "
                   "imports written by Machina%s\n",
                   uses_window
                       ? (uses_maps
                              ? " (kernel32, user32, gdi32, plus "
                                "bcrypt for the map seed)"
                              : " (kernel32, user32, gdi32)")
                       : uses_maps
                       ? " (kernel32 plus bcrypt for the map seed)"
                       : " (kernel32)");
        } else if (strcmp(target, "macos-arm64") == 0) {
            printf("numeric ARM64 Mach-O, no assembler, no "
                   "linker%s\n",
                   uses_window
                       ? ", ad-hoc signed by Machina, "
                         "window binding for dlopen and dlsym only"
                       : ", ad-hoc signed by Machina");
        } else {
            printf("numeric ARM64 ELF, no assembler, no linker%s\n",
                   uses_window
                       ? ", X11 window over raw syscalls, "
                         "no library"
                       : "");
        }
        return 0;
    }
    if (strcmp(cmd, "emit-asm") == 0) {
        if (path_count < 2) { usage(); return 2; }
        Tokens tokens;
        Program prog;
        if (load_program(paths[0], &tokens, &prog) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            return 1;
        }
        if (check_program(&prog, &tokens) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            free_program(&prog); free_tokens(&tokens);
            return 1;
        }
        if (emit_asm(&prog, paths[1], g_target) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            free_program(&prog); free_tokens(&tokens);
            return 1;
        }
        free_program(&prog); free_tokens(&tokens);
        printf("wrote %s\n", paths[1]);
        printf("build: clang -o program %s\n", paths[1]);
        return 0;
    }
    if (strcmp(cmd, "pack") == 0 || strcmp(cmd, "unpack") == 0) {
        if (path_count < 2) { usage(); return 2; }
        int rc = strcmp(cmd, "pack") == 0
                     ? cmd_pack(paths[0], paths[1])
                     : cmd_unpack(paths[0], paths[1]);
        if (rc != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            return 1;
        }
        return 0;
    }

    Tokens tokens;
    Program prog;
    if (load_program(path, &tokens, &prog) != 0) {
        fprintf(stderr, "machina: %s\n", g_error);
        return 1;
    }

    int rc = 0;
    if (strcmp(cmd, "explain") == 0) {
        /* Explain is the human trust surface, so it refuses any
           program the checker refuses, broken seal included. A
           summary of an unchecked program would mislead. */
        if (check_program(&prog, &tokens) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            fprintf(stderr, "machina: explain refused; fix the "
                            "program and seal it first\n");
            rc = 1;
        } else if (explain_raw) {
            explain_raw_program(&prog);
        } else {
            explain_program(&prog, path);
        }
    } else if (strcmp(cmd, "check") == 0) {
        if (check_program(&prog, &tokens) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            rc = 1;
        } else {
            size_t total = 0;
            for (size_t i = 0; i < prog.func_count; i++) {
                total += prog.funcs[i].instr_count;
            }
            printf("OK: %zu function(s), %zu instruction(s), "
                   "%d warning(s)\n", prog.func_count, total, g_warnings);
        }
    } else if (strcmp(cmd, "run") == 0) {
        if (check_program(&prog, &tokens) != 0) {
            fprintf(stderr, "machina: %s\n", g_error);
            rc = 1;
        } else if ((find_function(&prog, prog.entry_id)->effects &
                    ~allowed_effects) != 0) {
            fprintf(stderr, "machina: E200: program declares effects %"
                    PRIu64 " but this run grants only %" PRIu64
                    "; grant more with --allow-effects if you trust it\n",
                    find_function(&prog, prog.entry_id)->effects,
                    allowed_effects);
            rc = 1;
        } else {
            int exit_code = 0;
            if (run_program(&prog, max_steps, &exit_code) != 0) {
                fprintf(stderr, "machina: %s\n", g_error);
                rc = 1;
            } else {
                rc = exit_code;
            }
            if (want_stats) {
                fprintf(stderr, "stats: %" PRIu64 " steps, %" PRIu64
                        " allocations, %" PRIu64 " bytes allocated\n",
                        g_steps, g_allocs, g_alloc_bytes);
            }
        }
    } else {
        usage();
        rc = 2;
    }

    free_program(&prog);
    free_tokens(&tokens);
    return rc;
}
