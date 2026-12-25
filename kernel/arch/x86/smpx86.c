//***********************************************************************/
//    Author                    : Garry
//    Original Date             : July 7,2018
//    Module Name               : smpx86.c
//    Module Funciton           : 
//                                Symmentric Multiple Processor related source
//                                code,for x86 architecture.
//
//    Last modified Author      :
//    Last modified Date        :
//    Last modified Content     :
//                                1.
//                                2.
//    Lines number              :
//***********************************************************************/

#include <stdafx.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "smpx86.h"
#include "apic.h"
#include "smp_diag.h"

/* Only available under x86 architecture. */
#if (defined(__I386__) && defined(__CFG_SYS_SMP))

/* Global lock backing legacy __ENTER_CRITICAL_SECTION() call sites. */
__SPIN_LOCK __legacy_crit_lock = SPIN_LOCK_INIT_VALUE;

/* Per-CPU diagnostics used by the smpstat shell command and fault reports. */
typedef struct tag__SMP_CPU_DIAG {
	volatile unsigned int online;
	volatile unsigned int stage;
	volatile unsigned long interrupts;
	volatile unsigned long exceptions;
	volatile unsigned long timer_irqs;
	volatile unsigned long ipi_irqs;
	volatile unsigned long schedules;
	volatile unsigned int last_vector;
	volatile unsigned int last_exception_vector;
	volatile unsigned long last_exception_eip;
	volatile unsigned long last_exception_cr2;
	volatile unsigned long last_exception_error;
	volatile unsigned int last_exception_thread_id;
	char last_exception_thread_name[32];
} __SMP_CPU_DIAG;

static __SMP_CPU_DIAG g_SmpCpuDiag[MAX_CPU_NUM];
static volatile unsigned long g_SmpSpinContention = 0;
static volatile unsigned long g_SmpSpinTimeouts = 0;
static volatile unsigned long g_SmpApBootTimeouts = 0;
static volatile unsigned int g_SmpApTimeoutCpu = 0;
static volatile uint64_t g_SmpApTimeoutMap = 0;
static volatile uint64_t g_SmpApTimeoutFlags = 0;

void SmpDiagInit(void)
{
	unsigned int cpu = __CURRENT_PROCESSOR_ID;
	if (cpu >= MAX_CPU_NUM)
	{
		return;
	}
	memset(&g_SmpCpuDiag[cpu], 0, sizeof(g_SmpCpuDiag[cpu]));
	g_SmpCpuDiag[cpu].online = 1;
	g_SmpCpuDiag[cpu].stage = SMP_DIAG_STAGE_ENTRY;
	__MEMORY_BARRIER();
}

void SmpDiagSetOnline(unsigned int cpu, unsigned int stage)
{
	if (cpu >= MAX_CPU_NUM)
	{
		return;
	}
	g_SmpCpuDiag[cpu].stage = stage;
	__MEMORY_BARRIER();
	g_SmpCpuDiag[cpu].online = 1;
	__MEMORY_BARRIER();
}

void SmpDiagSetStage(unsigned int cpu, unsigned int stage)
{
	if (cpu >= MAX_CPU_NUM)
	{
		return;
	}
	g_SmpCpuDiag[cpu].stage = stage;
	__MEMORY_BARRIER();
}

void SmpDiagRecordInterrupt(unsigned int cpu, unsigned char vector)
{
	if (cpu >= MAX_CPU_NUM)
	{
		return;
	}
	g_SmpCpuDiag[cpu].interrupts++;
	g_SmpCpuDiag[cpu].last_vector = vector;
	if ((vector == INTERRUPT_VECTOR_APICTMR) ||
		(vector == INTERRUPT_VECTOR_IPI_IS) ||
		(vector == INTERRUPT_VECTOR_IPI_TLBF))
	{
		if (vector == INTERRUPT_VECTOR_APICTMR)
		{
			g_SmpCpuDiag[cpu].timer_irqs++;
		}
		else
		{
			g_SmpCpuDiag[cpu].ipi_irqs++;
		}
	}
}

