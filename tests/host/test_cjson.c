#include <types.h>
#include <string.h>
#include <cjson/cjson.h>
#include "test_common.h"

void hx_test_cjson(void)
{
    cJSON* root;
    cJSON* item;
    cJSON* arr;
    char* printed;
    const char* err;

    /* Parse a document exercising the main JSON value types. */
    root = cJSON_Parse(
        "{\"name\":\"hello\",\"n\":42,\"ok\":true,"
        "\"arr\":[1,2,3],\"nil\":null}");
    HX_CHECK(root != NULL);
    if (root != NULL)
    {
        item = cJSON_GetObjectItemCaseSensitive(root, "name");
        HX_CHECK(item != NULL);
        HX_CHECK(cJSON_IsString(item));
        HX_CHECK(item->valuestring != NULL &&
                 strcmp(item->valuestring, "hello") == 0);

        item = cJSON_GetObjectItemCaseSensitive(root, "n");
        HX_CHECK(item != NULL && cJSON_IsNumber(item));
        if (item != NULL)
        {
            HX_CHECK(item->valuedouble == 42.0);
        }

        item = cJSON_GetObjectItemCaseSensitive(root, "ok");
        HX_CHECK(item != NULL && cJSON_IsTrue(item));

        item = cJSON_GetObjectItemCaseSensitive(root, "nil");
        HX_CHECK(item != NULL && cJSON_IsNull(item));

        arr = cJSON_GetObjectItemCaseSensitive(root, "arr");
        HX_CHECK(arr != NULL && cJSON_IsArray(arr));
        HX_CHECK(cJSON_GetArraySize(arr) == 3);
        HX_CHECK(cJSON_GetArrayItem(arr, 1) != NULL);
        HX_CHECK(cJSON_GetArrayItem(arr, 1)->valuedouble == 2.0);
        HX_CHECK(cJSON_GetArrayItem(arr, 3) == NULL);

        printed = cJSON_PrintUnformatted(root);
        HX_CHECK(printed != NULL);
        if (printed != NULL)
        {
            HX_CHECK(strcmp(printed,
                "{\"name\":\"hello\",\"n\":42,\"ok\":true,"
                "\"arr\":[1,2,3],\"nil\":null}") == 0);
            cJSON_free(printed);
        }
        cJSON_Delete(root);
    }

    /* Escaped strings and booleans/false. */
    root = cJSON_Parse("{\"s\":\"a\\\"b\\nc\",\"f\":false}");
    HX_CHECK(root != NULL);
    if (root != NULL)
    {
        item = cJSON_GetObjectItemCaseSensitive(root, "s");
        HX_CHECK(item != NULL && cJSON_IsString(item));
        if (item != NULL)
        {
            HX_CHECK(strcmp(item->valuestring, "a\"b\nc") == 0);
        }
        item = cJSON_GetObjectItemCaseSensitive(root, "f");
        HX_CHECK(item != NULL && cJSON_IsFalse(item));
        cJSON_Delete(root);
    }

    /* Number parsing with exponent. */
    root = cJSON_Parse("[1e3,-2.5,0]");
    HX_CHECK(root != NULL);
    if (root != NULL)
    {
        HX_CHECK(cJSON_GetArrayItem(root, 0)->valuedouble == 1000.0);
        HX_CHECK(cJSON_GetArrayItem(root, 1)->valuedouble == -2.5);
        HX_CHECK(cJSON_GetArrayItem(root, 2)->valuedouble == 0.0);
        cJSON_Delete(root);
    }

    /* Invalid JSON must fail and leave an error pointer. */
    root = cJSON_Parse("{\"a\":");
    HX_CHECK(root == NULL);
    err = cJSON_GetErrorPtr();
    HX_CHECK(err != NULL);

    /* Build a document through the create/add APIs. */
    root = cJSON_CreateObject();
    HX_CHECK(root != NULL);
    if (root != NULL)
    {
        HX_CHECK(cJSON_AddStringToObject(root, "k", "v") != NULL);
        HX_CHECK(cJSON_AddNumberToObject(root, "num", 7) != NULL);
        HX_CHECK(cJSON_AddTrueToObject(root, "yes") != NULL);
        arr = cJSON_CreateArray();
        HX_CHECK(arr != NULL && cJSON_AddItemToObject(root, "a", arr));
        HX_CHECK(cJSON_AddItemToArray(arr, cJSON_CreateNumber(1)));
        HX_CHECK(cJSON_AddItemToArray(arr, cJSON_CreateNumber(2)));
        printed = cJSON_PrintUnformatted(root);
        HX_CHECK(printed != NULL);
        if (printed != NULL)
        {
            HX_CHECK(strcmp(printed,
                "{\"k\":\"v\",\"num\":7,\"yes\":true,\"a\":[1,2]}") == 0);
            cJSON_free(printed);
        }
        cJSON_Delete(root);
    }

    /* Version string is non-empty. */
    HX_CHECK(cJSON_Version() != NULL && cJSON_Version()[0] != 0);
}
