#include "test_common.h"

int main(void)
{
    hx_log("== kernel/types.c 64-bit helpers ==\n");
    hx_test_types();

    hx_log("== kernel/lib memory/string/ctype/atox ==\n");
    hx_test_libc();

    hx_log("== kernel/lib cJSON ==\n");
    hx_test_cjson();

    hx_log("== kernel/lib wildcard/regexp/rdxtree ==\n");
    hx_test_utils();

    return hx_finish();
}