void SmpDiagRecordSchedule(unsigned int cpu)
{
	if (cpu >= MAX_CPU_NUM)
	{
		return;
	}
	g_SmpCpuDiag[cpu].schedules++;
}

void SmpDiagRecordException(unsigned int cpu, unsigned char vector,
	unsigned long eip, unsigned long cr2, unsigned long error)
{
	if (cpu >= MAX_CPU_NUM)
	{
		return;
	}
	g_SmpCpuDiag[cpu].exceptions++;
	g_SmpCpuDiag[cpu].last_exception_vector = vector;
	g_SmpCpuDiag[cpu].last_exception_eip = eip;
	g_SmpCpuDiag[cpu].last_exception_cr2 = cr2;
	g_SmpCpuDiag[cpu].last_exception_error = error;
	if (__CURRENT_KERNEL_THREAD)
	{
		g_SmpCpuDiag[cpu].last_exception_thread_id = __CURRENT_KERNEL_THREAD->dwThreadID;
		strncpy(g_SmpCpuDiag[cpu].last_exception_thread_name,
			__CURRENT_KERNEL_THREAD->KernelThreadName, 31);
		g_SmpCpuDiag[cpu].last_exception_thread_name[31] = 0;
	}
	else
	{
		g_SmpCpuDiag[cpu].last_exception_thread_id = 0;
		g_SmpCpuDiag[cpu].last_exception_thread_name[0] = 0;
	}
}

void SmpDiagRecordSpinContention(void)
{
	__ATOMIC_INCREASE((__atomic_t*)&g_SmpSpinContention);
}

void SmpDiagRecordSpinTimeout(unsigned int cpu)
{
	__ATOMIC_INCREASE((__atomic_t*)&g_SmpSpinTimeouts);
	(void)cpu;
}

void SmpDiagMarkApBootTimeout(unsigned int cpu, uint64_t cpu_map, uint64_t start_flags)
{
	__ATOMIC_INCREASE((__atomic_t*)&g_SmpApBootTimeouts);
	g_SmpApTimeoutCpu = cpu;
	g_SmpApTimeoutMap = cpu_map;
	g_SmpApTimeoutFlags = start_flags;
	__MEMORY_BARRIER();
}

