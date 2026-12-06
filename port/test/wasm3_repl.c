/*
 * wasm3_repl.c - the spec-test repl of wasm3's CLI, for the legacy-Windows
 * toolchains (netsurf-win9x port).
 *
 * Derived from wasm3/platforms/app/main.c:
 *
 *   Wasm3 - high performance WebAssembly interpreter written in C.
 *   Copyright (c) 2019 Steven Massey, Volodymyr Shymanskyy.
 *   All rights reserved.
 *
 * Only what wasm3/test/run-spec-test.py drives with --spec-repl: :init,
 * :version, :load-hex, :invoke, :invoke-in, :get-global, :get-global-in,
 * :register, :name, :compile, :exit, with the same prompt and output
 * format, and the "spectest" module the suite imports from.  No WASI, libc
 * module, snapshots or gas metering: upstream's main.c needs C99 and the
 * snapshot code, neither of which the port builds.
 *
 *   wasm3_repl --spec-repl
 *   python wasm3/test/run-spec-test.py --exec "PATH\wasm3_repl.exe --spec-repl"
 *
 * Strict C89, like the rest of the port.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#if defined(_WIN32)
#  include <io.h>
#  include <fcntl.h>
#endif

#include "wasm3.h"
#include "m3_config.h"
#include "m3_core.h"      /* u8..u64, PRIf32 */

#include "spectest.wasm.h"

#define MAX_MODULES     64
#define MAX_BINS        4096

static IM3Environment env;
static IM3Runtime     runtime;
static IM3Module      lastLoadedModule = NULL;
static unsigned       argStackSize     = 64 * 1024;
static int            argCompile       = 0;
static int            provideSpecTest  = 0;

/* the modules point into their binaries, so these live until :init */
static u8* wasm_bins[MAX_BINS];
static int wasm_bins_qty = 0;

static char registeredNames[MAX_MODULES][32];
static int  numRegisteredNames = 0;

static struct {
    char      id[32];
    IM3Module module;
} moduleIds[MAX_MODULES];
static int numModuleIds = 0;

static void release_wasm_bins (void)
{
    int i;
    for (i = 0; i < wasm_bins_qty; i++) {
        m3_Free(wasm_bins[i]);
    }
    wasm_bins_qty = 0;
}

static M3Result repl_compile (void)
{
    return m3_CompileModule(lastLoadedModule);
}

static M3Result repl_load_hex (u32 fsize)
{
    M3Result  result = m3Err_none;
    IM3Module module = NULL;
    u8*       wasm   = NULL;
    u32       wasm_idx = 0;
    char      hex[3];
    int       hex_idx = 0;
    int       c;

    if (fsize < 8) {
        result = "file is too small";
    } else if (fsize > 10 * 1024 * 1024) {
        result = "file too big";
    } else if (wasm_bins_qty >= MAX_BINS) {
        result = "too many modules";
    } else {
        wasm = (u8*)m3_Malloc("Wasm Binary", fsize);
        if (!wasm) {
            result = "cannot allocate memory for wasm binary";
        }
    }

    /* the payload is consumed even when the size was rejected: whatever is */
    /* left behind would be read back as the next command */
    hex[0] = hex[1] = hex[2] = 0;
    while (wasm_idx < fsize) {
        c = fgetc(stdin);
        if (c == EOF) {
            m3_Free(wasm);
            return "unexpected end of input";
        }
        if (!isxdigit(c)) {
            continue;
        }
        hex[hex_idx++] = (char)c;
        if (hex_idx == 2) {
            int val = (int)strtol(hex, NULL, 16);
            if (wasm) {
                wasm[wasm_idx] = (u8)val;
            }
            wasm_idx++;
            hex_idx = 0;
        }
    }
    while ((c = fgetc(stdin)) != EOF && c != '\n') {
    }

    if (result) {
        return result;
    }

    result = m3_ParseModule(env, &module, wasm, fsize);
    if (result) {
        m3_Free(wasm);
        return result;
    }

    /* the runtime owns the module from here on, so its bytes are kept first */
    wasm_bins[wasm_bins_qty++] = wasm;

    result = m3_LoadModule(runtime, module);
    if (result) {
        return result;
    }

    lastLoadedModule = module;

    return m3_RunStart(module);
}

