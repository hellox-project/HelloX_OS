/* wolfssl_platform.c
 *
 * HelloX platform adaptation implementation for wolfSSL.
 * Implements file I/O, random seed, mutex, and transport I/O callbacks.
 */

/* Include our platform header first — it defines XFILE/etc. before wolfSSL
 * headers get pulled in via wc_port.h. */
#include <wolfssl_platform.h>

/* Now include wolfSSL headers — they'll see our XFILE/FILE overrides */
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/logging.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/ssl.h>

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

/* Include HelloX sockets headers.
 * Note: sockets.h defines recv/send as macros to lwip_recv/lwip_send
 * via #define recv(a,b,c,d) lwip_recv(a,b,c,d)
 * So we can call send()/recv() directly. */
#include <sockets/sockets.h>

/* ===================================================================
 * File I/O — via HelloX FS API
 * =================================================================== */

/* Map fopen-style mode string to HelloX access flags */
static DWORD HxModeToAccess(const char* mode)
{
    DWORD access = 0;
    if (!mode) return FILE_ACCESS_READ;

    if (strchr(mode, 'r')) {
        access |= FILE_ACCESS_READ;
    }
    if (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) {
        access |= FILE_ACCESS_WRITE | FILE_ACCESS_CREATE;
    }
    /* Append mode also needs to create (handled by FILE_ACCESS_CREATE) */
    if (!access) access = FILE_ACCESS_READ;
    return access;
}

HANDLE HxFileOpen(const char* path, const char* mode)
{
    DWORD access = HxModeToAccess(mode);
    HANDLE hFile = CreateFile((LPSTR)path, access, 0, NULL);

    if (INVALID_HANDLE_VALUE == hFile) {
        return XBADFILE;
    }

    /* For append mode, seek to end */
    if (mode && strchr(mode, 'a')) {
        DWORD fileSize = GetFileSize(hFile, NULL);
        DWORD distLow = fileSize, distHigh = 0;
        SetFilePointer(hFile, &distLow, &distHigh, FILE_FROM_BEGIN);
    }

    return hFile;
}

void HxFileClose(HANDLE f)
{
    if (f && f != INVALID_HANDLE_VALUE) {
        CloseFile(f);
    }
}

size_t HxFileRead(void* buf, size_t size, size_t count, HANDLE f)
{
    DWORD readBytes;
    DWORD totalSize = (DWORD)(size * count);

    if (!f || f == INVALID_HANDLE_VALUE || !buf || totalSize == 0)
        return 0;

    if (!ReadFile(f, totalSize, buf, &readBytes))
        return 0;

    return readBytes / size;
}

size_t HxFileWrite(const void* buf, size_t size, size_t count, HANDLE f)
{
    DWORD written;
    DWORD totalSize = (DWORD)(size * count);

    if (!f || f == INVALID_HANDLE_VALUE || !buf || totalSize == 0)
        return 0;

    if (!WriteFile(f, totalSize, (LPVOID)buf, &written))
        return 0;

    return written / size;
}

int HxFileSeek(HANDLE f, long offset, int whence)
{
    DWORD distLow, distHigh;
    DWORD moveFlags;

    if (!f || f == INVALID_HANDLE_VALUE)
        return -1;

    switch (whence) {
    case SEEK_SET:
        moveFlags = FILE_FROM_BEGIN;
        break;
    case SEEK_CUR:
        moveFlags = FILE_FROM_CURRENT;
        break;
    case SEEK_END:
        moveFlags = FILE_FROM_BEGIN;  /* No FILE_FROM_END in HelloX; use size + BEGIN */
        /* Get file size, then set pointer there */
        {
            DWORD sizeLow = GetFileSize(f, &distHigh);
            distLow = sizeLow + (DWORD)(offset & 0xFFFFFFFF);
            distHigh += (DWORD)(((long long)offset >> 32) & 0xFFFFFFFF);
        }
        return SetFilePointer(f, &distLow, &distHigh, moveFlags) ? 0 : -1;
        break;
    default:
        return -1;
    }

    distLow  = (DWORD)(offset & 0xFFFFFFFF);
    distHigh = (DWORD)(((long long)offset >> 32) & 0xFFFFFFFF);

    if (!SetFilePointer(f, &distLow, &distHigh, moveFlags))
        return -1;

    return 0;
}

int HxFileEof(HANDLE f)
{
    DWORD curLow, curHigh, sizeLow, sizeHigh;

    if (!f || f == INVALID_HANDLE_VALUE)
        return 1;

    /* Get current position */
    curLow = 0; curHigh = 0;
    SetFilePointer(f, &curLow, &curHigh, FILE_FROM_CURRENT);

    /* Get file size */
    sizeHigh = 0;
    sizeLow = GetFileSize(f, &sizeHigh);

    /* Compare low 32 bits (good enough) */
    if (curLow >= sizeLow && curHigh >= sizeHigh)
        return 1;
    return 0;
}