void SmpDiagShow(void)
{
	unsigned int i = 0;
	unsigned int max_id = 0;
	__KERNEL_THREAD_OBJECT* pThread = NULL;

	_hx_printf("\r\n===== SMP diagnostics =====\r\n");
	max_id = ProcessorManager.maxProcessorID;
	if (max_id >= MAX_CPU_NUM)
	{
		max_id = MAX_CPU_NUM - 1;
	}
	_hx_printf("  CPUs detected: %d, cpuMap: 0x%X%08X, bootFlags: 0x%X%08X\r\n",
		ProcessorManager.nProcessorNum,
		(unsigned int)(ProcessorManager.cpuMap >> 32),
		(unsigned int)ProcessorManager.cpuMap,
		(unsigned int)(KernelThreadManager.cpuStartFlags >> 32),
		(unsigned int)KernelThreadManager.cpuStartFlags);
	_hx_printf("  AP boot timeouts: %d, spin timeouts: %d, spin contention: %d\r\n",
		(unsigned int)g_SmpApBootTimeouts,
		(unsigned int)g_SmpSpinTimeouts,
		(unsigned int)g_SmpSpinContention);
	if (g_SmpApBootTimeouts)
	{
		_hx_printf("  Last AP timeout: cpu=%d map=0x%X%08X started=0x%X%08X\r\n",
			(unsigned int)g_SmpApTimeoutCpu,
			(unsigned int)(g_SmpApTimeoutMap >> 32),
			(unsigned int)g_SmpApTimeoutMap,
			(unsigned int)(g_SmpApTimeoutFlags >> 32),
			(unsigned int)g_SmpApTimeoutFlags);
	}
	for (i = 0; i <= max_id && i < MAX_CPU_NUM; i++)
	{
		_hx_printf("  CPU[%d]: online=%d stage=%d ints=%d timer=%d ipi=%d sched=%d exc=%d\r\n",
			i,
			(unsigned int)g_SmpCpuDiag[i].online,
			(unsigned int)g_SmpCpuDiag[i].stage,
			(unsigned int)g_SmpCpuDiag[i].interrupts,
			(unsigned int)g_SmpCpuDiag[i].timer_irqs,
			(unsigned int)g_SmpCpuDiag[i].ipi_irqs,
			(unsigned int)g_SmpCpuDiag[i].schedules,
			(unsigned int)g_SmpCpuDiag[i].exceptions);
		pThread = KernelThreadManager.CurrentKernelThread[i];
		if (pThread)
		{
			_hx_printf("    current: id=%d status=%d name=%s\r\n",
				pThread->dwThreadID,
				pThread->dwThreadStatus,
				pThread->KernelThreadName);
		}
		else
		{
			_hx_printf("    current: (none)\r\n");
		}
		if (g_SmpCpuDiag[i].last_exception_vector)
		{
			_hx_printf("    last exception: vec=%d eip=0x%X cr2=0x%X err=0x%X tid=%d name=%s\r\n",
				(unsigned int)g_SmpCpuDiag[i].last_exception_vector,
				(unsigned int)g_SmpCpuDiag[i].last_exception_eip,
				(unsigned int)g_SmpCpuDiag[i].last_exception_cr2,
				(unsigned int)g_SmpCpuDiag[i].last_exception_error,
				(unsigned int)g_SmpCpuDiag[i].last_exception_thread_id,
				g_SmpCpuDiag[i].last_exception_thread_name);
		}
	}
	_hx_printf("===========================\r\n");
}

/* Get CPU supported feature flags. */
uint32_t GetCPUFeature()
{
	uint32_t feature = 0;

#ifdef __GCC__
	uint32_t _eax = 0x01, _ebx = 0, _ecx = 0, _edx = 0;
	__asm__ __volatile__("cpuid"
		: "+a" (_eax), "=b" (_ebx), "+c" (_ecx), "=d" (_edx));
	feature = _edx;
#else
	__asm {
		push eax
		push ebx
		push ecx
		push edx
		xor ecx, ecx
		mov eax, 0x01
		cpuid
		mov feature, edx
		pop edx
		pop ecx
		pop ebx
		pop eax
	}
#endif
	return feature;
}

/* Return current processor's ID. */
unsigned int __GetProcessorID()
{
	uint32_t __ebx = 0;

#if 0
	/* Check if HTT feature is supported by current CPU. */
	if (0 == (GetCPUFeature() & CPU_FEATURE_MASK_HTT))
	{
		goto __TERMINAL;
	}
#endif

	/*
	 * Fetch Initial local APIC ID from EBX,which will be filled
	 * by CPUID instruction.
	 */
#ifdef __GCC__
	uint32_t _eax = 0x01, _ecx = 0, _edx = 0;
	__asm__ __volatile__("cpuid"
		: "+a" (_eax), "=b" (__ebx), "+c" (_ecx), "=d" (_edx));
#else
	__asm {
		push eax
		push ebx
		push ecx
		push edx
		xor ecx, ecx
		mov eax, 0x01
		cpuid
		mov __ebx, ebx
		pop edx
		pop ecx
		pop ebx
		pop eax
	}
#endif

	/* 
	 * Use initial local APIC ID as processor ID,the 
	 * highest 8 bits(24~31) of EBX contains this value.
	 */
	__ebx >>= 24;
	__ebx &= 0xFF;

//__TERMINAL:
	return __ebx;
}

/* 
 * Spin lock operations,wait on a spin lock by spinning. 
 * FALSE will be returned if wait time exceed the threshold,
 * this may lead by deadlock.
 */
