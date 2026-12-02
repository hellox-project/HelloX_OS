//***********************************************************************/
//    Author                    : Garry
//    Original Date             : Nov 05,2026
//    Module Name               : e1000_wd.c
//    Module Funciton           : 
//                                Keep alive watch dog for Intel e1000 series
//                                NIC. It's from a pending issue that one old
//                                DELL PC with 0x15A2(device ID) configured,
//                                suddenly hung when rx traffic increase, but
//                                OK before with same device driver. It's may
//                                lead by the hardware failure, or some unknown
//                                issue in driver source code, but no issue
//                                fond after 3 days trouble shotting with AI
//                                assistance. 
//                                So introduce the watch dog mechanism to monitor
//                                the NIC, if it's hang then reset it, make sure
//                                the net traffic can go. IP layer configurations
//                                are untouched.
//    Last modified Author      :
//    Last modified Date        :
//    Last modified Content     :
//                                1.
//                                2.
//    Lines number              :
//***********************************************************************/

#include "KAPI.H"
#include "stdlib.h"
#include "stdio.h"
#include "PCI_DRV.H"
#include "pci_ids.h"
#include "hx_inet.h"

#include "netmgr.h"
#include "e1000ex.h"

/* Watch dog kernel thread. */
__KERNEL_THREAD_OBJECT* pE1000Watchdog = NULL;

/* 
 * Drop all ethernet buffers queued for TX.
 * Called with priv->spin_lock held.
 */
static void __e1000_drop_tx(i825xx_device_t* priv)
{
	__ETHERNET_BUFFER* pPkt = NULL;

	while (priv->pCurrTxHeader)
	{
		pPkt = (__ETHERNET_BUFFER*)priv->pCurrTxHeader;
		priv->pCurrTxHeader = pPkt->pNext;
		pPkt->pNext = NULL;
		EthernetManager.DestroyEthernetBuffer(pPkt);
		/* Increase drop number. */
		priv->tx_drop++;
	}
	priv->pCurrTxTail = NULL;
	priv->currtxlist_size = 0;

	while (priv->pTxHeader)
	{
		pPkt = (__ETHERNET_BUFFER*)priv->pTxHeader;
		priv->pTxHeader = pPkt->pNext;
		pPkt->pNext = NULL;
		EthernetManager.DestroyEthernetBuffer(pPkt);
		/* Increase drop number. */
		priv->tx_drop++;
	}
	priv->pTxTail = NULL;
	priv->txlist_size = 0;
}

/*
 * Full MAC reset + re-init.
 * It does NOT touch genif/IP/MAC configuration in upper layer,
 * only drops queued packets and reinitializes hardware.
 */
