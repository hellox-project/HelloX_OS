#include <types.h>
#include "wildcard.h"
#include "regexp.h"
#include "test_common.h"

/* Define HANDLE before including rdxtree.h, which expects it from the
 * kernel headers.  It is only stored/compared here; the host shim
 * provides no-op mutex hooks. */
typedef void* HANDLE;
#include "rdxtree.h"

void hx_test_utils(void)
{
    int len;
    int matched;

    /* wildcard.c */
    HX_CHECK(wc_match("a", "a") == 1);
    HX_CHECK(wc_match("a", "ba") == 0);
    HX_CHECK(wc_match("a*", "aardvark") == 1);
    HX_CHECK(wc_match("a*", "badger") == 0);
    HX_CHECK(wc_match("*a", "park") == 0);
    HX_CHECK(wc_match("*a", "parka") == 1);
    HX_CHECK(wc_match("*a*", "park") == 1);
    HX_CHECK(wc_match("*a*", "perk") == 0);
    HX_CHECK(wc_match("?b*r?", "abracadabra") == 1);
    HX_CHECK(wc_match("?b*r?", "abracadabr") == 0);
    HX_CHECK(wc_match("*.txt", "file.txt") == 1);
    HX_CHECK(wc_match("*.txt", "file.txt.bak") == 0);
    HX_CHECK(wc_match("file?", "file1") == 1);
    HX_CHECK(wc_match("ab[^c]", "abd") == 1);
    HX_CHECK(wc_match("ab[^c]", "abc") == 0);
    HX_CHECK(wc_match("ab[a-fA-F]", "abF") == 1);
    HX_CHECK(wc_match("ab[a-fA-F]", "abZ") == 0);
    HX_CHECK(wc_match("a\\*b", "a*b") == 1);
    HX_CHECK(wc_match("a\\*b", "axb") == 0);
    HX_CHECK(wc_match("p[", "p[") < 0);

    /* regexp.c */
    len = -1;
    HX_CHECK(re_match("^a.*c$", "abc", &len) == 0);
    HX_CHECK(len == 3);
    len = -1;
    HX_CHECK(re_match("^abc$", "abc", &len) == 0);
    HX_CHECK(len == 3);
    HX_CHECK(re_match("^abc$", "abd", &len) == -1);
    len = -1;
    HX_CHECK(re_match("b", "abc", &len) == 1);
    HX_CHECK(len == 1);
    len = -1;
    HX_CHECK(re_match("a+", "aaab", &len) == 0);
    HX_CHECK(len == 3);
    len = -1;
    HX_CHECK(re_match("[0-9]+", "x123y", &len) == 1);
    HX_CHECK(len == 3);
    len = -1;
    HX_CHECK(re_match("\\d\\d", "a12", &len) == 1);
    HX_CHECK(len == 2);
    HX_CHECK(re_match("^x", "abc", &len) == -1);

    /* rdxtree.c */
    {
        __RADIX_TREE* tree = CreateRadixTree();
        int items[6];
        int i;
        int idx[6] = {1, 16, 255, 256, 0x12345678, 0xFFFFFFFF};
        HX_CHECK(tree != NULL);
        if (tree != NULL)
        {
            for (i = 0; i < 6; i++)
            {
                items[i] = i + 1;
                HX_CHECK(tree->Insert(tree, (unsigned long)idx[i],
                                      &items[i]) == 0);
            }
            for (i = 0; i < 6; i++)
            {
                HX_CHECK(tree->Lookup(tree, (unsigned long)idx[i]) ==
                         &items[i]);
            }
            HX_CHECK(tree->Lookup(tree, 12345) == NULL);

            matched = 0;
            HX_CHECK(tree->Search_Best(tree, 0x12345678UL, &matched) ==
                     &items[4]);
            HX_CHECK(matched == 32);

            HX_CHECK(tree->Delete(tree, 256) == &items[3]);
            HX_CHECK(tree->Lookup(tree, 256) == NULL);
            HX_CHECK(tree->Delete(tree, 256) == NULL);
            HX_CHECK(tree->Lookup(tree, 1) == &items[0]);

            DestroyRadixTree(tree);
        }
    }
}
