//***********************************************************************/
//    Author                    : Garry
//    Original Date             : Sep 05,2018
//    Module Name               : pic.c
//    Module Funciton           : 
//                                Programming Interrupt Controller(PIC)'s
//                                implementation code. 
//
//    Last modified Author      :
//    Last modified Date        :
//    Last modified Content     :
//                                1.
//                                2.
//    Lines number              :
//***********************************************************************/

#include <stdafx.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>

#include "arch.h"
#include "pic.h"
#include <smp.h>

#if defined(__CFG_SYS_SMP)
static __SPIN_LOCK pic_spin_lock = SPIN_LOCK_INIT_VALUE;
#define PIC_LOCK(flags)   __ENTER_CRITICAL_SECTION_SMP(pic_spin_lock, flags)
#define PIC_UNLOCK(flags) __LEAVE_CRITICAL_SECTION_SMP(pic_spin_lock, flags)
#else
#define PIC_LOCK(flags)   __DISABLE_LOCAL_INTERRUPT(flags)
#define PIC_UNLOCK(flags) __RESTORE_LOCAL_INTERRUPT(flags)
#endif

/* Mask a specified interrupt. */
void __Set_Interrupt_Mask(unsigned char ucVector)
{
	uint16_t port;
	uint8_t value;
	unsigned long ulFlags = 0;

	/* Only legacy 8259 PIC vectors 0x20..0x2F are maskable through this path. */
	if ((ucVector < INTERRUPT_VECTOR_BASE) || (ucVector > 0x2F))
	{
		return;
	}
	ucVector -= INTERRUPT_VECTOR_BASE;
	if (!__INTERRUPT_IS_MASKABLE(ucVector))
	{
		return;
	}
	PIC_LOCK(ulFlags);

	if (ucVector < 8)
	{
		port = PIC1_DATA;
	}
	else
	{
		port = PIC2_DATA;
		ucVector -= 8;
	}
	/* Combine the corresponding mask with old value. */
	value = __inb(port) | (1 << ucVector);
	__outb(value, port);
	PIC_UNLOCK(ulFlags);
}

/* Unmask a specified interrupt. */
void __Clear_Interrupt_Mask(unsigned char ucVector)
{
	uint16_t port;
	uint8_t value;
	unsigned long ulFlags = 0;

	/* Ignore non-PIC vectors (local APIC timer/IPI, soft vectors, etc.). */
	if ((ucVector < INTERRUPT_VECTOR_BASE) || (ucVector > 0x2F))
	{
		return;
	}
	ucVector -= INTERRUPT_VECTOR_BASE;
	if (!__INTERRUPT_IS_MASKABLE(ucVector))
	{
		return;
	}

	if (ucVector < 8)
	{
		port = PIC1_DATA;
	}
	else
	{
		port = PIC2_DATA;
		ucVector -= 8;
	}
	PIC_LOCK(ulFlags);
	/* Clear the corresponding mask from the old value. */
	value = __inb(port) & ~(1 << ucVector);
	__outb(value, port);
	PIC_UNLOCK(ulFlags);
}

/*
* Mask all interrupts,is called in begin of
* system initialization.
*/
void __Mask_All()
{
	for (unsigned char i = 0; i < 16; i++)
	{
		if (i == 2)
		{
			/* 
			 * Skip the cascading pin,it should alwarys 
			 * enabled since the sub-level PIC will use
			 * it.
			 */
			continue;
		}
		__Set_Interrupt_Mask(i + INTERRUPT_VECTOR_BASE);
	}
}
