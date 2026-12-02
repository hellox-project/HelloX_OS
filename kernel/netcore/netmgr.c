//***********************************************************************/
//    Author                    : Garry
//    Original Date             : Oct 12, 2017
//    Module Name               : netmgr.h
//    Module Funciton           : 
//                                Network manager object's implementation.
//                                Network manager is the core object of network
//                                subsystem in HelloX,it supplies network common
//                                service,such as timer,common task,...
//
//    Last modified Author      :
//    Last modified Date        :
//    Last modified Content     :
//                                1.
//                                2.
//    Lines number              :
//***********************************************************************/

#include <StdAfx.h>
#include <stdio.h>

#include "netcfg.h"
#include "proto.h"
#include "genif.h"
#include "netmgr.h"
#include "routmgr/rtmgr.h"
#include "netglob.h"

#include "lwip/inet.h"

/* Initializer of network manager. */
static BOOL NetMgrInitialize(__NETWORK_MANAGER* pMgr)
{
	BOOL bResult = FALSE;
	int i = 0;

	BUG_ON(NULL == pMgr);

	/* Initialize network global object. */
	NetworkGlobal.Initialize(&NetworkGlobal);

	/* Initialize all network protocol object(s) in system. */
	i = 0;
	while ((NetworkProtocolArray[i].szProtocolName != NULL) && 
		(NetworkProtocolArray[i].ucProtocolType))
	{
		if (!NetworkProtocolArray[i].Initialize(&NetworkProtocolArray[i]))
		{
			/* Fail of any protocol object's initialization will lead whole failure. */
			goto __TERMINAL;
		}
		_hx_printf("Init [%s] OK.\r\n",NetworkProtocolArray[i].szProtocolName);
		i++;
	}

	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/* 
 * Create a generic netif object and returns it's base,the
 * caller then should initialize it,and register it into
 * system by calling RegisterGenif routine.
 * -- Parent genif(parent) must be hold(increase ref-counter)
 * -- by caller of this routine, this is the assumption of
 * -- current implementation. It maybe optimized that the parent
 * -- is obtained in this routine, and the parameter @parent
 * -- should be changed to string in this case, in the future.
 */
static __GENERIC_NETIF* __CreateGenif(__GENERIC_NETIF* parent,
	__GENIF_DESTRUCTOR destructor)
{
	__GENERIC_NETIF* pGenif = NULL;
	unsigned long ulFlags = 0;

	/* 
	 * Create genif from kerne heap. 
	 * We use aligned allocation and keep the last 2 bits as 0,
	 * so this 2 bits could be used by other modules,such as IP protocol,
	 * to distinguish it's a genif or an ethernet interface just 
	 * by given a pointer.
	 */
	pGenif = (__GENERIC_NETIF*)_hx_aligned_malloc(sizeof(__GENERIC_NETIF), 4);
	if (NULL == pGenif)
	{
		goto __TERMINAL;
	}
	/* Clear it and initiailze it's refer counter. */
	memset((void*)pGenif, 0, sizeof(__GENERIC_NETIF));

	__ATOMIC_INCREASE(&pGenif->if_count);
	pGenif->genif_destructor = destructor;
	pGenif->pGenifParent = parent;
	__INIT_SPIN_LOCK(pGenif->spin_lock, "genif");
	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	pGenif->if_index = NetworkManager.genif_index;
	NetworkManager.genif_index++;
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

__TERMINAL:
	return pGenif;
}

/* 
 * Local helper to verify a genif object's member member's 
 * value before register it into system. 
 */
static BOOL __VerifyGenifMembers(__GENERIC_NETIF* pGenif)
{
	if (0 == pGenif->if_count)
	{
		return FALSE;
	}
	if (NULL == pGenif->genif_input)
	{
		/* Packet input routine must be specified. */
		return FALSE;
	}
	if (NULL == pGenif->genif_l2_output)
	{
		/* Packet sending routine must be present. */
		return FALSE;
	}
	if (0 == pGenif->genif_name[0])
	{
		/* Name must be specified. */
		return FALSE;
	}
	if (pGenif->pGenifNext)
	{
		/* Re-register may raise. */
		return FALSE;
	}
	return TRUE;
}

/* Check if genif's name conflict. */
static BOOL __VerifyGenifName(const char* genif_name)
{
	unsigned long ulFlags;
	BOOL bResult = FALSE;
	__GENERIC_NETIF* pGenif = NULL;

	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	pGenif = NetworkManager.pGenifRoot;
	while (pGenif)
	{
		if (strcmp(genif_name, pGenif->genif_name) == 0)
		{
			/* name already used. */
			__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
			goto __TERMINAL;
		}
		pGenif = pGenif->pGenifNext;
	}
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	
	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/*
 * Verify a genif object,to check if it's a
 * legal generic netif object in system, or just 
 * a illegal pointer.
 * NOTE: No protection applied to this routine,since
 * the caller must obtain network manager's spin lock
 * before call it.
 */
static BOOL __VerifyGenif(__GENERIC_NETIF* pGenif)
{
	__GENERIC_NETIF* pNext = NetworkManager.pGenifRoot;

	while (pNext)
	{
		if (pGenif == pNext)
		{
			/* Valid object. */
			return TRUE;
		}
		pNext = pNext->pGenifNext;
	}
	return FALSE;
}

/*
 * A local helper to bind a genif to network protocols in
 * system.
 * The AddGenif routine of all protocols will be invoked,
 * and the protocol object's base will be saved to protocol
 * bingding array of the genif,if bind success.
 */
static BOOL __ProtocolBind(__GENERIC_NETIF* pGenif)
{
	BOOL bResult = FALSE;
	__NETWORK_PROTOCOL* pProtocol = NULL;
	int proto_idx = 0, bind_idx = 0;

	/* Clear the protocol binding array. */
	memset(pGenif->proto_binding, 0, sizeof(pGenif->proto_binding));
	while ((NetworkProtocolArray[proto_idx].szProtocolName) &&
		bind_idx < GENIF_MAX_PROTOCOL_BINDING)
	{
		pProtocol = &NetworkProtocolArray[proto_idx];
		proto_idx++;
		pGenif->proto_binding[bind_idx].pIfState = pProtocol->AddGenif(pGenif);
		if (pGenif->proto_binding[bind_idx].pIfState)
		{
			/* Genif added to protocol success,bind OK. */
			pGenif->proto_binding[bind_idx].pProtocol = pProtocol;
			bind_idx++;
			bResult = TRUE;
		}
	}

	return bResult;
}

/*
 * Register a genif object created by CreateGenif routine into system.
 * The genif is visiable to system only after registration through this
 * routine.
 */
static BOOL __RegisterGenif(__GENERIC_NETIF* pGenif)
{
	unsigned long ulFlags;
	BOOL bResult = FALSE;

	BUG_ON(NULL == pGenif);
	/* Validates the generic netif object. */
	BUG_ON(0 == pGenif->if_count);
	if (!__VerifyGenifMembers(pGenif))
	{
		/* Invalid genif object. */
		goto __TERMINAL;
	}
	/* Make sure genif's name is not conflict. */
	if (!__VerifyGenifName(pGenif->genif_name))
	{
		_hx_printf("[%s]genif's name[%s] is used already.\r\n",
			__func__, pGenif->genif_name);
		goto __TERMINAL;
	}

	/* 
	 * Load saved configure of this genif from 
	 * in memory database. 
	 */
	if (!GetGenifConfig(pGenif))
	{
		__LOG("[%s]failed to get saved config for genif[%s]\r\n",
			__func__, pGenif->genif_name);
	}

	/* Bind the genif to all network protocols. */
	if (!__ProtocolBind(pGenif))
	{
		/* Just show a warning. */
		_hx_printf("No protocol bind to genif[%s].\r\n", pGenif->genif_name);
	}

	/* Register it into proper location according to it's parent. */
	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	if (pGenif->pGenifParent)
	{
		/* Insert into parent genif's children list. */
		pGenif->pGenifSibling = pGenif->pGenifParent->pGenifChild;
		pGenif->pGenifParent->pGenifChild = pGenif;
	}
	/* Insert into the genif global list of network manager. */
	if (NULL == NetworkManager.pGenifLast)
	{
		/* The first one in global list. */
		BUG_ON(NetworkManager.pGenifRoot);
		NetworkManager.pGenifRoot = pGenif;
		NetworkManager.pGenifLast = pGenif;
		pGenif->pGenifNext = NULL;
		NetworkManager.genif_num++;
	}
	else
	{
		/* Append to existing genif's back. */
		BUG_ON(NULL == NetworkManager.pGenifRoot);
		pGenif->pGenifNext = NULL;
		NetworkManager.pGenifLast->pGenifNext = pGenif;
		NetworkManager.pGenifLast = pGenif;
		NetworkManager.genif_num++;
	}
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/*
 * Local helper routine to destroy a genif.
 * It's the reverse operation of RegisterGenif.
 * Operation steps:
 * 1. Delete it from Network manager's global genif list;
 * 2. Clear all children's parent pointer and sibling pointer;
 * 3. Destroy children's refer counter,and destroy it if no reference;
 * 4. Release the memory.
 * Note:no protection applied to this routine,the caller
 * must obtain network manager's spin lock before invoke it.
 */
static BOOL __DestroyGenif(__GENERIC_NETIF* pGenif)
{
	BOOL bResult = FALSE;
	__GENERIC_NETIF* pSibling = NULL, *pParent = NULL, *pChild = NULL;
	__GENERIC_NETIF* pCurrChild = NULL;

	/* Remove from network manager's global list. */
	if (pGenif == NetworkManager.pGenifRoot)
	{
		/* First one. */
		if (pGenif == NetworkManager.pGenifLast)
		{
			/* Also is the last one. */
			NetworkManager.pGenifRoot = NULL;
			NetworkManager.pGenifLast = NULL;
			NetworkManager.genif_num--;
		}
		else
		{
			/* Not last one. */
			NetworkManager.pGenifRoot = pGenif->pGenifNext;
			NetworkManager.genif_num--;
		}
	}
	else
	{
		/* Not the first one. */
		pCurrChild = NetworkManager.pGenifRoot;
		while (pCurrChild)
		{
			if (pCurrChild->pGenifNext == pGenif)
			{
				/* Located the genif in list. */
				pCurrChild->pGenifNext = pGenif->pGenifNext;
				if (NULL == pGenif->pGenifNext)
				{
					/* genif is the last one. */
					NetworkManager.pGenifLast = pCurrChild;
				}
				NetworkManager.genif_num--;
				break;
			}
			pCurrChild = pCurrChild->pGenifNext;
		}
		if (NULL == pCurrChild)
		{
			/* Show a warning. */
			_hx_printk("%s:genif not in global list.\r\n", __func__);
		}
	}

	/* Dismiss all children if has any. */
	if (pGenif->pGenifChild)
	{
		pCurrChild = pGenif->pGenifChild;
		while (pCurrChild)
		{
			pChild = pCurrChild;
			pCurrChild = pCurrChild->pGenifSibling;
			/* Clear child's parent and sibling. */
			pChild->pGenifParent = NULL;
			pChild->pGenifSibling = NULL;
			/* 
			 * Decrease child's refer counter since 
			 * parent(pGenif) no longer refer it.
			 */
			__ATOMIC_DECREASE(&pChild->if_count);
			if (0 == pChild->if_count)
			{
				__DestroyGenif(pChild);
			}
		}
	}
	
	/* Destroy the genif object. */
	_hx_free(pGenif);

	bResult = TRUE;
	return bResult;
}

/* Unlink the genif from global list. */
static void __unlink_genif(__GENERIC_NETIF* pGenif)
{
	__GENERIC_NETIF* pSibling = NULL, *pParent = NULL, *pChild = NULL;
	__GENERIC_NETIF* pCurrChild = NULL;

	/* Remove from network manager's global list. */
	if (pGenif == NetworkManager.pGenifRoot)
	{
		/* First one. */
		if (pGenif == NetworkManager.pGenifLast)
		{
			/* Also is the last one. */
			NetworkManager.pGenifRoot = NULL;
			NetworkManager.pGenifLast = NULL;
			NetworkManager.genif_num--;
		}
		else
		{
			/* Not last one. */
			NetworkManager.pGenifRoot = pGenif->pGenifNext;
			NetworkManager.genif_num--;
		}
	}
	else
	{
		/* Not the first one. */
		pCurrChild = NetworkManager.pGenifRoot;
		while (pCurrChild)
		{
			if (pCurrChild->pGenifNext == pGenif)
			{
				/* Located the genif in list. */
				pCurrChild->pGenifNext = pGenif->pGenifNext;
				if (NULL == pGenif->pGenifNext)
				{
					/* genif is the last one. */
					NetworkManager.pGenifLast = pCurrChild;
				}
				NetworkManager.genif_num--;
				break;
			}
			pCurrChild = pCurrChild->pGenifNext;
		}
		if (NULL == pCurrChild)
		{
			/* Show a warning. */
			_hx_printk("%s:genif not in global list.\r\n", __func__);
		}
	}
}

/*
 * Notify all protocols bound to the specified genif that
 * this genif will be released.
 * Protocol objects should release all resources associated
 * with the genif.
 */
static BOOL __protocol_unbind(__GENERIC_NETIF* pGenif)
{
	return FALSE;
}

/* 
 * Decrease reference counter of generic netif, and 
 * destroy it if refer counter reaches 0.
 * It's children branch is also released recursively.
 */
static BOOL __ReleaseGenif(__GENERIC_NETIF* pGenif)
{
	unsigned long ulFlags = 0;
	BOOL bResult = FALSE;
	__GENERIC_NETIF* parent_genif = NULL;

	BUG_ON(NULL == pGenif);

	/* Must obtain network manager's spin lock. */
	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	/* Verify the object. */
	if (!__VerifyGenif(pGenif))
	{
		__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
		goto __TERMINAL;
	}
	/* Decrease refer counter. */
	__ATOMIC_DECREASE(&pGenif->if_count);
	if (pGenif->if_count)
	{
		/* Genif is used now. */
		__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
		goto __TERMINAL;
	}

	/*
	* Just release it if does not refered yet.
	* Unlink it from parent's child list if it has
	* parent.
	*/
	if (pGenif->pGenifParent)
	{
		__GENERIC_NETIF* pParent = pGenif->pGenifParent;
		__GENERIC_NETIF* pSibling = NULL;

		parent_genif = pGenif->pGenifParent;

		/* Remove itself from sibling list. */
		pSibling = pParent->pGenifChild;
		if (pSibling == pGenif)
		{
			/* First one in list. */
			pParent->pGenifChild = pGenif->pGenifSibling;
		}
		else
		{
			while (pSibling)
			{
				if (pSibling->pGenifSibling == pGenif)
				{
					pSibling->pGenifSibling = pGenif->pGenifSibling;
					break;
				}
				pSibling = pSibling->pGenifSibling;
			}
		}
	}
	/* Reset parent/sibling pointers. */
	pGenif->pGenifParent = pGenif->pGenifSibling = NULL;

	/* Unlink it from global list. */
	__unlink_genif(pGenif);
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

	/* Release it's parent if has. */
	if (parent_genif)
	{
		__ReleaseGenif(parent_genif);
	}

	/* Notify protocols that bind to this genif. */
	__protocol_unbind(pGenif);

	/* Releae memory. */
	_hx_free(pGenif);
	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/* Increase refer counter of genif, returns the old value. */
static __atomic_t __GetGenif(__GENERIC_NETIF* pGenif)
{
	unsigned long ulFlags = 0;
	__atomic_t ret_val = 0;

	BUG_ON(NULL == pGenif);

	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	if (!__VerifyGenif(pGenif))
	{
		/* Invalid genif object. */
		__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
		goto __TERMINAL;
	}
	/* Increase it's refer counter. */
	ret_val = pGenif->if_count;
	__ATOMIC_INCREASE(&pGenif->if_count);
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

__TERMINAL:
	return ret_val;
}

/*
 * Returns all generic network interfaces info.
 * The caller should specify a bulk of memory,this routine
 * will pack all genifs in system into this memory block,with
 * operation routines set to NULL,buff_req should be set as
 * the buffer's length by caller,genif's number will be returned
 * as return value.
 * 0 will be returned if buffer is not enough and buff_req will
 * be set by this routine to indicate the required memory,caller
 * should invoke this routine again with a larger memory buffer.
 * -1 will be returned in case of bad parameters,or no genif
 * in system at all.
 */
static int __GetGenifInfo(__GENERIC_NETIF* pGenifList, unsigned long* buff_req)
{
	unsigned long genif_num = 0;
	unsigned long ulFlags = 0;
	int ret_val = -1;
	__GENERIC_NETIF* pCopyStart = NULL;

	if ((NULL == pGenifList) || (NULL == buff_req))
	{
		goto __TERMINAL;
	}

	/* Pack all genif objects into user specified buffer. */
	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	genif_num = NetworkManager.genif_num;
	if (0 == genif_num)
	{
		/* No genif in system. */
		ret_val = -1;
		__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
		goto __TERMINAL;
	}
	if (*buff_req < genif_num * sizeof(__GENERIC_NETIF))
	{
		/* Buffer too small. */
		*buff_req = genif_num * sizeof(__GENERIC_NETIF);
		ret_val = 0;
		__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
		goto __TERMINAL;
	}
	pCopyStart = NetworkManager.pGenifRoot;
	while (pCopyStart)
	{
		memcpy(pGenifList, pCopyStart, sizeof(__GENERIC_NETIF));
		/* Clear the internal used members. */
		pGenifList->pGenifNext = NULL;
		/* Move to next. */
		pGenifList++;
		pCopyStart = pCopyStart->pGenifNext;
	}
	ret_val = genif_num;
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

__TERMINAL:
	return ret_val;
}

/* Local helper routine used to retrieve genif by it's index. */
static __GENERIC_NETIF* __GetGenifByIndex(unsigned long genif_index)
{
	unsigned long ulFlags;
	__GENERIC_NETIF* pGenif = NULL;

	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	pGenif = NetworkManager.pGenifRoot;
	while (pGenif)
	{
		if (genif_index == pGenif->if_index)
		{
			break;
		}
		pGenif = pGenif->pGenifNext;
	}
	/* Increase the refer counter. */
	if (pGenif)
	{
		__ATOMIC_INCREASE(&pGenif->if_count);
	}
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

	return pGenif;
}

/* Local helper routine used to retrieve genif by it's name. */
static __GENERIC_NETIF* __GetGenifByName(const char* genif_name)
{
	unsigned long ulFlags;
	__GENERIC_NETIF* pGenif = NULL;

	/* Verify the name's length. */
	BUG_ON(strlen(genif_name) >= GENIF_NAME_LENGTH);

	__ENTER_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);
	pGenif = NetworkManager.pGenifRoot;
	while (pGenif)
	{
		if (0 == strcmp(genif_name, pGenif->genif_name))
		{
			break;
		}
		pGenif = pGenif->pGenifNext;
	}
	/* Increase the refer counter. */
	if (pGenif)
	{
		__ATOMIC_INCREASE(&pGenif->if_count);
	}
	__LEAVE_CRITICAL_SECTION_SMP(NetworkManager.spin_lock, ulFlags);

	return pGenif;
}

 /* Local helper to add an ipv4 address to genif. */
static int __AddGenifAddress_ipv4(__GENERIC_NETIF* pGenif,
	__COMMON_NETWORK_ADDRESS* comm_addr,
	int addr_num,
	BOOL bSecondary)
{
	int ret_val = ERR_ARG;
	__NETWORK_PROTOCOL* pProtocol = NULL;
	LPVOID pIfState = NULL;

	/* Validate the input parameters. */
	if (bSecondary)
	{
		UNIMPLEMENTED_ROUTINE_CALLED;
		goto __TERMINAL;
	}
	if (addr_num != 3)
	{
		goto __TERMINAL;
	}
	for (int i = 0; i < 3; i++)
	{
		if (comm_addr[i].AddressType != NETWORK_ADDRESS_TYPE_IPV4)
		{
			goto __TERMINAL;
		}
	}

	/* Locate the ipv4 protocol bind to this genif. */
	for (int i = 0; i < GENIF_MAX_PROTOCOL_BINDING; i++)
	{
		pProtocol = pGenif->proto_binding[i].pProtocol;
		if (NULL == pProtocol)
		{
			continue;
		}
		if (pProtocol->ucProtocolType == NETWORK_PROTOCOL_TYPE_IPV4)
		{
			pIfState = pGenif->proto_binding[i].pIfState;
			BUG_ON(NULL == pIfState);
			break;
		}
	}
	if (!pIfState)
	{
		/* No ipv4 protocol bind to the genif. */
		ret_val = ERR_BIND;
		goto __TERMINAL;
	}
	/* 
	 * Tell the ipv4 protocol that a new address is
	 * configured to this genif. 
	 */
	if (!pProtocol->AddGenifAddress(pGenif, pIfState,
		comm_addr, addr_num, bSecondary))
	{
		ret_val = ERR_UNKNOWN;
		goto __TERMINAL;
	}

	/* Set genif's ipv4 address. */
	pGenif->ip_addr[0].addr = comm_addr[0].Address.ipv4_addr;
	pGenif->ip_mask[0].addr = comm_addr[1].Address.ipv4_addr;
	pGenif->ip_gw[0].addr = comm_addr[2].Address.ipv4_addr;

	/* Set return value as OK. */
	ret_val = ERR_OK;

__TERMINAL:
	return ret_val;
}

/* Local helper to add an ipv6 address to genif. */
static int __AddGenifAddress_ipv6(__GENERIC_NETIF* pGenif,
	__COMMON_NETWORK_ADDRESS* comm_addr,
	int addr_num,
	BOOL bSecondary)
{
	return ERR_UNKNOWN;
}

/* Local helper to add an hpx address to genif. */
static int __AddGenifAddress_hpx(__GENERIC_NETIF* pGenif,
	__COMMON_NETWORK_ADDRESS* comm_addr,
	int addr_num,
	BOOL bSecondary)
{
	return ERR_UNKNOWN;
}

/* 
 * Local helper to notify child genif that 
 * the genif's address changed. 
 */
static BOOL __NotifyAddressChange(__GENERIC_NETIF* pGenif)
{
	BOOL bResult = FALSE;

	__GENERIC_NETIF* pChild = pGenif->pGenifChild;
	while (pChild)
	{
		if (pChild->genif_ioctrl)
		{
			/* Invoke the ioctrl routine. */
			pChild->genif_ioctrl(pChild, GENIF_OPERATION_ADDRESS_CHANGED,
				NULL, 0, NULL, 0);
			bResult = TRUE;
		}
		pChild = pChild->pGenifSibling;
	}
	return bResult;
}

/* Configure address on the genif. */
static int __AddGenifAddress(unsigned long genif_index, 
	unsigned long protocol,
	__COMMON_NETWORK_ADDRESS* comm_addr,
	int addr_num,
	BOOL bSecondary)
{
	__GENERIC_NETIF* pGenif = NULL;
	int ret_val = ERR_ARG;

	BUG_ON((NULL == comm_addr));
	/* Obtain the generic netif. */
	pGenif = __GetGenifByIndex(genif_index);
	if (NULL == pGenif)
	{
		goto __TERMINAL;
	}

	/* Dispatch to different handler by protocol type. */
	if (protocol == NETWORK_PROTOCOL_TYPE_IPV4)
	{
		if (addr_num != 3)
		{
			/* addr,mask,gw must be specified. */
			goto __TERMINAL;
		}
		ret_val = __AddGenifAddress_ipv4(pGenif,
			comm_addr,
			addr_num,
			bSecondary);
		/* Tell child that addr changed. */
		__NotifyAddressChange(pGenif);
		goto __TERMINAL;
	}
	if (protocol == NETWORK_PROTOCOL_TYPE_IPV6)
	{
		ret_val = __AddGenifAddress_ipv6(pGenif,
			comm_addr,
			addr_num,
			bSecondary);
		/* Tell child that addr changed. */
		__NotifyAddressChange(pGenif);
		goto __TERMINAL;
	}
	if (protocol == NETWORK_PROTOCOL_TYPE_HPX)
	{
		ret_val = __AddGenifAddress_hpx(pGenif,
			comm_addr,
			addr_num,
			bSecondary);
		/* Tell child that addr changed. */
		__NotifyAddressChange(pGenif);
		goto __TERMINAL;
	}

__TERMINAL:
	/* genif should be released. */
	if (pGenif) {
		__ReleaseGenif(pGenif);
	}
	return ret_val;
}

/* 
 * Local helper to show out statistics 
 * info of a genif. 
 * Invoked by ShowOneGenif routine.
 */
static void ShowGenifStat(__GENERIC_NETIF* pGenif)
{
	unsigned long long rx_bytes, tx_bytes;

	LockedGet64(&rx_bytes, &pGenif->stat.rx_bytes);
	LockedGet64(&tx_bytes, &pGenif->stat.tx_bytes);

	/* Show statistics counter of the genif. */
	_hx_printf("  rx/tx/rx_bytes/tx_bytes: %u/%u/%llu/%llu\r\n",
		pGenif->stat.rx_pkt,
		pGenif->stat.tx_pkt,
		rx_bytes,
		tx_bytes);
	_hx_printf("  rx_m/tx_m/rx_b/tx_b: %u/%u/%u/%u\r\n",
		pGenif->stat.rx_mcast,
		pGenif->stat.tx_mcast,
		pGenif->stat.rx_bcast,
		pGenif->stat.tx_bcast);
	_hx_printf("  rx_err/tx_err/ref_count: %u/%u/%u\r\n",
		pGenif->stat.rx_err,
		pGenif->stat.tx_err,
		pGenif->if_count);
}

/* 
 * Print out one genif. The genif object is obtained 
 * by the caller before call this routine,so it can be
 * gaurantee that the genif is not released.
 * Another scenario is, the caller captures all genifs
 * in system by calling GetGenifInfo into a snapshot,then
 * call this routine to show out all genif snapshot one
 * by one.
 */
static void __ShowOneGenif(__GENERIC_NETIF* pGenif)
{
	char* link_status = NULL;
	char* duplex = NULL;
	char* speed = NULL;
	char* link_type = NULL;
	char* vti_type = 0;
	__GENERIC_NETIF* pGenifChild = NULL;

	/* Link status to string. */
	if (pGenif->link_status == up)
	{
		link_status = "UP";
	}
	else
	{
		link_status = "DOWN";
	}
	/* Duplex to string. */
	if (pGenif->link_duplex == full)
	{
		duplex = "FULL";
	}
	else
	{
		duplex = "HALF";
	}
	/* Speed to string. */
	switch (pGenif->link_speed)
	{
	case _10M:
		speed = "10Mbps";
		break;
	case _100M:
		speed = "100Mbps";
		break;
	case _1000M:
		speed = "1000Mbps";
		break;
	case _10G:
		speed = "10Gbps";
		break;
	case _40G:
		speed = "40Gbps";
		break;
	case _100G:
		speed = "100Gbps";
		break;
	default:
		speed = "UNKNOWN";
		break;
	}

	/* Show link type. */
	switch (pGenif->link_type)
	{
	case lt_unknown:
		link_type = "unknow";
		break;
	case lt_ethernet:
		link_type = "ethernet";
		break;
	case lt_vlanif:
		link_type = "vlanif";
		break;
	case lt_pppoe:
		link_type = "pppoe";
		break;
	case lt_pppos:
		link_type = "pppos";
		break;
	case lt_tunnel:
		link_type = "tunnel";
		break;
	case lt_loopback:
		link_type = "loopback";
		break;
	case lt_shadow:
		link_type = "shadow";
		break;
	default:
		link_type = "INVALID";
		break;
	}

	/* Set VTI type accordingly. */
	if (pGenif->link_type == lt_tunnel)
	{
		switch (pGenif->vti_type)
		{
		case vti_ipsec:
			vti_type = "ipsec";
			break;
		case vti_gre:
			vti_type = "gre";
			break;
		case vti_l2tp:
			vti_type = "l2tp";
			break;
		case vti_ht2:
			vti_type = "ht2";
			break;
		default:
			vti_type = "unknown";
			break;
		}
	}

	/* Show out general information. */
	_hx_printf("  --------------------------\r\n");
	_hx_printf("  genif name: %s, mtu: %d\r\n", 
		pGenif->genif_name, pGenif->genif_mtu);
	if (pGenif->pGenifParent)
	{
		/* Show out parent. */
		_hx_printf("  genif parent: %s\r\n", pGenif->pGenifParent->genif_name);
	}

	/* Show link level status. */
	_hx_printf("  link status: %s, link type: %s\r\n", link_status, link_type);
	if (pGenif->link_type == lt_tunnel)
	{
		_hx_printf("  tunnel protocol: %s\r\n", vti_type);
	}
	_hx_printf("  link duplex/speed: %s/%s\r\n", duplex, speed);
	_hx_printf("  genif flags: 0x%X\r\n", pGenif->genif_flags);

	/* Show out hard address. */
	_hx_printf("  hard addr: [%.2X-%.2X-%.2X-%.2X-%.2X-%.2X]\r\n",
		(unsigned char)pGenif->genif_ha[0],
		(unsigned char)pGenif->genif_ha[1],
		(unsigned char)pGenif->genif_ha[2],
		(unsigned char)pGenif->genif_ha[3],
		(unsigned char)pGenif->genif_ha[4],
		(unsigned char)pGenif->genif_ha[5]);

	/* Show out network address. */
#if defined(__CFG_NET_IPv4)
	/* Show IPv4 address. */
	_hx_printf("  ip addr/mask: %s/", inet_ntoa(pGenif->ip_addr[0]));
	_hx_printf("%s\r\n", inet_ntoa(pGenif->ip_mask[0]));
	_hx_printf("  gateway: %s\r\n", inet_ntoa(pGenif->ip_gw[0]));
	
	/* Show source and destination if it's a tunnel. */
	if (pGenif->link_type == lt_tunnel)
	{
		_hx_printf("  tunnel source: %s, ", inet_ntoa(pGenif->vti_source));
		_hx_printf("destination: %s\r\n", inet_ntoa(pGenif->vti_destination));
	}
#endif

	/* Show genif's statistics info. */
	ShowGenifStat(pGenif);

	/* Show all child genif of this one. */
	pGenifChild = pGenif->pGenifChild;
	if (pGenifChild)
	{
		_hx_printf("  Child interface list:\r\n");
	}
	while (pGenifChild)
	{
		_hx_printf("    %s\r\n", pGenifChild->genif_name);
		pGenifChild = pGenifChild->pGenifSibling;
	}

	/* Invoke driver specific show out routine. */
	if (pGenif->specific_show)
	{
		pGenif->specific_show(pGenif);
	}
	return;
}

/* 
 * Show all genifs in system. 
 * It captures all genifs in system by invoking
 * GetGenifInfo routine,then show out one by one.
 */
static unsigned long __ShowAllGenif()
{
	__GENERIC_NETIF* pGenif = NULL;
	unsigned long buff_req = sizeof(__GENERIC_NETIF);
	char if_status[32];
	int ret_val = -1;

	/* Allocate genif snapshot memory pool. */
	pGenif = (__GENERIC_NETIF*)_hx_malloc(buff_req);
	if (NULL == pGenif)
	{
		_hx_printf("out of memory.\r\n");
		goto __TERMINAL;
	}
	/* Try to capture all genifs in system. */
	while (TRUE)
	{
		ret_val = NetworkManager.GetGenifInfo(pGenif, &buff_req);
		if (-1 == ret_val)
		{
			/* No genif in system at all. */
			ret_val = 0;
			goto __TERMINAL;
		}
		if (0 == ret_val)
		{
			/* Memory is not enough,realloc and try again. */
			_hx_free(pGenif);
			BUG_ON(0 == buff_req);
			pGenif = (__GENERIC_NETIF*)_hx_malloc(buff_req);
			if (NULL == pGenif)
			{
				_hx_printf("[%s]out of memory.\r\n", __func__);
				goto __TERMINAL;
			}
			continue;
		}
		/* Get genif info success. */
		break;
	}
	/* Show all genifs' brief info one by one. */
	_hx_printf("        genif_name    genif_index    parent_index    link_status\r\n");
	_hx_printf("  ----------------    -----------    ------------    ----------\r\n");
	for(int i = 0; i < ret_val; i++)
	{
		if (up == pGenif[i].link_status)
		{
			strcpy(if_status, "up");
		}
		else {
			strcpy(if_status, "down");
		}

		_hx_printf("  %16s    %11d    %11d    %8s\r\n",
			pGenif[i].genif_name,
			pGenif[i].if_index,
			pGenif[i].pGenifParent ? pGenif[i].pGenifParent->if_index : -1,
			if_status);
	}
__TERMINAL:
	/* Release pGenif first. */
	if (pGenif)
	{
		_hx_free(pGenif);
		pGenif = NULL;
	}
	return ret_val;
}

/* Show out one or all genif in system. */
static int __ShowGenif(int nGenifIndex)
{
	int nShowed = 0;
	__GENERIC_NETIF* pGenif = NULL;

	if (-1 == nGenifIndex)
	{
		/* Show out all genifs in system. */
		nShowed = __ShowAllGenif();
	}
	else
	{
		/* Show out one generic netif. */
		pGenif = __GetGenifByIndex((unsigned long)nGenifIndex);
		if (NULL == pGenif)
		{
			_hx_printf("No genif[index = %d] found.\r\n", nGenifIndex);
		}
		else
		{
			__ShowOneGenif(pGenif);
			__ReleaseGenif(pGenif);
			nShowed = 1;
		}
	}

	return nShowed;
}

/* 
 * Local helper to notify all protocols bound to 
 * one genif that the link's status has change.
 */
static void __NotifyLinkStatusChange(__GENERIC_NETIF* pGenif, BOOL link_down)
{
	__NETWORK_PROTOCOL* pProtocol = NULL;
	int i = 0;

	for (i = 0; i < GENIF_MAX_PROTOCOL_BINDING; i++)
	{
		pProtocol = pGenif->proto_binding[i].pProtocol;
		if (pProtocol)
		{
			pProtocol->LinkStatusChange(
				pGenif->proto_binding[i].pIfState,
				link_down);
		}
	}

	/* 
	 * Load or unload all child genif(s) of current one,
	 * if the current genif is physical interface. 
	 */
	if ((pGenif->link_type == GENIF_LINKTYPE_ETHERNET) ||
		(pGenif->link_type == GENIF_LINKTYPE_VLANIF))
	{
		/* Genif is ethernet, notify ethernet manager. */
		EthernetManager.OnLinkStatusChange(pGenif, link_down);
	}
}

/* 
 * Handle link status change event of an genif. 
 * NOTE:
 *   This routine is called in interrupt context in
 *   most case, so the further call of this routine
 *   MOST NOT blocked.
 *   A BUG is lead by this issue and cost me about 2
 *   hours to trouble shotting.
 */
static VOID __LinkStatusChange(__GENERIC_NETIF* pGenif,
	enum __LINK_STATUS link_status,
	enum __DUPLEX duplex,
	enum __ETHERNET_SPEED speed)
{
	if (NULL == pGenif)
	{
		goto __TERMINAL;
	}
	if (down == link_status)
	{
		if (down == pGenif->link_status)
		{
			/* Interface already down. */
			goto __TERMINAL;
		}
		pGenif->link_status = down;
		/* 
		 * Notify the protocols bound to this genif,so
		 * the protocol may do some actions,such as stopping
		 * forward on this interface.
		 */
		__NotifyLinkStatusChange(pGenif, TRUE);
		
		/* Notify routing manager of this state. */
		RoutingManager.GenifStateChange(pGenif->genif_name, 
			GENIF_STATE_LINKSTATUSDOWN);
		goto __TERMINAL;
	}
	if (up == link_status)
	{
		if (pGenif->link_status == up)
		{
			/* Status already is up. */
			goto __TERMINAL;
		}
		pGenif->link_status = up;
		pGenif->link_duplex = duplex;
		pGenif->link_speed = speed;
		/* Notify all protocols bound to this genif. */
		__NotifyLinkStatusChange(pGenif, FALSE);
		RoutingManager.GenifStateChange(pGenif->genif_name,
			GENIF_STATE_LINKSTATUSUP);
		goto __TERMINAL;
	}

__TERMINAL:
	return;
}

/*
 * Set or change the configuration of genif.
 *   config_type: Specifies what type configuration to set;
 *   config_value: The associated value to this type of 
 *                 configuration;
 *   extra: If the parameters associated with the config type
 *          can not convey on config_value, use this extension
 *          to hold.
 */
static BOOL __SetGenifConfig(unsigned long genif_index,
	unsigned long config_type,
	unsigned long config_value,
	void* extra)
{
	BOOL bResult = FALSE;
	__GENERIC_NETIF* pGenif = NULL;
	__NETWORK_PROTOCOL* pProto = NULL;
	void* pIfState = NULL;
	int bind_idx = 0;

	pGenif = NetworkManager.GetGenifByIndex(genif_index);
	if (NULL == pGenif)
	{
		goto __TERMINAL;
	}

	/* Process according configure type. */
	switch (config_type)
	{
	case GENIF_CONFIG_DHCP:
		for (bind_idx = 0; bind_idx < GENIF_MAX_PROTOCOL_BINDING; bind_idx++)
		{
			pProto = pGenif->proto_binding[bind_idx].pProtocol;
			if (NULL == pProto)
			{
				continue;
			}
			pIfState = pGenif->proto_binding[bind_idx].pIfState;

			if (config_value == 0)
			{
				/* Enable DHCP on genif. */
				pProto->StartDHCP(pIfState);
			}
			if (config_value == 1)
			{
				/* Disable DHCP on genif. */
				pProto->StopDHCP(pIfState);
			}
			if (config_value == 2)
			{
				/* Release dhcp configuration on genif. */
				pProto->ReleaseDHCP(pIfState);
			}
		}
		bResult = TRUE;
		break;
	case GENIF_CONFIG_MTU:
		if (config_value > 0)
		{
			pGenif->genif_mtu = (uint16_t)config_value;
			bResult = TRUE;
		}
		break;
	default:
		__LOG("[%s]unknown genif config type[%d]\r\n",
			__func__, config_type);
		break;
	}

__TERMINAL:
	/* Release the genif object. */
	if (pGenif)
	{
		NetworkManager.ReleaseGenif(pGenif);
	}
	return bResult;
}

/* Network manager object. */
__NETWORK_MANAGER NetworkManager = {
	NetMgrInitialize,       //Initialize.
#if defined(__CFG_SYS_SMP)
	SPIN_LOCK_INIT_VALUE,   //spin_lock.
#endif
	NULL,                   //pGenifRoot.
	NULL,                   //pGenifLast.
	0,                      //genif_num.
	0,                      //genif_index.
	__CreateGenif,          //CreateGenif.
	__ReleaseGenif,         //ReleaseGenif.
	__GetGenif,             //GetGenif.
	__GetGenifByIndex,      //GetGenifByIndex.
	__GetGenifByName,       //GetGenifByName.
	__RegisterGenif,        //RegisterGenif.
	__GetGenifInfo,         //GetGenifInfo.
	__AddGenifAddress,      //AddGenifAddress.
	__ShowGenif,            //ShowGenif.
	__LinkStatusChange,     //LinkStatusChange.
	__SetGenifConfig,       //SetGenifConfig.
};
