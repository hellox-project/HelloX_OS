//***********************************************************************/
//    Module Name               : smp_diag.h
//    Module Funciton           : SMP boot/runtime diagnostics for x86.
//***********************************************************************/

#ifndef __SMP_DIAG_H__
#define __SMP_DIAG_H__

#include <config.h>
#include <types.h>
#include <stdint.h>

#if defined(__I386__) && defined(__CFG_SYS_SMP)
#define HX_SMP_DIAG 1
#else
#define HX_SMP_DIAG 0
#endif

/* AP boot stage markers shown by the smpstat command. */
#define SMP_DIAG_STAGE_NONE    0
#define SMP_DIAG_STAGE_ENTRY   1
#define SMP_DIAG_STAGE_VMM     2
#define SMP_DIAG_STAGE_APIC    3
#define SMP_DIAG_STAGE_TASK    4
#define SMP_DIAG_STAGE_IDLE    5
#define SMP_DIAG_STAGE_READY   6
#define SMP_DIAG_STAGE_FAILED  0xEE

#if HX_SMP_DIAG
void SmpDiagInit(void);
void SmpDiagSetOnline(unsigned int cpu, unsigned int stage);
void SmpDiagSetStage(unsigned int cpu, unsigned int stage);
void SmpDiagRecordInterrupt(unsigned int cpu, unsigned char vector);
void SmpDiagRecordSchedule(unsigned int cpu);
void SmpDiagRecordException(unsigned int cpu, unsigned char vector,
	unsigned long eip, unsigned long cr2, unsigned long error);
void SmpDiagRecordSpinContention(void);
void SmpDiagRecordSpinTimeout(unsigned int cpu);
void SmpDiagMarkApBootTimeout(unsigned int cpu, uint64_t cpu_map, uint64_t start_flags);
void SmpDiagShow(void);
#endif

#endif //__SMP_DIAG_H__