void HxFileRewind(HANDLE f)
{
    if (f && f != INVALID_HANDLE_VALUE) {
        DWORD zero = 0;
        SetFilePointer(f, &zero, &zero, FILE_FROM_BEGIN);
    }
}

long HxFileTell(HANDLE f)
{
    DWORD curLow = 0, curHigh = 0;
    if (!f || f == INVALID_HANDLE_VALUE)
        return -1;
    SetFilePointer(f, &curLow, &curHigh, FILE_FROM_CURRENT);
    return (long)curLow;
}

/* ===================================================================
 * Random seed — custom GenerateSeed function
 * Called by wolfSSL's random.c via CUSTOM_RAND_GENERATE_SEED macro.
 * Signature: int HxGenerateSeed(byte* output, word32 sz)
 * =================================================================== */

int HxGenerateSeed(byte* output, word32 sz)
{
    if (output == NULL || sz == 0) {
        return BAD_FUNC_ARG;
    }

    /* Mix multiple entropy sources */
    int sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (sock >= 0) {
        unsigned long dummy;
        /* Use socket's internal state as entropy */
        output[0] ^= (byte)(sock * 0x9E3779B9u);
        lwip_close(sock);
    }

    /* Clock counter as primary entropy */
    unsigned long hi = 0, lo = 0;
    lo = GetClockCounter(&hi);

    /* XOR with a per-boot counter for uniqueness across calls */
    static unsigned long boot_counter = 0;
    boot_counter++;
    lo ^= boot_counter;

    /* Expand entropy into output using Xorshift */
    unsigned long state = lo ^ hi ^ 0xA55AA55Au;
    word32 i;
    for (i = 0; i < sz; i++) {
        /* Xorshift32 */
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        output[i] = (byte)(state & 0xFF);
        /* Periodic reseed */
        if ((i & 0x07) == 0) {
            lo = GetClockCounter(NULL);
            state ^= lo;
        }
    }
    return 0;
}

/* ===================================================================
 * I/O callbacks for wolfSSL transport layer
 * =================================================================== */

int HxIORecv(WOLFSSL* ssl, char* buf, int sz, void* ctx)
{
    int fd;
    int ret;

    (void)ctx;
    fd = (int)(size_t)wolfSSL_get_fd(ssl);
    if (fd < 0) return -1;

    /* recv() is macro-expanded to lwip_recv() via sockets.h */
    ret = recv(fd, buf, sz, 0);
    if (ret < 0) {
        return WOLFSSL_CBIO_ERR_GENERAL;    /* -1: real error */
    }
    if (ret == 0) {
        return WOLFSSL_CBIO_ERR_CONN_CLOSE; /* -5: connection gracefully closed */
    }
    return ret;
}

int _hx_err_total = -1;

int HxIOSend(WOLFSSL* ssl, char* buf, int sz, void* ctx)
{
    int fd;
    int total = 0;
    int ret;

    (void)ctx;
    fd = (int)(size_t)wolfSSL_get_fd(ssl);
    if (fd < 0) return WOLFSSL_CBIO_ERR_GENERAL;

    while (total < sz) {
        int chunk = (sz - total > 4096) ? 4096 : (sz - total);
        ret = send(fd, buf + total, chunk, 0);
        if (ret < 0) {
            _hx_err_total = total;
            return WOLFSSL_CBIO_ERR_WANT_WRITE;
        }
        if (ret == 0) {
            return WOLFSSL_CBIO_ERR_CONN_CLOSE;
        }
        total += ret;
    }
    return total;
}

/* ===================================================================
 * Mutex helpers
 * =================================================================== */

#if defined(WOLFSSL_THREADS) && !defined(SINGLE_THREADED)

int wolfSSL_MutexInit(wolfSSL_Mutex* m)
{
    if (!m) return BAD_FUNC_ARG;
    *m = CreateMutex();
    if (!*m) return MEMORY_E;
    return 0;
}

int wolfSSL_MutexLock(wolfSSL_Mutex* m)
{
    if (!m || !*m) return BAD_FUNC_ARG;
    WaitForThisObject(*m);
    return 0;
}

int wolfSSL_MutexUnlock(wolfSSL_Mutex* m)
{
    if (!m || !*m) return BAD_FUNC_ARG;
    ReleaseMutex(*m);
    return 0;
}

int wolfSSL_MutexFree(wolfSSL_Mutex* m)
{
    if (!m || !*m) return BAD_FUNC_ARG;
    DestroyMutex(*m);
    *m = 0;
    return 0;
}

#endif /* WOLFSSL_THREADS && !SINGLE_THREADED */

/* ===================================================================
 * wolfSSL logging (stub)
 * =================================================================== */

#if defined(DEBUG_WOLFSSL)
static void HxLoggingCallback(const int logLevel, const char* const message)
{
    (void)logLevel;
    PrintLine((LPSTR)message);
}
#endif
