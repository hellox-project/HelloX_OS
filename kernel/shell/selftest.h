/*
 * Minimal in-kernel self-test harness.
 *
 * Included by shell.c only when HX_KERNEL_SELFTEST is defined
 * (make HX_SELFTEST=1).  Results are written to QEMU's isa-debugcon
 * port (0xE9) and the harness terminates QEMU through isa-debug-exit
 * (port 0x501): value 0 means pass, 1 means failure.
 */
#ifndef __HX_SELFTEST_H__
#define __HX_SELFTEST_H__

#ifdef HX_KERNEL_SELFTEST

/* Uninitialized on purpose: must be zeroed by OS_Entry BSS clearing. */
static volatile unsigned char hx_st_bss_guard[64];

static int hx_st_total = 0;
static int hx_st_failed = 0;

static void hx_st_putc(char c)
{
	__asm__ __volatile__("outb %0, %1"
		:
		: "a"((unsigned char)c), "Nd"((unsigned short)0xE9)
		: "memory");
}

static void hx_st_puts(const char* s)
{
	if (NULL == s)
	{
		return;
	}
	while (*s)
	{
		hx_st_putc(*s++);
	}
}

static void hx_st_putdec(unsigned int v)
{
	char buf[12];
	int i = 0;

	if (0 == v)
	{
		hx_st_putc('0');
		return;
	}
	while (v)
	{
		buf[i++] = (char)('0' + (v % 10));
		v /= 10;
	}
	while (i > 0)
	{
		hx_st_putc(buf[--i]);
	}
}

static void hx_st_record(const char* name, int ok, int line)
{
	hx_st_total++;
	if (ok)
	{
		hx_st_puts("[PASS] ");
		hx_st_puts(name);
		hx_st_putc('\n');
	}
	else
	{
		hx_st_failed++;
		hx_st_puts("[FAIL] ");
		hx_st_puts(name);
		hx_st_puts(" line=");
		hx_st_putdec((unsigned int)line);
		hx_st_putc('\n');
	}
}

#define HX_ST_CHECK(name, expr) \
	hx_st_record((name), !!(expr), __LINE__)

static void hx_st_exit(unsigned int code)
{
	__asm__ __volatile__("outl %0, %1"
		:
		: "a"(code), "Nd"((unsigned short)0x501)
		: "memory");
	for (;;)
	{
		__asm__ __volatile__("hlt");
	}
}

static void hx_st_test_bss(void)
{
	int i;
	int zero_ok = 1;

	for (i = 0; i < (int)sizeof(hx_st_bss_guard); i++)
	{
		if (hx_st_bss_guard[i] != 0)
		{
			zero_ok = 0;
			break;
		}
	}
	HX_ST_CHECK("bss_zero", zero_ok);

	for (i = 0; i < (int)sizeof(hx_st_bss_guard); i++)
	{
		hx_st_bss_guard[i] = (unsigned char)(i + 1);
	}
	HX_ST_CHECK("bss_write_read",
		(hx_st_bss_guard[0] == 1) &&
		(hx_st_bss_guard[sizeof(hx_st_bss_guard) - 1] ==
		 (unsigned char)sizeof(hx_st_bss_guard)));
}

static void hx_st_test_memory(void)
{
	char buf[64];
	unsigned char src[16];
	unsigned char dst[16];
	int i;

	memset(buf, 0x55, sizeof(buf));
	HX_ST_CHECK("memset", (buf[0] == 0x55) && (buf[63] == 0x55));

	memcpy(buf, "HelloX", 7);
	HX_ST_CHECK("memcpy",
		(buf[0] == 'H') && (buf[5] == 'X') && (buf[6] == 0));
	HX_ST_CHECK("memcmp",
		(memcmp(buf, "HelloX", 7) == 0) &&
		(memcmp(buf, "HelloY", 7) != 0));
	HX_ST_CHECK("memchr",
		(memchr(buf, 'X', 7) == &buf[5]) &&
		(memchr(buf, 'Z', 7) == NULL));

	for (i = 0; i < 16; i++)
	{
		src[i] = (unsigned char)(0xA0 + i);
		dst[i] = 0xCC;
	}
	memmove(dst, src, 6);
	HX_ST_CHECK("memmove_plain",
		(dst[0] == 0xA0) && (dst[5] == 0xA5) && (dst[6] == 0xCC));
	memmove(dst + 2, dst, 4);
	HX_ST_CHECK("memmove_overlap",
		(dst[2] == 0xA0) && (dst[5] == 0xA3) && (dst[6] == 0xCC));
}