BOOL __raw_spin_lock(__SPIN_LOCK* sl)
{
	unsigned long ulTimeout = SPIN_LOCK_DEBUG_MAX_SPINTIMES;
	__LOGICALCPU_SPECIFIC* pSpec = NULL;
	unsigned int apicID = 0;
	BOOL bContended = FALSE;

	/* Use xchg instruction to guarantee the atomic operation. */
#ifdef __GCC__
	while (--ulTimeout > 0)
	{
		unsigned int tmp = SPIN_LOCK_VALUE_LOCK;
		__asm__ __volatile__(
			"lock xchgl %0, %1"
			: "+r" (tmp), "+m" (*(volatile unsigned long*)sl)
			:
			: "memory", "cc");
		if (0 == tmp)
		{
			/* Lock acquired. */
			break;
		}
		if (!bContended)
		{
			bContended = TRUE;
			SmpDiagRecordSpinContention();
		}
	}
#else
	__asm {
		push eax
		push ebx
		mov ebx,sl
	__TRY_AGAIN:
		dec ulTimeout;
		jz __FAIL_OUT;
		mov eax,SPIN_LOCK_VALUE_LOCK
		lock xchg eax,dword ptr [ebx]
		test eax,eax
		jnz __TRY_AGAIN
		pop ebx
		pop eax
	__FAIL_OUT:
	}
#endif
	if (0 == ulTimeout)
	{
		SmpDiagRecordSpinTimeout(__CURRENT_PROCESSOR_ID);
		if (IN_SYSINITIALIZATION())
		{
			/* In process of system initialization. */
			_hx_printk("Spin lock time out,may lead by deadlock,curr CPU:[%d].\r\n",
				__CURRENT_PROCESSOR_ID);
		}
		else
		{
			_hx_printk("Spin lock time out,may lead by deadlock,curr thread:[%s],curr CPU:[%d].\r\n",
				__CURRENT_KERNEL_THREAD->KernelThreadName,
				__CURRENT_PROCESSOR_ID);
			if (IN_INTERRUPT())
			{
				/* Show interrupt information. */
				_hx_printk("Current interrupt vector:[%d]\r\n",	System.ucCurrInt[__CURRENT_PROCESSOR_ID]);
			}
		}
		/* Set CPU status as halted. */
		apicID = __CURRENT_PROCESSOR_ID;
		pSpec = ProcessorManager.GetLogicalCPUSpecific(
			0,
			__GetChipID(apicID),
			__GetCoreID(apicID),
			__GetLogicalCPUID(apicID));
		BUG_ON(NULL == pSpec);
		pSpec->cpuStatus = CPU_STATUS_HALTED;
		/* Halt the CPU. */
		//while (TRUE)
		//{
		//	HaltSystem();
		//}
		return FALSE;
	}
	return TRUE;
}

void __raw_spin_unlock(__SPIN_LOCK* sl)
{
	/*
	 * Just reset the spin lock to initial value.
	 * Use xchg instruction instead of mov.
	 */
#ifdef __GCC__
	{
		unsigned int tmp = 0;
		__asm__ __volatile__(
			"lock xchgl %0, %1"
			: "+r" (tmp), "+m" (*(volatile unsigned long*)sl)
			:
			: "memory");
	}
#else
	__asm {
		push eax
		push ebx
		mov ebx,sl
		xor eax,eax
		lock xchg dword ptr [ebx],eax
		pop ebx
		pop eax
	}
#endif
}

