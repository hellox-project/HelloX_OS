//***********************************************************************/
//    Author                    : Garry
//    Original Date             : 26 JAN,2009
//    Module Name               : IDEBASE.CPP
//    Module Funciton           : 
//    Description               : Low level routines,such as read sector and write sector,
//                                are implemented in this file.
//    Last modified Author      :
//    Last modified Date        : 04 Jun,2011
//    Last modified Content     :
//                                1. It will fail in some occasion when try to read harddisk directly,maybe caused
//                                   by modern S-ATA architecture,so use BIOSReadSector and BIOSWriteSector to replace
//                                   the original ReadSector and WriteSector code;
//                                2.
//    Lines number              :
//    Extra comment             : Today is 26 JAN,2009.In china's traditional canlendar,
//                                today is spring festival,i.e,new year.
//                                I like spring festival,in fact,most chinese like spring 
//                                festival,today can lead me recalling the time I was a child.
//***********************************************************************/

#include <stdafx.h>
#include <stdio.h>

#include "idebase.h"
#include "bios.h"
#include <smp.h>

#if 0
BOOL ReadHDSector(LPVOID lpBuffer,
				  UCHAR byStartSector,
				  UCHAR byCylinderLo,
				  UCHAR byCylinderHi,
				  UCHAR byCtrlDrvHdr)     //bit 0 - 3 : Header.
				                          //bit 4     : Driver.
										  //bit 5 - 7 : Controller.
{
	BOOL          bResult      = FALSE;
	DWORD         dwCounter    = 0x00000000;
	UCHAR         byFlags      = 0x00;
	UCHAR         byDrvHdr     = 0x00;

	if(NULL == lpBuffer)
		return bResult;
	if(byCtrlDrvHdr >= 32)               //Currently,the system can not support
		                                 //more than one controller.
        return bResult;

	//---------- ** debug ** -------------
	WriteByteToPort(0x00,IDE_CTRL0_PORT_CTRL);  //Build the controller method.

	while(dwCounter < 0xFFFFFFFF)       //Wait for controller and driver ready.
	{
		ReadByteFromPort(&byFlags,IDE_CTRL0_PORT_STATUS);
		if(!CONTROLLER_READY(byFlags) || !DRIVER_READY(byFlags))
		{
			dwCounter ++;
			continue;
		}
		break;
	}
	if(0xFFFFFFFF == dwCounter)        //Time out.
	{
		PrintLine("The controller or driver is not ready in waiting time.");
		return bResult;
	}

	switch(16 & byCtrlDrvHdr)         //Determine which driver is to be accessed.
	{
	case 0:
		byDrvHdr = FORM_DRIVER_HEADER(IDE_DRV0_LBA,byCtrlDrvHdr);
		break;
	case 16:
		byDrvHdr = FORM_DRIVER_HEADER(IDE_DRV1_LBA,byCtrlDrvHdr);
		break;
	default:
		return bResult;
		break;
	}

	WriteByteToPort(0x4b,IDE_CTRL0_PORT_PRECOMP);
	WriteByteToPort(0x01,IDE_CTRL0_PORT_SECTORNUM);
	WriteByteToPort(byStartSector,IDE_CTRL0_PORT_STARTSECTOR);
	WriteByteToPort(byCylinderLo,IDE_CTRL0_PORT_CYLINDLO);
	WriteByteToPort(byCylinderHi,IDE_CTRL0_PORT_CYLINDHI);
	WriteByteToPort(byDrvHdr,IDE_CTRL0_PORT_HEADER);
	WriteByteToPort(IDE_CMD_READ,IDE_CTRL0_PORT_CMD);

	while(TRUE)
	{
		ReadByteFromPort(&byFlags,IDE_CTRL0_PORT_STATUS);
		if(CONTROLLER_READY(byFlags))
			break;
	}

    ReadWordStringFromPort(lpBuffer,512,IDE_CTRL0_PORT_DATA);

	bResult = TRUE;
	return bResult;
}
#endif

/*
 * Direct programmed-I/O (PIO) sector access for the primary IDE
 * controller (ports 0x1F0..0x1F7 and control 0x3F6).
 *
 * The old implementation routed every read/write through a real-mode
 * BIOS service.  That is unsafe under SMP: the BIOS switch reinitializes
 * the shared 8259 PIC to the real-mode vector base (0x08/0x70), disables
 * paging and enables interrupts on the calling CPU.  Any other CPU that
 * takes a timer or device interrupt during that window receives a
 * hardware interrupt at vector 0x08 (double-fault gate) or 0x70 and
 * corrupts its context.  Keep disk I/O entirely in protected mode and
 * serialise access to the single IDE channel with a spin lock.
 */
#define IDE_SECTOR_SIZE       512U
#define IDE_MAX_CHUNK_SECTORS 128U
#define IDE_LBA28_LIMIT       (1U << 28)
#define IDE_POLL_TIMEOUT      10000000U

#define IDE_STATUS_BSY        0x80
#define IDE_STATUS_DRDY       0x40
#define IDE_STATUS_DF         0x20
#define IDE_STATUS_DRQ        0x08
#define IDE_STATUS_ERR        0x01

