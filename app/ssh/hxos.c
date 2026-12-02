/*
 * hxos.c - minimal HelloX OS system-call shim for user applications.
 *
 * This file provides the small set of OS APIs (and their x86 int 0x7F
 * system-call stubs) required by the SSH client, the C runtime
 * (stdio.c) and the memory allocator (ptmalloc). It is a self-contained
 * replacement for the kernel-independent parts of hxlib's hellox.c,
 * which also contains several MSVC-only inline-asm routines and thus
 * cannot be compiled with clang in GNU mode.
 *
 * All stubs follow the HelloX user-space system call ABI described in
 * hellox.h:
 *     edi = param_0, esi = param_1, edx = param_2,
 *     ecx = param_3, ebx = param_4,
 *     ebp = address of the return-value variable,
 *     eax = system call number,
 *     int 0x7F (SYSCALL_VECTOR).
 */

#include <hellox.h>

/* ------------------------------------------------------------------ */
/* Console output.                                                     */
/* ------------------------------------------------------------------ */

void PrintChar(char _char)
{
	unsigned long lchar = 0x0700;

	lchar += _char;

	__asm__ volatile (
		"movl %0, %%edi\n\t"
		"movl %1, %%eax\n\t"
		"int %2\n\t"
		:
		: "m"(lchar), "i"(SYSCALL_PRINTCHAR), "i"(SYSCALL_VECTOR)
		: "eax", "edi", "memory"
	);
}

void PrintLine(LPSTR pszInfo)
{
	__asm__ volatile (
		"movl %0, %%edi\n\t"
		"movl %1, %%eax\n\t"
		"int %2\n\t"
		:
		: "m"(pszInfo), "i"(SYSCALL_PRINTLINE), "i"(SYSCALL_VECTOR)
		: "eax", "edi", "memory"
	);
}

void GotoHome()
{
	__asm__ volatile (
		"movl %0, %%eax\n\t"
		"int %1\n\t"
		:
		: "i"(SYSCALL_GOTOHOME), "i"(SYSCALL_VECTOR)
		: "eax"
	);
}

void ChangeLine()
{
	__asm__ volatile (
		"movl %0, %%eax\n\t"
		"int %1\n\t"
		:
		: "i"(SYSCALL_CHANGELINE), "i"(SYSCALL_VECTOR)
		: "eax"
	);
}

/* ------------------------------------------------------------------ */
/* Message queue.                                                      */
/* ------------------------------------------------------------------ */

BOOL GetMessage(MSG* pMsg)
{
	BOOL bRet = FALSE;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(pMsg), "+m"(bRet)
		: "i"(SYSCALL_GETMESSAGE), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return bRet;
}

BOOL PeekMessage(MSG* pMsg)
{
	BOOL bRet = FALSE;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(pMsg), "+m"(bRet)
		: "i"(SYSCALL_PEEKMESSAGE), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return bRet;
}

/* ------------------------------------------------------------------ */
/* Timing.                                                             */
/* ------------------------------------------------------------------ */

BOOL Sleep(DWORD dwMillionSecond)
{
	BOOL bRet = FALSE;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(dwMillionSecond), "+m"(bRet)
		: "i"(SYSCALL_SLEEP), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return bRet;
}

/* ------------------------------------------------------------------ */
/* Synchronization objects.                                            */
/* ------------------------------------------------------------------ */

HANDLE CreateMutex(void)
{
	HANDLE mtx_obj = NULL;

	__asm__ volatile (
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"leal %0, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %1, %%eax\n\t"
		"int %2\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		: "+m"(mtx_obj)
		: "i"(SYSCALL_CREATEMUTEX), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "memory"
	);

	return mtx_obj;
}

VOID DestroyMutex(HANDLE hMutex)
{
	__asm__ volatile (
		"push %%edi\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"movl %1, %%eax\n\t"
		"int %2\n\t"
		"pop %%eax\n\t"
		"pop %%edi\n\t"
		:
		: "m"(hMutex), "i"(SYSCALL_DESTROYMUTEX), "i"(SYSCALL_VECTOR)
		: "eax", "edi", "memory"
	);
}

DWORD ReleaseMutex(HANDLE hEvent)
{
	unsigned long ret_val = 0;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(hEvent), "+m"(ret_val)
		: "i"(SYSCALL_RELEASEMUTEX), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return ret_val;
}