static M3Result parse_u64 (const char* s, unsigned numBits, u64* o_value)
{
    char* end = NULL;
    u64   value;

    if (!s || !*s) {
        return "empty argument";
    }
    if (isspace((unsigned char)*s)) {
        return "argument is not a number";
    }

    errno = 0;

    if (*s == '-') {
        i64 signedValue = strtoll(s, &end, 10);
        if (numBits == 32 && (signedValue < INT32_MIN || signedValue > INT32_MAX)) {
            return "argument out of range";
        }
        value = (u64)signedValue;
    } else {
        value = strtoull(s, &end, 10);
        if (numBits == 32 && value > UINT32_MAX) {
            return "argument out of range";
        }
    }

    if (errno == ERANGE) {
        return "argument out of range";
    }
    if (end == s || *end) {
        return "argument is not a number";
    }

    *o_value = value;
    return m3Err_none;
}

/* a reference is null, or a host handle written as an integer; +1 keeps 0 for null */
static M3Result parse_ref (const char* s, uintptr_t* o_ref)
{
    u64      value = 0;
    M3Result result;

    if (s && strcmp(s, "null") == 0) {
        *o_ref = 0;
        return m3Err_none;
    }

    result = parse_u64(s, 64, &value);
    if (result) {
        return result;
    }

    *o_ref = (uintptr_t)value + 1;
    return m3Err_none;
}

/* a v128 argument: 32 hex digits, the bytes in memory order (port) */
static M3Result parse_v128 (const char* s, u8* o_bytes)
{
    int i;
    if (s == NULL || strlen(s) != 32) {
        return "invalid v128 argument";
    }
    for (i = 0; i < 32; i++) {
        int c = s[i], d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return "invalid v128 argument";
        if (i & 1) o_bytes[i / 2] |= (u8)d;
        else o_bytes[i / 2] = (u8)(d << 4);
    }
    return m3Err_none;
}

static void print_v128 (const u8* b)
{
    int i;
    for (i = 0; i < 16; i++) {
        fprintf(stderr, "%02x", b[i]);
    }
    fprintf(stderr, ":v128");
}

static void print_u64 (u64 v)
{
    /* MSVC's printf has %I64u, not %llu; ns_c89's snprintf takes either */
    char buf[32];
    snprintf(buf, sizeof(buf), "%" PRIu64, v);
    fputs(buf, stderr);
}

static void print_ref (uintptr_t ref, const char* type)
{
    if (ref) {
        print_u64((u64)(ref - 1));
        fprintf(stderr, ":%s", type);
    } else {
        fprintf(stderr, "null:%s", type);
    }
}

static IM3Module module_by_id (const char* id)
{
    int i;
    for (i = numModuleIds - 1; i >= 0; i--) {
        if (!strcmp(moduleIds[i].id, id)) {
            return moduleIds[i].module;
        }
    }
    return NULL;
}

static IM3Module repl_find_module (const char* id)
{
    IM3Module module = module_by_id(id);
    return module ? module : m3_FindModule(runtime, id);
}