#define IDE_CMD_READ_SECTORS  0x20
#define IDE_CMD_WRITE_SECTORS 0x30
#define IDE_CMD_CACHE_FLUSH   0xE7

#if defined(__CFG_SYS_SMP)
static __SPIN_LOCK ide_spin_lock = SPIN_LOCK_INIT_VALUE;
#define IDE_LOCK(flags)   __ENTER_CRITICAL_SECTION_SMP(ide_spin_lock, flags)
#define IDE_UNLOCK(flags) __LEAVE_CRITICAL_SECTION_SMP(ide_spin_lock, flags)
#else
#define IDE_LOCK(flags)   __DISABLE_LOCAL_INTERRUPT(flags)
#define IDE_UNLOCK(flags) __RESTORE_LOCAL_INTERRUPT(flags)
#endif

/* Four reads of the alternate status register give the required 400ns delay. */
static void IdeSelectDelay(void)
{
	int i;
	for (i = 0; i < 4; i++)
	{
		(void)__inb(IDE_CTRL0_PORT_CTRL);
	}
}

static BOOL IdeWaitNotBusy(void)
{
	DWORD loop = IDE_POLL_TIMEOUT;
	BYTE status = 0;

	while (loop--)
	{
		status = __inb(IDE_CTRL0_PORT_STATUS);
		if (0xFF == status)
		{
			/* Floating bus: no controller/device present. */
			return FALSE;
		}
		if (0 == (status & IDE_STATUS_BSY))
		{
			return TRUE;
		}
	}
	return FALSE;
}

static BOOL IdeWaitDataRequest(void)
{
	DWORD loop = IDE_POLL_TIMEOUT;
	BYTE status = 0;

	while (loop--)
	{
		status = __inb(IDE_CTRL0_PORT_STATUS);
		if (0xFF == status)
		{
			return FALSE;
		}
		if (status & (IDE_STATUS_ERR | IDE_STATUS_DF))
		{
			return FALSE;
		}
		if ((0 == (status & IDE_STATUS_BSY)) && (status & IDE_STATUS_DRQ))
		{
			return TRUE;
		}
	}
	return FALSE;
}

static BOOL IdeCheckStatus(void)
{
	BYTE status = __inb(IDE_CTRL0_PORT_STATUS);
	if (status & (IDE_STATUS_ERR | IDE_STATUS_DF))
	{
		return FALSE;
	}
	return (0 == (status & IDE_STATUS_BSY)) ? TRUE : FALSE;
}

static BOOL IdeIssueCommand(int nHdNum, DWORD lba, BYTE sectors, BYTE command)
{
	if (!IdeWaitNotBusy())
	{
		return FALSE;
	}
	/* LBA28 mode, master/slave selection, top 4 LBA bits in drive/head. */
	__outb((BYTE)(0xE0 | ((nHdNum & 1) << 4) | ((lba >> 24) & 0x0F)),
		IDE_CTRL0_PORT_HEADER);
	IdeSelectDelay();
	if (!IdeWaitNotBusy())
	{
		return FALSE;
	}
	__outb(sectors, IDE_CTRL0_PORT_SECTORNUM);
	__outb((BYTE)(lba & 0xFF), IDE_CTRL0_PORT_STARTSECTOR);
	__outb((BYTE)((lba >> 8) & 0xFF), IDE_CTRL0_PORT_CYLINDLO);
	__outb((BYTE)((lba >> 16) & 0xFF), IDE_CTRL0_PORT_CYLINDHI);
	__outb(command, IDE_CTRL0_PORT_CMD);
	return TRUE;
}

static BOOL IdeReadChunk(int nHdNum, DWORD lba, DWORD sectors, BYTE* buffer)
{
	DWORD i;

	if (!IdeIssueCommand(nHdNum, lba, (BYTE)sectors, IDE_CMD_READ_SECTORS))
	{
		return FALSE;
	}
	for (i = 0; i < sectors; i++)
	{
		if (!IdeWaitDataRequest())
		{
			return FALSE;
		}
		__inws(buffer + (i * IDE_SECTOR_SIZE), IDE_SECTOR_SIZE,
			IDE_CTRL0_PORT_DATA);
	}
	if (!IdeWaitNotBusy())
	{
		return FALSE;
	}
	return IdeCheckStatus();
}

static BOOL IdeWriteChunk(int nHdNum, DWORD lba, DWORD sectors, BYTE* buffer)
{
	DWORD i;

	if (!IdeIssueCommand(nHdNum, lba, (BYTE)sectors, IDE_CMD_WRITE_SECTORS))
	{
		return FALSE;
	}
	for (i = 0; i < sectors; i++)
	{
		if (!IdeWaitDataRequest())
		{
			return FALSE;
		}
		__outws(buffer + (i * IDE_SECTOR_SIZE), IDE_SECTOR_SIZE,
			IDE_CTRL0_PORT_DATA);
	}
	if (!IdeWaitNotBusy())
	{
		return FALSE;
	}
	return IdeCheckStatus();
}