DWORD WaitForThisObject(HANDLE hObject)
{
	unsigned long ret_val = 0;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(hObject), "+m"(ret_val)
		: "i"(SYSCALL_WAITFORTHISOBJECT), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return ret_val;
}

DWORD WaitForThisObjectEx(HANDLE hObject, DWORD dwMillionSecond)
{
	unsigned long ret_val = 0;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%esi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"movl %1, %%esi\n\t"
		"leal %2, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %3, %%eax\n\t"
		"int %4\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%esi\n\t"
		"pop %%edi\n\t"
		: "+m"(hObject), "+m"(dwMillionSecond), "+m"(ret_val)
		: "i"(SYSCALL_WAITFORTHISOBJECTEX), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "esi", "edi", "memory"
	);

	return ret_val;
}

/* ------------------------------------------------------------------ */
/* Threading.                                                          */
/* ------------------------------------------------------------------ */

HANDLE CreateUserThread(
	DWORD dwStatus,
	DWORD dwPriority,
	__THREAD_START_ROUTINE lpStartRoutine,
	LPVOID lpRoutineParam,
	char* pszName)
{
	HANDLE hRet = NULL;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%esi\n\t"
		"push %%edx\n\t"
		"push %%ecx\n\t"
		"push %%ebx\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"movl %1, %%esi\n\t"
		"movl %2, %%edx\n\t"
		"movl %3, %%ecx\n\t"
		"movl %4, %%ebx\n\t"
		"leal %5, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %6, %%eax\n\t"
		"int %7\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%ebx\n\t"
		"pop %%ecx\n\t"
		"pop %%edx\n\t"
		"pop %%esi\n\t"
		"pop %%edi\n\t"
		: "+m"(dwStatus), "+m"(dwPriority), "+m"(lpStartRoutine),
		"+m"(lpRoutineParam), "+m"(pszName), "+m"(hRet)
		: "i"(SYSCALL_CREATEUSERTHREAD), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "ebx", "ecx", "edx", "esi", "edi", "memory"
	);

	return hRet;
}

VOID DestroyUserThread(HANDLE hThread)
{
	__asm__ volatile (
		"push %%edi\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"movl %1, %%eax\n\t"
		"int %2\n\t"
		"pop %%eax\n\t"
		"pop %%edi\n\t"
		:
		: "m"(hThread), "i"(SYSCALL_DESTROYUSERTHREAD), "i"(SYSCALL_VECTOR)
		: "eax", "edi", "memory"
	);
}

void ExitThread(int errCode)
{
	(void)errCode;

	__asm__ volatile (
		"movl %0, %%eax\n\t"
		"int %1\n\t"
		:
		: "i"(SYSCALL_PROCESSHALFBOTTOM), "i"(SYSCALL_VECTOR)
		: "eax"
	);
}

/* ------------------------------------------------------------------ */
/* Virtual memory (used by ptmalloc).                                  */
/* ------------------------------------------------------------------ */

LPVOID VirtualAlloc(LPVOID lpDesiredAddr,
	DWORD  dwSize,
	DWORD  dwAllocateFlags,
	DWORD  dwAccessFlags,
	CHAR*  lpszRegName)
{
	LPVOID pRet = NULL;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%esi\n\t"
		"push %%edx\n\t"
		"push %%ecx\n\t"
		"push %%ebx\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"movl %1, %%esi\n\t"
		"movl %2, %%edx\n\t"
		"movl %3, %%ecx\n\t"
		"movl %4, %%ebx\n\t"
		"leal %5, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %6, %%eax\n\t"
		"int %7\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%ebx\n\t"
		"pop %%ecx\n\t"
		"pop %%edx\n\t"
		"pop %%esi\n\t"
		"pop %%edi\n\t"
		: "+m"(lpDesiredAddr), "+m"(dwSize), "+m"(dwAllocateFlags),
		"+m"(dwAccessFlags), "+m"(lpszRegName), "+m"(pRet)
		: "i"(SYSCALL_VIRTUALALLOC), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "ebx", "ecx", "edx", "esi", "edi", "memory"
	);

	return pRet;
}

BOOL VirtualFree(LPVOID lpVirtualAddr)
{
	BOOL bRet = FALSE;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(lpVirtualAddr), "+m"(bRet)
		: "i"(SYSCALL_VIRTUALFREE), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return bRet;
}

