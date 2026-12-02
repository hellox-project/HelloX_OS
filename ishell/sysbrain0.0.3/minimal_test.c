#include <hellox.h>

int _hx_main(int argc, char* argv[])
{
    unsigned char* vga = (unsigned char*)0xB8000;
    int i;
    const char* msg = "HelloX libcurl working!";
    
    for (i = 0; msg[i]; i++) {
        vga[i * 2] = msg[i];
        vga[i * 2 + 1] = 0x0A;
    }
    
    HANDLE h;
    DWORD written;
    const char* file_msg = "HELLOX!\r\n";
    
    h = CreateFile("c:\\minimal.txt", FILE_ACCESS_READWRITE | FILE_ACCESS_CREATE, 0, NULL);
    if (h) {
        WriteFile(h, 8, (void*)file_msg, &written);
        CloseFile(h);
    }
    
    while(1);
    return 0;
}

/* Also provide 'main' entry for PE loaders that expect it */
int main(int argc, char* argv[]) __attribute__((alias("_hx_main")));