static M3Result repl_invoke (const char* i_module, const char* name, int argc, const char* argv[])
{
    static u64         valbuff[256];      /* two words a value: a v128 takes both */
    static const void* valptrs[128];
    IM3Function        func;
    M3Result           result;
    int                arg_count, ret_count, i;

    if (i_module) {
        IM3Module mod = repl_find_module(i_module);
        if (!mod) {
            return "module not found";
        }
        result = m3_FindFunctionIn(&func, mod, name);
    } else {
        result = m3_FindFunction(&func, runtime, name);
    }
    if (result) {
        return result;
    }

    arg_count = m3_GetArgCount(func);
    ret_count = m3_GetRetCount(func);

    if (argc > 128) {
        return "arguments limit reached";
    } else if (argc < arg_count) {
        return "not enough arguments";
    } else if (argc > arg_count) {
        return "too many arguments";
    }

    memset(valbuff, 0, sizeof(valbuff));
    memset((void*)valptrs, 0, sizeof(valptrs));

    for (i = 0; i < argc; i++) {
        u64*      s     = &valbuff[2 * i];
        u64       value = 0;
        uintptr_t ref   = 0;
        valptrs[i]      = s;
        switch (m3_GetArgType(func, i)) {
        case c_m3Type_i32:
        case c_m3Type_f32:
            result     = parse_u64(argv[i], 32, &value);
            *(u32*)(s) = (u32)value;
            break;
        case c_m3Type_i64:
        case c_m3Type_f64:
            result     = parse_u64(argv[i], 64, &value);
            *(u64*)(s) = value;
            break;
        case c_m3Type_funcref:
        case c_m3Type_externref:
            result           = parse_ref(argv[i], &ref);
            *(uintptr_t*)(s) = ref;
            break;
        case c_m3Type_v128:
            result = parse_v128(argv[i], (u8*)s);
            break;
        default: return "unknown argument type";
        }
        if (result) {
            return result;
        }
    }

    result = m3_Call(func, argc, valptrs);
    if (result) {
        return result;
    }

    memset(valbuff, 0, sizeof(valbuff));
    for (i = 0; i < ret_count; i++) {
        valptrs[i] = &valbuff[2 * i];
    }
    result = m3_GetResults(func, ret_count, valptrs);
    if (result) {
        return result;
    }

    fprintf(stderr, "Result: ");
    if (ret_count <= 0) {
        fprintf(stderr, "<Empty Stack>");
    }
    for (i = 0; i < ret_count; i++) {
        switch (m3_GetRetType(func, i)) {
        case c_m3Type_i32: print_u64(*(u32*)valptrs[i]); fprintf(stderr, ":i32"); break;
        case c_m3Type_f32: print_u64(*(u32*)valptrs[i]); fprintf(stderr, ":f32"); break;
        case c_m3Type_i64: print_u64(*(u64*)valptrs[i]); fprintf(stderr, ":i64"); break;
        case c_m3Type_f64: print_u64(*(u64*)valptrs[i]); fprintf(stderr, ":f64"); break;
        case c_m3Type_funcref:   print_ref(*(uintptr_t*)valptrs[i], "funcref");   break;
        case c_m3Type_externref: print_ref(*(uintptr_t*)valptrs[i], "externref"); break;
        case c_m3Type_exnref:    print_ref(*(uintptr_t*)valptrs[i], "exnref");    break;
        case c_m3Type_v128:      print_v128((const u8*)valptrs[i]);                break;
        default: return "unknown return type";
        }
        if (i != ret_count - 1) {
            fprintf(stderr, ", ");
        }
    }
    fprintf(stderr, "\n");

    return result;
}

static M3Result repl_name (const char* id)
{
    if (!lastLoadedModule) {
        return "no modules loaded";
    }
    if (numModuleIds >= MAX_MODULES) {
        return "too many named modules";
    }

    snprintf(moduleIds[numModuleIds].id, sizeof(moduleIds[0].id), "%s", id);
    moduleIds[numModuleIds].module = lastLoadedModule;
    numModuleIds++;

    return m3Err_none;
}

static M3Result repl_register (const char* name, const char* id)
{
    IM3Module module = id ? repl_find_module(id) : lastLoadedModule;
    char*     slot;

    if (!module) {
        return "no modules loaded";
    }
    if (numRegisteredNames >= MAX_MODULES) {
        return "too many registered modules";
    }

    slot = registeredNames[numRegisteredNames++];
    snprintf(slot, sizeof(registeredNames[0]), "%s", name);

    m3_SetModuleName(module, slot);
    return m3Err_none;
}