static void hx_st_test_kmem(void)
{
	void* blocks[8];
	unsigned char* p;
	int i;
	int j;
	int ok;

	p = (unsigned char*)KMemAlloc(256, KMEM_SIZE_TYPE_ANY);
	HX_ST_CHECK("kmem_alloc", p != NULL);
	if (p)
	{
		HX_ST_CHECK("kmem_align",
			(((unsigned long)p) % SYSTEM_BYTE_ALIGN) == 0);
		memset(p, 0x5A, 256);
		ok = 1;
		for (i = 0; i < 256; i++)
		{
			if (p[i] != 0x5A)
			{
				ok = 0;
				break;
			}
		}
		HX_ST_CHECK("kmem_rw", ok);
		KMemFree(p, KMEM_SIZE_TYPE_ANY, 0);
	}

	ok = 1;
	for (i = 0; i < 8; i++)
	{
		blocks[i] = KMemAlloc(128, KMEM_SIZE_TYPE_ANY);
		if (NULL == blocks[i])
		{
			ok = 0;
		}
	}
	HX_ST_CHECK("kmem_multi_alloc", ok);
	if (ok)
	{
		for (i = 0; i < 8; i++)
		{
			memset(blocks[i], (int)(i + 1), 128);
		}
		for (i = 0; i < 8; i++)
		{
			p = (unsigned char*)blocks[i];
			for (j = 0; j < 128; j++)
			{
				if (p[j] != (unsigned char)(i + 1))
				{
					ok = 0;
					break;
				}
			}
		}
		HX_ST_CHECK("kmem_multi_isolated", ok);
		for (i = 0; i < 8; i++)
		{
			if (blocks[i])
			{
				KMemFree(blocks[i], KMEM_SIZE_TYPE_ANY, 0);
			}
		}
	}
}

static void hx_st_test_vmm(void)
{
	unsigned char* p;

	p = (unsigned char*)VirtualAlloc(NULL,
		8192,
		VIRTUAL_AREA_ALLOCATE_ALL | VIRTUAL_AREA_ALLOCATE_KERNELSPACE,
		VIRTUAL_AREA_ACCESS_RW,
		(UCHAR*)"HXSELFTEST");
	HX_ST_CHECK("valloc", p != NULL);
	if (p)
	{
		HX_ST_CHECK("valloc_page_align",
			(((unsigned long)p) & 0xFFF) == 0);
		memset(p, 0x3C, 8192);
		HX_ST_CHECK("valloc_rw",
			(p[0] == 0x3C) && (p[4095] == 0x3C) &&
			(p[4096] == 0x3C) && (p[8191] == 0x3C));
		VirtualFree(p);
	}
}

