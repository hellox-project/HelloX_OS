/* 在原始 main.c 的 _hx_main 中添加写文件测试 */
#include <hellox.h>

/* 原始 main 声明 */
extern int main(int argc, char* argv[]);

int _hx_main(int argc, char* argv[])
{
    HANDLE h;
    DWORD written;
    const char* msg = "MAIN RAN!\r\n";
    
    /* Write BEFORE calling original main */
    h = CreateFile("c:\\main_test.txt", FILE_ACCESS_READWRITE | FILE_ACCESS_CREATE, 0, NULL);
    if (h) {
        WriteFile(h, 10, (void*)msg, &written);
        CloseFile(h);
    }
    
    /* Now call through the original startup */
    return main(argc, argv);
}