static M3Result repl_global_get (const char* i_module, const char* name)
{
    IM3Module     mod = i_module ? repl_find_module(i_module) : lastLoadedModule;
    IM3Global     g;
    M3TaggedValue tagged;
    M3Result      err;
    char          buf[64];

    if (!mod) {
        return "module not found";
    }

    g   = m3_FindGlobal(mod, name);
    err = m3_GetGlobal(g, &tagged);
    if (err) {
        return err;
    }

    fprintf(stderr, "Result: ");
    switch (tagged.type) {
    case c_m3Type_i32: print_u64(tagged.value.i32); fprintf(stderr, ":i32"); break;
    case c_m3Type_i64: print_u64(tagged.value.i64); fprintf(stderr, ":i64"); break;
    case c_m3Type_f32: snprintf(buf, sizeof(buf), "%" PRIf32, tagged.value.f32); fprintf(stderr, "%s:f32", buf); break;
    case c_m3Type_f64: snprintf(buf, sizeof(buf), "%" PRIf64, tagged.value.f64); fprintf(stderr, "%s:f64", buf); break;
    case c_m3Type_funcref:   print_ref((uintptr_t)tagged.value.i64, "funcref");   break;
    case c_m3Type_externref: print_ref((uintptr_t)tagged.value.i64, "externref"); break;
    case c_m3Type_exnref:    print_ref((uintptr_t)tagged.value.i64, "exnref");    break;
    default:                 return m3Err_invalidTypeId;
    }
    fprintf(stderr, "\n");
    return m3Err_none;
}

static void repl_free (void)
{
    if (runtime) {
        m3_FreeRuntime(runtime);
        runtime = NULL;
    }
    release_wasm_bins();
}

/* the "spectest" module the suite imports from (see spectest.wasm.h) */
static M3Result load_spectest (void)
{
    IM3Module module = NULL;
    M3Result  result = m3_ParseModule(env, &module, spectest_wasm, spectest_wasm_len);
    if (result) {
        return result;
    }

    result = m3_LoadModule(runtime, module);
    if (result) {
        return result;
    }

    lastLoadedModule = module;
    return repl_register("spectest", NULL);
}

static M3Result repl_init (unsigned stack)
{
    repl_free();
    numRegisteredNames = 0;
    numModuleIds       = 0;
    lastLoadedModule   = NULL;
    runtime            = m3_NewRuntime(env, stack, NULL);
    if (runtime == NULL) {
        return "m3_NewRuntime failed";
    }
    if (provideSpecTest) {
        return load_spectest();
    }
    return m3Err_none;
}

static void unescape (char* buff)
{
    char* outp = buff;
    while (*buff) {
        if (*buff == '\\') {
            switch (*(buff + 1)) {
            case '0': *outp++ = '\0'; break;
            case 'b': *outp++ = '\b'; break;
            case 'n': *outp++ = '\n'; break;
            case 'r': *outp++ = '\r'; break;
            case 't': *outp++ = '\t'; break;
            case 'x': {
                char hex[3];
                hex[0] = *(buff + 2);
                hex[1] = *(buff + 3);
                hex[2] = '\0';
                *outp  = (char)strtol(hex, NULL, 16);
                buff += 2;
                outp += 1;
                break;
            }
            default: *outp++ = *(buff + 1); break;
            }
            buff += 2;
        } else {
            *outp++ = *buff++;
        }
    }
    *outp = '\0';
}

static int split_argv (char* str, char** argv)
{
    int   result = 0;
    char* curr   = str;
    int   len    = 0;
    int   i;
    for (i = 0; str[i] != '\0'; i++) {
        if (strchr(" \n\r\t", str[i])) {
            if (len) {
                str[i]         = '\0';
                argv[result++] = curr;
                len            = 0;
            }
        } else {
            if (!len) {
                curr = &str[i];
            }
            len++;
        }
    }
    argv[result] = NULL;
    return result;
}

static void print_version (void)
{
    printf("Wasm3 v" M3_VERSION " on %s\n", M3_ARCH);
    printf("Build: " __DATE__ " " __TIME__ ", " M3_COMPILER_VER "%s%s%s%s%s%s%s%s\n",
           d_m3CanTailCall ? ", tail-call" : "",
           d_m3HasTypedRefs ? ", typed-refs" : "",
           d_m3HasMultiMemory ? ", multi-memory" : "",
           d_m3HasWideArithmetic ? ", wide-arithmetic" : "",
           d_m3HasAtomics ? ", atomics" : "",
           d_m3DeterministicProfile ? ", deterministic" : "",
           d_m3CanonicalNaN ? ", canonical-nan" : "",
           d_m3GuardedMemory ? ", guarded-mem" : "");
}