unsigned long VirtualQuery(LPVOID pStartAddr,
	MEMORY_BASIC_INFORMATION* pMemInfo,
	unsigned long info_sz)
{
	unsigned long ret_val = 0;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%esi\n\t"
		"push %%edx\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"movl %1, %%esi\n\t"
		"movl %2, %%edx\n\t"
		"leal %3, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %4, %%eax\n\t"
		"int %5\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edx\n\t"
		"pop %%esi\n\t"
		"pop %%edi\n\t"
		: "+m"(pStartAddr), "+m"(pMemInfo), "+m"(info_sz), "+m"(ret_val)
		: "i"(SYSCALL_VIRTUALQUERY), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edx", "esi", "edi", "memory"
	);

	return ret_val;
}

/* ------------------------------------------------------------------ */
/* Thread / system information (used by ptmalloc).                     */
/* ------------------------------------------------------------------ */

unsigned long GetCurrentThreadID()
{
	unsigned long thread_id = 0;

	__asm__ volatile (
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"leal %0, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %1, %%eax\n\t"
		"int %2\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		: "+m"(thread_id)
		: "i"(SYSCALL_GETCURRENTTHREADID), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "memory"
	);

	return thread_id;
}

BOOL GetSystemInfo(SYSTEM_INFO* pSysInfo)
{
	BOOL bRet = FALSE;

	__asm__ volatile (
		"push %%edi\n\t"
		"push %%ebp\n\t"
		"push %%eax\n\t"
		"movl %0, %%edi\n\t"
		"leal %1, %%eax\n\t"
		"movl %%eax, %%ebp\n\t"
		"movl %2, %%eax\n\t"
		"int %3\n\t"
		"pop %%eax\n\t"
		"pop %%ebp\n\t"
		"pop %%edi\n\t"
		: "+m"(pSysInfo), "+m"(bRet)
		: "i"(SYSCALL_GETSYSTEMINFO), "i"(SYSCALL_VECTOR)
		: "eax", "ebp", "edi", "memory"
	);

	return bRet;
}

/* ------------------------------------------------------------------ */
/* Interlocked (atomic) helpers used by ptmalloc's spin locks.         */
/* ------------------------------------------------------------------ */

long __InterlockedExchange(long volatile* destination, long exchange)
{
	long result;

	__asm__ volatile (
		"xchgl %0, %1"
		: "=r"(result), "+m"(*destination)
		: "0"(exchange)
		: "memory"
	);

	return result;
}

long __InterlockedCompareExchange(long volatile* destination,
	long exchange,
	long comparand)
{
	long result;

	__asm__ volatile (
		"lock cmpxchgl %2, (%1)"
		: "=a"(result)
		: "r"(destination), "r"(exchange), "a"(comparand)
		: "memory"
	);

	return result;
}

/* Single-underscore aliases (MSVC naming) for maximum compatibility. */
long _InterlockedExchange(long volatile* destination, long exchange)
{
	return __InterlockedExchange(destination, exchange);
}

long _InterlockedCompareExchange(long volatile* destination,
	long exchange,
	long comparand)
{
	return __InterlockedCompareExchange(destination, exchange, comparand);
}

/* ------------------------------------------------------------------ */
/* Misc stubs referenced by the C runtime.                             */
/* ------------------------------------------------------------------ */

/*
 * 64-bit unsigned division/modulo helpers. The freestanding build does
 * not link libgcc/compiler-rt, so these compiler-generated support
 * routines (__udivdi3/__umoddi3) are provided explicitly. They are used
 * by stdio's 64-bit formatting and any 64/64 division in the bignum
 * code; the hot bignum division path uses the single-instruction divl
 * via DIVMOD_WORD instead.
 */
typedef unsigned long long hx_u64;

hx_u64 __udivdi3(hx_u64 n, hx_u64 d)
{
	hx_u64 q = 0;
	hx_u64 r = 0;
	int i;

	if (d == 0)
	{
		return 0;
	}

	for (i = 63; i >= 0; i--)
	{
		r = (r << 1) | ((n >> i) & 1ULL);
		if (r >= d)
		{
			r -= d;
			q |= (1ULL << i);
		}
	}

	return q;
}

hx_u64 __umoddi3(hx_u64 n, hx_u64 d)
{
	hx_u64 r = 0;
	int i;

	if (d == 0)
	{
		return 0;
	}

	for (i = 63; i >= 0; i--)
	{
		r = (r << 1) | ((n >> i) & 1ULL);
		if (r >= d)
		{
			r -= d;
		}
	}

	return r;
}

void abort(void)
{
	while (1)
	{
	}
}