/* Return the flags register and disable the interrupt,before acquire spin lock. */
unsigned long __smp_enter_critical_section(__SPIN_LOCK* sl)
{
	unsigned long dwFlags = 0;

	BUG_ON(NULL == sl);
#ifdef __GCC__
	{
		unsigned long _f;
		__asm__ __volatile__(
			"pushfl		\n\t"
			"popl %0	\n\t"
			"cli		\n\t"
			: "=r" (_f)
			:
			: "memory");
		dwFlags = _f;
	}
#else
	__asm {
		push eax
		pushfd
		pop eax
		mov dwFlags,eax
		pop eax
		cli
	}
#endif
	/* Acquire the spin lock. */
	if (!__raw_spin_lock(sl))
	{
		dwFlags = 0xFFFFFFFF;
	}
	return dwFlags;
}

/* 
 * Restore the flags saved by previous routine. 
 * Spin lock will be released before that.
 */
unsigned long __smp_leave_critical_section(__SPIN_LOCK* sl, unsigned long dwFlags)
{
	unsigned long dwOldFlags = 0;

	BUG_ON(NULL == sl);
	__raw_spin_unlock(sl);
	/* Get the old value of eFlags before we restore it to dwFlags. */
#ifdef __GCC__
	{
		unsigned long _old;
		__asm__ __volatile__(
			"pushfl		\n\t"
			"popl %0	\n\t"
			"pushl %1	\n\t"
			"popfl		\n\t"
			: "=&r" (_old)
			: "r" (dwFlags)
			: "memory");
		dwOldFlags = _old;
	}
#else
	__asm{
		push eax
		pushfd
		pop eax
		mov dwOldFlags,eax
		pop eax
		push dwFlags
		popfd
	}
#endif
	return dwOldFlags;
}

/* Initialize the IOAPIC controller. */
BOOL Init_IOAPIC()
{
	__X86_CHIP_SPECIFIC* pSpec = NULL;
	uint32_t* pBase = NULL;

	/* 
	 * Obtain the chip specific information from ProcessorManager, then 
	 * reserve the IO memory of IOAPIC by calling VirtualAlloc,since paging
	 * is enabled when this routine is called.
	 */
	pSpec = ProcessorManager.GetChipSpecific(0, 0);
	BUG_ON(NULL == pSpec);
	pBase = (uint32_t*)VirtualAlloc(
		(LPVOID)pSpec->ioapic_base,
		0x100000, /* 1M memory space. */
		VIRTUAL_AREA_ALLOCATE_IO,
		VIRTUAL_AREA_ACCESS_RW,
		"IOAPIC");
	if (NULL == pBase)
	{
		_hx_printk("%s:failed to remap IOAPIC base.\r\n", __func__);
		return FALSE;
	}
	if (pBase != (LPVOID)pSpec->ioapic_base)
	{
		_hx_printk("%s:IO APIC base addr is occupied.\r\n", __func__);
		return FALSE;
	}
	/* Initialize the IOAPIC now. */
	_hx_printk("IOAPIC base:0x%X,value = 0x%X\r\n", pBase, __readl(pBase));
	return TRUE;
}

/* Check if 2xAPIC is present in current CPU. */
static BOOL Isx2APIC()
{
	uint32_t features = 0;
#ifdef __GCC__
	uint32_t _eax = 0x01, _ebx = 0, _edx = 0;
	__asm__ __volatile__("cpuid"
		: "+a" (_eax), "=b" (_ebx), "=c" (features), "=d" (_edx));
#else
	__asm {
		push eax
		push ebx
		push ecx
		push edx
		xor ecx,ecx
		mov eax,0x01
		cpuid
		mov features,ecx
		pop edx
		pop ecx
		pop ebx
		pop eax
	}
#endif
	return (features & (1 << 21));
}

/* Just for debugging. */
//static __INTERRUPT_CONTROLLER* pAPICIntCtrl = NULL;

/* 
 * Initialize the local APIC controller,it will be invoked by BSP and each AP. 
 * IO mapped memory will be allocated by BSP and AP just use it.
 */