int main (int argc, char* argv[])
{
    static char cmd_buff[16384];
    char*       cargv[64];
    int         cargc, i;
    int         argRepl = 0;
    M3Result    result;
    M3ErrorInfo info;

#if defined(_WIN32)
    /* LF line ends, as the runner expects; text mode would write CRLF */
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    /* results go to stderr, the prompt to stdout, and the runner reads both */
    /* through one pipe: MSVC's CRT buffers stderr there, which would put a */
    /* result after the prompt that follows it */
    setvbuf(stderr, NULL, _IONBF, 0);
#if defined(NS_MSVC_OLD) && defined(_M_IX86)
    /* what netsurf.exe does around WebAssembly calls */
    ns_fpu_set_double_precision();
#endif

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--spec-repl")) {
            argRepl         = 1;
            argCompile      = 1;
            provideSpecTest = 1;
        } else if (!strcmp(argv[i], "--repl")) {
            argRepl = 1;
        } else if (!strcmp(argv[i], "--version")) {
            print_version();
            return 0;
        } else if (!strcmp(argv[i], "--stack-size") && i + 1 < argc) {
            argStackSize = (unsigned)atol(argv[++i]);
        } else {
            fprintf(stderr, "usage: wasm3_repl --spec-repl | --repl [--stack-size N]\n");
            return 1;
        }
    }
    if (!argRepl) {
        fprintf(stderr, "usage: wasm3_repl --spec-repl | --repl [--stack-size N]\n");
        return 1;
    }

    env     = m3_NewEnvironment();
    runtime = NULL;

    result = repl_init(argStackSize);
    if (result) {
        fprintf(stderr, "Error: repl_init: %s\n", result);
        return 1;
    }

    for (;;) {
        fprintf(stdout, "wasm3> ");
        fflush(stdout);
        if (!fgets(cmd_buff, sizeof(cmd_buff), stdin)) {
            break;
        }
        cargc = split_argv(cmd_buff, cargv);
        if (cargc <= 0) {
            continue;
        }
        result = m3Err_none;

        if (!strcmp(":init", cargv[0])) {
            result = repl_init(argStackSize);
        } else if (!strcmp(":version", cargv[0])) {
            print_version();
        } else if (!strcmp(":exit", cargv[0])) {
            break;
        } else if (!strcmp(":load-hex", cargv[0]) && cargc >= 2) {
            result = repl_load_hex((u32)atol(cargv[1]));
            if (argCompile && !result) {
                result = repl_compile();
            }
        } else if (!strcmp(":get-global", cargv[0]) && cargc >= 2) {
            unescape(cargv[1]);
            result = repl_global_get(NULL, cargv[1]);
        } else if (!strcmp(":get-global-in", cargv[0]) && cargc >= 3) {
            unescape(cargv[1]);
            unescape(cargv[2]);
            result = repl_global_get(cargv[1], cargv[2]);
        } else if (!strcmp(":register", cargv[0]) && cargc >= 2) {
            result = repl_register(cargv[1], cargc > 2 ? cargv[2] : NULL);
        } else if (!strcmp(":name", cargv[0]) && cargc >= 2) {
            result = repl_name(cargv[1]);
        } else if (!strcmp(":compile", cargv[0])) {
            result = repl_compile();
        } else if (!strcmp(":invoke", cargv[0]) && cargc >= 2) {
            unescape(cargv[1]);
            result = repl_invoke(NULL, cargv[1], cargc - 2, (const char**)(cargv + 2));
        } else if (!strcmp(":invoke-in", cargv[0]) && cargc >= 3) {
            unescape(cargv[1]);
            unescape(cargv[2]);
            result = repl_invoke(cargv[1], cargv[2], cargc - 3, (const char**)(cargv + 3));
        } else if (cargv[0][0] == ':') {
            result = "no such command";
        } else {
            result = "calling by name is not supported here";
        }

        if (result) {
            fprintf(stderr, "Error: %s", result);
            m3_GetErrorInfo(runtime, &info);
            fprintf(stderr, " (%s)\n", info.message);
        }
    }

    repl_free();
    m3_FreeEnvironment(env);
    return 0;
}