/*
 * Read one or several sector(s) from a specified hard disk.
 * Please make sure the pBuffer is long enough to contain the
 * sectors to read.
 */
BOOL ReadSector(int nHdNum, DWORD dwStartSector, DWORD dwSectorNum, BYTE* pBuffer)
{
	BOOL bResult = TRUE;
	DWORD done = 0;
	unsigned long flags = 0;

	if ((nHdNum < 0) || (nHdNum > 1) || (NULL == pBuffer) || (0 == dwSectorNum))
	{
		return FALSE;
	}
	if ((dwStartSector >= IDE_LBA28_LIMIT) ||
		(dwSectorNum > (IDE_LBA28_LIMIT - dwStartSector)))
	{
		return FALSE;
	}

	IDE_LOCK(flags);
	while (done < dwSectorNum)
	{
		DWORD chunk = dwSectorNum - done;
		if (chunk > IDE_MAX_CHUNK_SECTORS)
		{
			chunk = IDE_MAX_CHUNK_SECTORS;
		}
		if (!IdeReadChunk(nHdNum, dwStartSector + done, chunk,
			pBuffer + (done * IDE_SECTOR_SIZE)))
		{
			bResult = FALSE;
			break;
		}
		done += chunk;
	}
	IDE_UNLOCK(flags);
	return bResult;
}

/*
 * Write one or several sector(s) to a specified hard disk.
 * Please make sure the pBuffer is long enough to contain the
 * sectors to write.
 */
BOOL WriteSector(int nHdNum, DWORD dwStartSector, DWORD dwSectorNum, BYTE* pBuffer)
{
	BOOL bResult = TRUE;
	DWORD done = 0;
	unsigned long flags = 0;

	if ((nHdNum < 0) || (nHdNum > 1) || (NULL == pBuffer) || (0 == dwSectorNum))
	{
		return FALSE;
	}
	if ((dwStartSector >= IDE_LBA28_LIMIT) ||
		(dwSectorNum > (IDE_LBA28_LIMIT - dwStartSector)))
	{
		return FALSE;
	}

	IDE_LOCK(flags);
	while (done < dwSectorNum)
	{
		DWORD chunk = dwSectorNum - done;
		if (chunk > IDE_MAX_CHUNK_SECTORS)
		{
			chunk = IDE_MAX_CHUNK_SECTORS;
		}
		if (!IdeWriteChunk(nHdNum, dwStartSector + done, chunk,
			pBuffer + (done * IDE_SECTOR_SIZE)))
		{
			bResult = FALSE;
			break;
		}
		done += chunk;
	}
	if (bResult)
	{
		/* Flush the device write cache so host-side checks see the data. */
		if (IdeWaitNotBusy())
		{
			__outb(IDE_CMD_CACHE_FLUSH, IDE_CTRL0_PORT_CMD);
			(void)IdeWaitNotBusy();
		}
	}
	IDE_UNLOCK(flags);
	return bResult;
}

/*
 * Issue the IDENTIFY command and return the result.
 * pBuffer will contain the content returned by IDENTIFY command.
 */
BOOL Identify(int nHdNum, BYTE* pBuffer)
{
	BOOL bResult = FALSE;
	unsigned long flags = 0;

	if ((nHdNum < 0) || (nHdNum > 1) || (NULL == pBuffer))
	{
		return FALSE;
	}
	IDE_LOCK(flags);
	if (!IdeWaitNotBusy())
	{
		IDE_UNLOCK(flags);
		return FALSE;
	}
	__outb((BYTE)(0xE0 | ((nHdNum & 1) << 4)), IDE_CTRL0_PORT_HEADER);
	IdeSelectDelay();
	if (!IdeWaitNotBusy())
	{
		goto __TERMINAL;
	}
	__outb(0, IDE_CTRL0_PORT_SECTORNUM);
	__outb(0, IDE_CTRL0_PORT_STARTSECTOR);
	__outb(0, IDE_CTRL0_PORT_CYLINDLO);
	__outb(0, IDE_CTRL0_PORT_CYLINDHI);
	__outb(IDE_CMD_IDENTIFY, IDE_CTRL0_PORT_CMD);
	if (!IdeWaitDataRequest())
	{
		goto __TERMINAL;
	}
	__inws(pBuffer, IDE_SECTOR_SIZE, IDE_CTRL0_PORT_DATA);
	if (!IdeWaitNotBusy())
	{
		goto __TERMINAL;
	}
	bResult = IdeCheckStatus();

__TERMINAL:
	IDE_UNLOCK(flags);
	return bResult;
}

/*
 * Initialization routine for IDE controller 0.
 * The interrupt line stays disabled (nIEN=1); all transfers use PIO
 * polling so no IDE IRQ is required in UP or SMP mode.
 */
BOOL IdeInitialize()
{
	__outb(0x02, IDE_CTRL0_PORT_CTRL);
	IdeSelectDelay();
	(void)IdeWaitNotBusy();
	return TRUE;
}