BOOL Init_LocalAPIC()
{
	__X86_CHIP_SPECIFIC* pSpec = NULL;
	uint8_t* pBase = NULL;
	__LOGICALCPU_SPECIFIC* plcpuSpec = NULL;
	unsigned int apicID = 0;
	__INTERRUPT_CONTROLLER* pIntCtrl = NULL;
	BOOL bResult = FALSE;
	BOOL bMappedBySelf = FALSE;

	/*
	* Obtain the chip specific information from ProcessorManager, then
	* reserve the IO memory of local APIC by calling VirtualAlloc,since paging
	* is enabled when this routine is called.
	*/
	pSpec = ProcessorManager.GetChipSpecific(0, 0);
	BUG_ON(NULL == pSpec);
	if (__CURRENT_PROCESSOR_IS_BSP())
	{
		/* Allocate IO mapped memory if invoked by BSP(and also is the first time). */
		pBase = (uint8_t*)VirtualAlloc(
			(LPVOID)pSpec->lapic_base,
			0x100000, /* 1M memory space. */
			VIRTUAL_AREA_ALLOCATE_IO,
			VIRTUAL_AREA_ACCESS_RW,
			"IOAPIC");
		if (NULL == pBase)
		{
			_hx_printk("%s:failed to remap local APIC base.\r\n", __func__);
			goto __TERMINAL;
		}
		if (pBase != (LPVOID)pSpec->lapic_base)
		{
			_hx_printk("%s:local APIC base addr is occupied.\r\n", __func__);
			goto __TERMINAL;
		}
		bMappedBySelf = TRUE;
	}
	else
	{
		/* Invoked by AP,just use the address. */
		pBase = (uint8_t*)pSpec->lapic_base;
	}

	/* Determine the APIC's type. */
	uint32_t apicType = APIC_TYPE_XAPIC;
	uint32_t apicVersion = 0;
	if (Isx2APIC())
	{
		apicType = APIC_TYPE_2XAPIC;
	}
	else
	{
		/* Check according to version number. */
		apicVersion = __readl(pBase + LAPIC_REGISTER_VERSION);
		apicVersion &= 0xFF;
		if (apicVersion < 0x10)
		{
			_hx_printk("Local APIC is too old[ver = %d]\r\n", apicVersion);
			goto __TERMINAL;
		}
		else
		{
			apicType = APIC_TYPE_XAPIC;
		}
	}

	/* Get APIC's ID,processor ID is same as APIC ID. */
	apicID = __CURRENT_PROCESSOR_ID;

	/* Create the corresponding interrupt controller object. */
	pIntCtrl = CreateInterruptController(pBase, apicID,
		APIC_TYPE_XAPIC,
		APIC_INT_VECTOR_START,
		APIC_INT_VECTOR_END);
	if (NULL == pIntCtrl)
	{
		goto __TERMINAL;
	}

#if 0
	/* 
	 * Just for debugging,will create one controller object for each 
	 * AP in the future.
	 */
	if (__CURRENT_PROCESSOR_IS_BSP())
	{
		pIntCtrl = CreateInterruptController(pBase, apicID,
			APIC_TYPE_XAPIC,
			APIC_INT_VECTOR_START,
			APIC_INT_VECTOR_END);
		if (NULL == pIntCtrl)
		{
			goto __TERMINAL;
		}
		pAPICIntCtrl = pIntCtrl;
	}
	else
	{
		BUG_ON(NULL == pAPICIntCtrl);
		pIntCtrl = pAPICIntCtrl;
	}
#endif

	/* Initialize the interrupt controller. */
	if (!pIntCtrl->Initialize(pIntCtrl))
	{
		goto __TERMINAL;
	}

	/* Save the controller object into logical CPU's specific information. */
	plcpuSpec = ProcessorManager.GetLogicalCPUSpecific(
		0,
		__GetChipID(apicID),
		__GetCoreID(apicID),
		__GetLogicalCPUID(apicID));
	if (NULL == plcpuSpec)
	{
		goto __TERMINAL;
	}
	plcpuSpec->pIntCtrl = pIntCtrl;

	/* Everything is OK. */
	bResult = TRUE;

__TERMINAL:
	if (!bResult)
	{
		/* Should release all resources. */
		if (pIntCtrl)
		{
			DestroyInterruptController(pIntCtrl);
		}
		if (plcpuSpec)
		{
			/*Reset interrupt controller pointer. */
			plcpuSpec->pIntCtrl = NULL;
		}
		if (pBase && bMappedBySelf)
		{
			VirtualFree(pBase);
		}
	}
	return bResult;
}