static void hx_st_test_sync(void)
{
	HANDLE ev;
	HANDLE mutex;
	HANDLE sem;
	DWORD r;
	DWORD waited;

	ev = CreateEvent(FALSE);
	HX_ST_CHECK("event_create", ev != NULL);
	if (ev)
	{
		r = WaitForThisObjectEx(ev, 10, NULL);
		HX_ST_CHECK("event_timeout",
			(r & OBJECT_WAIT_MASK) == OBJECT_WAIT_TIMEOUT);
		SetEvent(ev);
		r = WaitForThisObjectEx(ev, 10, NULL);
		HX_ST_CHECK("event_set_wait",
			(r & OBJECT_WAIT_MASK) == OBJECT_WAIT_RESOURCE);
		ResetEvent(ev);
		DestroyEvent(ev);
	}

	mutex = CreateMutex();
	HX_ST_CHECK("mutex_create", mutex != NULL);
	if (mutex)
	{
		r = WaitForThisObjectEx(mutex, 100, NULL);
		HX_ST_CHECK("mutex_wait",
			(r & OBJECT_WAIT_MASK) == OBJECT_WAIT_RESOURCE);
		ReleaseMutex(mutex);
		DestroyMutex(mutex);
	}

	sem = CreateSemaphore(2, 2);
	HX_ST_CHECK("sem_create", sem != NULL);
	if (sem)
	{
		waited = 0;
		r = WaitForThisObjectEx(sem, 100, &waited);
		HX_ST_CHECK("sem_wait1",
			(r & OBJECT_WAIT_MASK) == OBJECT_WAIT_RESOURCE);
		r = WaitForThisObjectEx(sem, 100, &waited);
		HX_ST_CHECK("sem_wait2",
			(r & OBJECT_WAIT_MASK) == OBJECT_WAIT_RESOURCE);
		r = WaitForThisObjectEx(sem, 0, &waited);
		HX_ST_CHECK("sem_timeout",
			(r & OBJECT_WAIT_MASK) == OBJECT_WAIT_TIMEOUT);
		ReleaseSemaphore(sem, FALSE);
		DestroySemaphore(sem);
	}
}

static void hx_st_test_timer(void)
{
	unsigned long t0;
	unsigned long t1;

	t0 = GetClockTickCounter();
	Sleep(100);
	t1 = GetClockTickCounter();
	HX_ST_CHECK("sleep_ticks", (t1 > t0) && ((t1 - t0) >= 1));
}

static void hx_st_test_fat32(void)
{
	HANDLE f = NULL;
	unsigned char buf[1024];
	unsigned char outbuf[1024];
	unsigned char* p;
	DWORD written = 0;
	DWORD read_bytes = 0;
	int i;
	int retry = 0;
	int ok;
	BOOL r;

	for (i = 0; i < (int)sizeof(buf); i++)
	{
		buf[i] = (unsigned char)(i * 7 + 3);
	}
	while ((NULL == f) && (retry < 100))
	{
		f = CreateFile("C:\\SELFTEST.TMP",
			FILE_ACCESS_READWRITE | FILE_OPEN_ALWAYS,
			0,
			NULL);
		if (NULL == f)
		{
			Sleep(50);
			retry++;
		}
	}
	HX_ST_CHECK("fat_create", f != NULL);
	if (NULL == f)
	{
		return;
	}
	r = WriteFile(f, sizeof(buf), buf, &written);
	HX_ST_CHECK("fat_write", r && (written == sizeof(buf)));
	CloseFile(f);

	f = CreateFile("C:\\SELFTEST.TMP",
		FILE_ACCESS_READ | FILE_OPEN_EXISTING,
		0,
		NULL);
	HX_ST_CHECK("fat_reopen", f != NULL);
	if (f)
	{
		memset(outbuf, 0, sizeof(outbuf));
		read_bytes = 0;
		r = ReadFile(f, sizeof(outbuf), outbuf, &read_bytes);
		ok = r && (read_bytes == sizeof(outbuf)) &&
			(memcmp(buf, outbuf, sizeof(buf)) == 0);
		HX_ST_CHECK("fat_read_verify", ok);
		CloseFile(f);
	}
	HX_ST_CHECK("fat_delete", DeleteFile("C:\\SELFTEST.TMP"));
}

void HxSelftestRun(void)
{
	hx_st_puts("\n[selftest] start\n");

	hx_st_test_bss();
	hx_st_test_memory();
	hx_st_test_kmem();
	hx_st_test_vmm();
	hx_st_test_sync();
	hx_st_test_timer();
	hx_st_test_fat32();

	hx_st_puts("[selftest] total=");
	hx_st_putdec((unsigned int)hx_st_total);
	hx_st_puts(" failed=");
	hx_st_putdec((unsigned int)hx_st_failed);
	hx_st_puts("\n");
	if (hx_st_failed)
	{
		hx_st_puts("[selftest] FAIL\n");
		hx_st_exit(1);
	}
	hx_st_puts("[selftest] PASS\n");
	hx_st_exit(0);
}

#endif /* HX_KERNEL_SELFTEST */
#endif /* __HX_SELFTEST_H__ */
