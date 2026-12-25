/*
 * Deterministic host-side robustness/fuzz checks for kernel parsers:
 * cJSON (used by network/syscfg files), wildcard matching, regexp.
 *
 * Uses a fixed-seed mutation loop plus cJSON allocator failure injection
 * and deep-nesting checks.  Build with ASan/UBSan via
 * tests/host/run_sanitizer_fuzz.sh.
 */
#include <types.h>
#include <string.h>
#include "cjson/cjson.h"
#include "wildcard.h"
#include "regexp.h"
#include "test_common.h"

extern void* _hx_malloc(unsigned long n);
extern void _hx_free(void* p);
extern BOOL wc_unescape(char* output, const char* wildcard);

static unsigned int rng_state = 0x12345678u;

static unsigned int rng_next(void)
{
    unsigned int x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

static const char* json_seeds[] = {
    "{}",
    "[]",
    "null",
    "true",
    "false",
    "{\"name\":\"hello\",\"n\":42,\"ok\":true,\"arr\":[1,2,3],\"nil\":null}",
    "{\"genif_config\":[{\"genif_name\":\"g1000_if_0\",\"nat_flag\":\"true\"}],"
    "\"static_route\":[]}",
    "{\"s\":\"a\\\"b\\nc\\u0041\\uD83D\\uDE00\",\"e\":1.25e-3}",
    "{\"a\":",
    "[1,2,3,]",
    "\"unterminated",
    "\\u0000"
};

static const char* wild_seeds[] = {
    "*.txt", "a*b?c", "[a-fA-F]", "a\\*b", "p[", "", "?", "*", "[^abc]"
};

static const char* re_seeds[] = {
    "^a.*c$", "a+", "[0-9]+", "\\d\\d", "abc", "^x", "a?b*c$", ""
};

static char* mutate_from_seed(const char* seed, char* out, size_t cap)
{
    size_t n = strlen(seed);
    int changes;
    int i;

    if (n >= cap)
    {
        n = cap - 1;
    }
    memcpy(out, seed, n);
    out[n] = 0;
    changes = (int)(rng_next() % 5u) + 1;
    for (i = 0; i < changes; i++)
    {
        unsigned int op = rng_next() % 4u;
        unsigned int pos = n ? rng_next() % (unsigned int)n : 0u;
        unsigned char byte = (unsigned char)(rng_next() & 0xFFu);
        if (op == 0u && n > 0u)
        {
            out[pos] = (char)byte;
        }
        else if (op == 1u && n + 1u < cap)
        {
            memmove(out + pos + 1u, out + pos, n - pos + 1u);
            out[pos] = (char)byte;
            n++;
        }
        else if (op == 2u && n > 0u)
        {
            memmove(out + pos, out + pos + 1u, n - pos);
            n--;
        }
        else
        {
            static const char printable[] =
                "{}[],:\"\\abcdefghijklmnopqrstuvwxyz0123456789.-+eE*?[]^$";
            out[pos % (cap - 1u)] = printable[rng_next() % (sizeof(printable) - 1u)];
        }
    }
    out[n] = 0;
    return out;
}

static int fuzz_json_iteration(unsigned int iter)
{
    char buf[512];
    cJSON* root = NULL;
    char* printed = NULL;
    size_t seed_count = sizeof(json_seeds) / sizeof(json_seeds[0]);

    if (iter % 7u == 0u)
    {
        size_t len = rng_next() % 200u;
        size_t i;
        for (i = 0; i < len; i++)
        {
            buf[i] = (char)(rng_next() & 0xFFu);
        }
        buf[len] = 0;
    }
    else
    {
        mutate_from_seed(json_seeds[rng_next() % seed_count], buf, sizeof(buf));
    }

    root = cJSON_Parse(buf);
    if (root != NULL)
    {
        printed = cJSON_PrintUnformatted(root);
        if (printed != NULL)
        {
            cJSON_free(printed);
        }
        cJSON_Delete(root);
    }
    else
    {
        (void)cJSON_GetErrorPtr();
    }

    /* Length-bounded parser should also reject/accept without OOB reads. */
    root = cJSON_ParseWithLength(buf, strlen(buf));
    if (root != NULL)
    {
        cJSON_Delete(root);
    }
    return 0;
}

static void fuzz_wildcard_regex_iteration(void)
{
    char pattern[64];
    char text[64];
    char unescaped[64];
    int match_len = 0;

    mutate_from_seed(wild_seeds[rng_next() %
        (sizeof(wild_seeds) / sizeof(wild_seeds[0]))], pattern, sizeof(pattern));
    mutate_from_seed("abcdef0123/.-_", text, sizeof(text));
    (void)wc_match(pattern, text);
    memset(unescaped, 0, sizeof(unescaped));
    (void)wc_unescape(unescaped, pattern);

    mutate_from_seed(re_seeds[rng_next() %
        (sizeof(re_seeds) / sizeof(re_seeds[0]))], pattern, sizeof(pattern));
    mutate_from_seed("abcdef0123/.-_", text, sizeof(text));
    match_len = 0;
    (void)re_match(pattern, text, &match_len);
}

static int g_fail_at = -1;
static int g_alloc_calls = 0;
static int g_live_allocs = 0;

static void* fail_alloc(size_t size)
{
    void* p;
    if ((g_fail_at >= 0) && (g_alloc_calls == g_fail_at))
    {
        g_alloc_calls++;
        return NULL;
    }
    g_alloc_calls++;
    p = _hx_malloc((unsigned long)size);
    if (p != NULL)
    {
        g_live_allocs++;
    }
    return p;
}

static void fail_free(void* p)
{
    if (p != NULL)
    {
        g_live_allocs--;
        _hx_free(p);
    }
}

static int test_cjson_alloc_failures(void)
{
    size_t s;
    int total_cases = 0;
    int fail_at;
    cJSON_Hooks hooks;

    hooks.malloc_fn = fail_alloc;
    hooks.free_fn = fail_free;

    for (s = 0; s < sizeof(json_seeds) / sizeof(json_seeds[0]); s++)
    {
        for (fail_at = 0; fail_at < 128; fail_at++)
        {
            cJSON* root;
            g_fail_at = fail_at;
            g_alloc_calls = 0;
            g_live_allocs = 0;
            cJSON_InitHooks(&hooks);
            root = cJSON_Parse(json_seeds[s]);
            if (root != NULL)
            {
                cJSON_Delete(root);
            }
            HX_CHECK(g_live_allocs == 0);
            total_cases++;
            if (root != NULL)
            {
                /* No allocation was failed in this run; farther failure
                 * points are equivalent, move to the next seed. */
                break;
            }
        }
    }
    cJSON_InitHooks(NULL);
    g_fail_at = -1;
    return total_cases;
}

static int test_cjson_deep_nesting(void)
{
    char deep[3001];
    int i;
    cJSON* root;

    for (i = 0; i < 1500; i++)
    {
        deep[i] = '[';
    }
    for (i = 0; i < 1500; i++)
    {
        deep[1500 + i] = ']';
    }
    deep[3000] = 0;

    /* Exceeds CJSON_NESTING_LIMIT (1000); must fail cleanly, not overflow. */
    root = cJSON_Parse(deep);
    HX_CHECK(root == NULL);
    if (root != NULL)
    {
        cJSON_Delete(root);
    }
    return 1;
}

int main(int argc, char** argv)
{
    unsigned int iterations = 20000;
    unsigned int i;
    int alloc_cases;

    if (argc > 1)
    {
        unsigned int v = 0;
        const char* p = argv[1];
        while (*p >= '0' && *p <= '9')
        {
            v = v * 10u + (unsigned int)(*p - '0');
            p++;
        }
        if (v > 0)
        {
            iterations = v;
        }
    }

    hx_log("== deterministic parser fuzz (%u iterations) ==\n", iterations);
    for (i = 0; i < iterations; i++)
    {
        (void)fuzz_json_iteration(i);
        fuzz_wildcard_regex_iteration();
    }
    hx_log("== cJSON allocator failure injection ==\n");
    alloc_cases = test_cjson_alloc_failures();
    hx_log("alloc failure cases: %d\n", alloc_cases);
    hx_log("== cJSON deep nesting bound ==\n");
    (void)test_cjson_deep_nesting();

    return hx_finish();
}