/* Start all application processors. */
BOOL Start_AP()
{
	__LOGICALCPU_SPECIFIC* plcpuSpec = NULL;
	unsigned int processorID = __CURRENT_PROCESSOR_ID;
	__INTERRUPT_CONTROLLER* pIntCtrl = NULL;

	/* Get current CPU(BSP)'s specific information. */
	plcpuSpec = ProcessorManager.GetLogicalCPUSpecific(
		0,
		__GetChipID(processorID),
		__GetCoreID(processorID),
		__GetLogicalCPUID(processorID));
	BUG_ON(NULL == plcpuSpec);
	/* Get the corresponding interrupt controller object. */
	pIntCtrl = plcpuSpec->pIntCtrl;
	BUG_ON(NULL == pIntCtrl);

	/* 
	 * Start all AP processor(s) in system,according to the procedure
	 * specified in MP specification.
	 * Show a message first.
	 */
	//_hx_printk("Start all [%d] APs in system...\r\n", ProcessorManager.GetProcessorNum());
	/* Send Init IPI. */
	pIntCtrl->Send_Init_IPI(pIntCtrl, INTERRUPT_DESTINATION_ALL);
	/* Wait for 10ms. */
	__MicroDelay(10000);
	/* Send Startup IPI. */
	pIntCtrl->Send_Start_IPI(pIntCtrl, INTERRUPT_DESTINATION_ALL);
	/* Wait for 200us. */
	__MicroDelay(200);
	/* Send another Startup IPI. */
	pIntCtrl->Send_Start_IPI(pIntCtrl, INTERRUPT_DESTINATION_ALL);
	/* Wait for a short time. */
	__MicroDelay(100);
	return TRUE;
}

/* Stop all application processors. */
BOOL Stop_AP()
{
	return TRUE;
}

/*
 * Arch specific read write spin lock's implementation code.
 * Acquire a read lock.
 */
void __raw_rw_slock_rlock(__RW_SPIN_LOCK* rw_slock)
{
	unsigned long new_val, old_val;
	for (;;)
	{
		old_val = rw_slock->rw_slock;
		new_val = old_val + 1;
		if (__compare_and_swap(&rw_slock->rw_slock, new_val, old_val) == old_val)
		{
			/* Locked. */
			return;
		}
	}
}

/* Release a read lock. */
void __raw_rw_slock_runlock(__RW_SPIN_LOCK* rw_slock)
{
	__ATOMIC_DECREASE((__atomic_t*)&rw_slock->rw_slock);
}

/* Acquire a write lock. */
void __raw_rw_slock_wlock(__RW_SPIN_LOCK* rw_slock)
{
	unsigned long old_val, new_val;

	for (;;)
	{
		old_val = (rw_slock->rw_slock & 0x7FFFFFFF);
		new_val = (old_val | 0x80000000);
		if (__compare_and_swap(&rw_slock->rw_slock, new_val, old_val) == old_val)
		{
			/* Write locked, busying wait for all reader(s) over. */
			while (rw_slock->rw_slock & 0x7FFFFFFF);
			return;
		}
	}
}

/* Release a write lock. */
void __raw_rw_slock_wunlock(__RW_SPIN_LOCK* rw_slock)
{
	/* 
	 * Just set lock to 0, since there must no 
	 * read pending. 
	 */
	BUG_ON(rw_slock->rw_slock != 0x80000000);
	rw_slock->rw_slock = 0;
}

#endif //__I386__ && __CFG_SYS_SMP