void __e1000_hw_reinit(i825xx_device_t* priv)
{
	unsigned long ulFlags = 0;
	uint32_t ims = 0;
	int i = 0;

	if (NULL == priv)
	{
		return;
	}

	__ENTER_CRITICAL_SECTION_SMP(priv->spin_lock, ulFlags);
	if (priv->bInReset)
	{
		__LEAVE_CRITICAL_SECTION_SMP(priv->spin_lock, ulFlags);
		return;
	}
	priv->bInReset = TRUE;

	/* Mask NIC interrupts and stop queues. */
	mmio_write32(i825xx_REG_IMC, 0xFFFFFFFF);
	mmio_write32(i825xx_REG_RCTL, 0);
	mmio_write32(i825xx_REG_TCTL, TCTL_PSP);
	{
		uint32_t v = mmio_read32(priv->mmio_address + REG_TXDCTL);
		v &= ~DCTL_ENABLE;
		mmio_write32(priv->mmio_address + REG_TXDCTL, v);
		v = mmio_read32(priv->mmio_address + REG_RXDCTL);
		v &= ~DCTL_ENABLE;
		mmio_write32(priv->mmio_address + REG_RXDCTL, v);
	}
	mmio_read32(priv->mmio_address + 0xC0);

	/* Drop all queued/sending frames,packets are lost acceptedly. */
	__e1000_drop_tx(priv);

	/* Clear TX descriptors completely. */
	for (i = 0; i < NUM_TX_DESCRIPTORS; i++)
	{
		priv->tx_desc[i]->addr = 0;
		priv->tx_desc[i]->length = 0;
		priv->tx_desc[i]->cso = 0;
		priv->tx_desc[i]->cmd = 0;
		priv->tx_desc[i]->status = 0;
		priv->tx_desc[i]->css = 0;
		priv->tx_desc[i]->special = 0;
	}
	
	/* Clear RX descriptor status but keep buffer addresses. */
	for (i = 0; i < NUM_RX_DESCRIPTORS; i++)
	{
		priv->rx_desc[i]->status = 0;
		priv->rx_desc[i]->errors = 0;
		priv->rx_desc[i]->length = 0;
		priv->rx_desc[i]->checksum = 0;
		priv->rx_desc[i]->special = 0;
	}


	/* Toggle bus master to help clearing a wedged DMA engine. */
	pci_write_cmd(priv->pDev, PCI_COMMAND_MEMORY);
	ResetNic(priv);
	pci_write_cmd(priv->pDev, PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER);

	/* Re-apply chip specific settings and re-init queues. */
	initializes_hw_bits(priv);
	for (i = 0; i < 128; i++)
	{
		mmio_write32(i825xx_REG_MTA + (i * 4), 0);
	}
	net_i825xx_rx_init(priv);
	net_i825xx_tx_init(priv);
	mmio_write32(i825xx_REG_ITR, 0x00);

	/* Restore MAC address registers from genif,upper layer state kept. */
	if (priv->pGenif)
	{
		uint32_t ral = ((uint32_t)priv->pGenif->genif_ha[0]) |
			((uint32_t)priv->pGenif->genif_ha[1] << 8) |
			((uint32_t)priv->pGenif->genif_ha[2] << 16) |
			((uint32_t)priv->pGenif->genif_ha[3] << 24);
		uint32_t rah = ((uint32_t)priv->pGenif->genif_ha[4]) |
			((uint32_t)priv->pGenif->genif_ha[5] << 8) |
			0x80000000;
		mmio_write32(i825xx_REG_RAL, ral);
		mmio_write32(i825xx_REG_RAH, rah);
	}

	/* Re-enable interrupts and link,then enable RX. */
	ims = IMS_TXDW | IMS_TXQE | IMS_LSC |
		IMS_RXDMT0 | IMS_RXDW | IMS_RXO | IMS_RXSEQ;
	mmio_write32(i825xx_REG_IMS, ims);
	mmio_read32(priv->mmio_address + 0xC0);
	mmio_write32(i825xx_REG_CTRL,
		(mmio_read32(i825xx_REG_CTRL) | CTRL_SLU));
	net_i825xx_rx_enable(priv);

	priv->wd_last_tdh = mmio_read32(i825xx_REG_TDH);
	priv->wd_stall_count = 0;
	priv->bInReset = FALSE;
	priv->reset_count++;
	__LEAVE_CRITICAL_SECTION_SMP(priv->spin_lock, ulFlags);

	__LOG("[e1000_%d]TX stalled,hardware reset done.\r\n", priv->cardnum);
}

/* Watch dog thread routine. */
DWORD __e1000_watchdog(LPVOID pData)
{
	i825xx_device_t* priv = NULL;
	uint32_t tdh = 0;
	uint32_t status = 0;

	while (TRUE)
	{
		priv = pNicList;
		while (priv)
		{
			if (!priv->bInReset)
			{
				status = mmio_read32(i825xx_REG_STATUS);
				tdh = mmio_read32(i825xx_REG_TDH);

				/* Only check when link up and there are outstanding TX descriptors. */
				if ((status & (1 << 1)) &&
					(priv->old_tail != priv->tx_tail))
				{
					if (tdh == priv->wd_last_tdh)
					{
						priv->wd_stall_count++;
						/* 6 * 100ms no progress,reset it. */
						if (priv->wd_stall_count >= STALL_COUNTER_THRESH)
						{
							priv->wd_stall_count = 0;
							__e1000_hw_reinit(priv);
						}
					}
					else
					{
						priv->wd_last_tdh = tdh;
						priv->wd_stall_count = 0;
					}
				}
				else
				{
					priv->wd_last_tdh = tdh;
					priv->wd_stall_count = 0;
				}
			}
			priv = priv->pNext;
		}
		Sleep(WATCH_DOG_SLEEP_INTERVAL);
	}
	return 0;
}
