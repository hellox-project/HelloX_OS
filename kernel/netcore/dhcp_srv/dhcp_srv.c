//***********************************************************************/
//    Author                    : Garry.Xin
//    Original Date             : Sep 02,2017
//    Module Name               : dhcp_srv.c
//    Module Funciton           : 
//                                A simple dhcp server's implementation from
//                                lwIP,ported to HelloX by Garry.Xin,and revised 
//                                according HelloX's network framework.
//
//    Last modified Author      : 
//    Last modified Date        : 
//    Last modified Content     : 
//                                
//    Lines number              :
//***********************************************************************/

/*
 * Brief of the implementation:
 * 1. dhcp service could be enabled on multiple interfaces on routers
 *    running HelloX;
 * 2. A dedicated IP range(or pool) is assigned to each instance running
 *    on router's interface,the default IP range is 192.168.X.2 ~ 192.168.X.254,
 *    where the X denotes 169 minus interface's index value;
 * 3. A data structure named __DHCP_INTERFACE is allocated for each dhcp
 *    enabled interface,all of these objects are linked together named if_list_head;
 * 4. Interface index, IP range, allocation list, receiving buffer, and other
 *    variables bound to one dhcp interface are storaged in dhcp interface object;
 * 5. One mutex object is used to protect dhcp interface list,since it's accessed
 *    by multiple threads;
 * 6. Each dhcp interface has it's udp socket,listening on the interface with local
 *    IP address and viable to receive dhcp discover/request;
 * 7. One dedicated thread named 'dhcpd' is created and used to monitor all sockets,
 *    select() routine is used to make it available for muitiple sockets at the
 *    same time;
 * 8. dhcpd thread would be waken up when a dhcp message is received,the handler
 *    will be invoked in this thread;
 * 9. All IP address asigned to client are recorded in allocation list of each
 *    dhcp interface object;
 * 10. DHCP allocations is denote the data structure of allocation information,
 *    such as the IP address, client's MAC address, leased time, and other related
 *    information;
 * 11. All dhcp allocations are saved into a file named dhcpd.cfg under c:\syscfg
 *    directory, and will be loaded into memory when dhcp server start, so
 *    the history allocation could be reserved;
 * 12. The allocations format in external file is described in file jsnfmt.txt,
 *    it's actually a json file. You can change the allocation manually;
 * 13. cJSON is used to access the external database file;
 *
 * Upgraded in 2026/11/29 under assistance of AI:
 * 1. DHCP service on interface is enabled when the interface is UP(link up), same
 *    as interface's child loading process;
 * 2. Configuration is loaded from external config file(syscfg\network.cfg);
 *
 */

#include <stdio.h>
#include <stdint.h>
#include <KAPI.H>
#include <cJSON/cJSON.h>
#include <lwip/sockets.h>

#include "hx_inet.h"
#include "hx_eth.h"
#include "proto.h"
#include "dhcp_srv.h"
#include "netglob.h"   /* Obtain DNS server. */
#include "precfg.h"

/* Handle of dhcp server main thread. */
static __KERNEL_THREAD_OBJECT* pDhcpThread = NULL;
/* DHCP server enabled interface list. */
static __DHCP_INTERFACE* if_list_head = NULL;
/* Mutex to protect the if list. */
static HANDLE if_mtx = NULL;
/* Index of dhcp server enabled interface. */
static uint8_t if_index = 0;
/* Handle of json object that hold all allocations. */
static cJSON* alloc_db = NULL;
/* External file of saving allocations. */
static HANDLE db_file = NULL;

/* Append a 4 byte IP address option. */
static uint8_t* __dhcp_append_ip(uint8_t* p, uint8_t code, ip_addr_t* ip)
{
	*p++ = code;
	*p++ = 4;
	memcpy(p, &ip->addr, 4);
	return p + 4;
}

/* Append a 4 byte integer option, big endian. */
static uint8_t* __dhcp_append_dword(uint8_t* p, uint8_t code, uint32_t value)
{
	*p++ = code;
	*p++ = 4;
	*p++ = (value >> 24) & 0xFF;
	*p++ = (value >> 16) & 0xFF;
	*p++ = (value >> 8) & 0xFF;
	*p++ = value & 0xFF;
	return p;
}

/* Append a string option. */
static uint8_t* __dhcp_append_string(uint8_t* p, uint8_t code, const char* str)
{
	int len = strlen(str);

	if (len > 255)
	{
		len = 255;
	}
	*p++ = code;
	*p++ = (uint8_t)len;
	memcpy(p, str, len);
	return p + len;
}

/* Append DNS server option. */
static uint8_t* __dhcp_append_dns(uint8_t* p, __DHCP_INTERFACE* pInt)
{
	__SYSTEM_NETWORK_INFO NetInfo;
	ip_addr_t dns[2];
	int dns_num = 0;
	int i = 0;

	/* Configured DNS has higher priority. */
	if (pInt->dns1.addr)
	{
		dns[dns_num++].addr = pInt->dns1.addr;
	}
	if (pInt->dns2.addr)
	{
		dns[dns_num++].addr = pInt->dns2.addr;
	}

	/* Use system DNS if not configured. */
	if ((0 == dns_num) && pInt->dns_from_system)
	{
		memset(&NetInfo, 0, sizeof(__SYSTEM_NETWORK_INFO));
		NetInfo.version = 1;
		NetworkGlobal.GetNetworkInfo(&NetInfo);
		if (NetInfo.v4dns_p)
		{
			dns[dns_num++].addr = NetInfo.v4dns_p;
		}
		if (NetInfo.v4dns_s && (dns_num < 2))
		{
			dns[dns_num++].addr = NetInfo.v4dns_s;
		}
	}

	/* Keep old fallback behavior. */
	if (0 == dns_num)
	{
		dns[dns_num++].addr = inet_addr("208.67.222.222");
	}

	*p++ = DHCP_OPTION_DNS_SERVER;
	*p++ = (uint8_t)(dns_num * 4);
	for (i = 0; i < dns_num; i++)
	{
		memcpy(p, &dns[i].addr, 4);
		p += 4;
	}
	return p;
}

/*
 * Add one interface to DHCP server enabled list.
 * Server will listen on this interface after added.
 */
static BOOL AddOneInterface(const char* name, const __DHCP_SERVER_CONFIG* pCfg);

/* Load one dhcp allocation from storage object. */
static BOOL __load_alloc_entry(cJSON* alloc_entry,
	__DHCP_ALLOCATION* pAlloc)
{
	cJSON* child_item = NULL;
	char* value = NULL;
	BOOL bResult = FALSE;
	unsigned int mac_addr[6];

	/* Load ip addr. */
	child_item = cJSON_GetObjectItem(alloc_entry, "ip_addr");
	if (NULL == child_item)
	{
		goto __TERMINAL;
	}
	value = cJSON_GetStringValue(child_item);
	if (NULL == value)
	{
		goto __TERMINAL;
	}
	inet_aton(value, &pAlloc->ipaddr);

	/* Load mac-address. */
	child_item = cJSON_GetObjectItem(alloc_entry, "mac_addr");
	if (NULL == child_item)
	{
		goto __TERMINAL;
	}
	value = cJSON_GetStringValue(child_item);
	if (NULL == value)
	{
		goto __TERMINAL;
	}
	sscanf(value, "%02x-%02x-%02x-%02x-%02x-%02x",
		&mac_addr[0], &mac_addr[1], &mac_addr[2],
		&mac_addr[3], &mac_addr[4], &mac_addr[5]);
	pAlloc->hwaddr[0] = (unsigned char)mac_addr[0];
	pAlloc->hwaddr[1] = (unsigned char)mac_addr[1];
	pAlloc->hwaddr[2] = (unsigned char)mac_addr[2];
	pAlloc->hwaddr[3] = (unsigned char)mac_addr[3];
	pAlloc->hwaddr[4] = (unsigned char)mac_addr[4];
	pAlloc->hwaddr[5] = (unsigned char)mac_addr[5];

	/* Load leased time. */
	child_item = cJSON_GetObjectItem(alloc_entry, "lease_t");
	if (NULL == child_item)
	{
		goto __TERMINAL;
	}
	value = cJSON_GetStringValue(child_item);
	if (NULL == value)
	{
		goto __TERMINAL;
	}
	pAlloc->lease_t = atoi(value);

	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/*
 * Local helper routine, load saved dhcp
 * allocations from external database.
 */
static void __load_saved_alloc(const char* netif_name, __DHCP_INTERFACE* dhcp_if)
{
	cJSON* alloc_table = NULL;
	int array_sz = 0;
	cJSON* alloc_entry = NULL;
	__DHCP_ALLOCATION* pAlloc = NULL;

	if ((NULL == alloc_db) || (NULL == db_file))
	{
		goto __TERMINAL;
	}
	/* Retrieve the allocation table of the genif. */
	alloc_table = cJSON_GetObjectItem(alloc_db, netif_name);
	if (NULL == alloc_table)
	{
		/* No alloc table yet, create one. */
		alloc_table = cJSON_CreateArray();
		if (NULL == alloc_table)
		{
			goto __TERMINAL;
		}
		cJSON_AddItemToObject(alloc_db, netif_name, alloc_table);
		goto __TERMINAL;
	}

	/* Load allocations from array. */
	array_sz = cJSON_GetArraySize(alloc_table);
	if (0 == array_sz)
	{
		/* No entry in array. */
		goto __TERMINAL;
	}
	for (int i = 0; i < array_sz; i++)
	{
		alloc_entry = cJSON_GetArrayItem(alloc_table, i);
		if (NULL == alloc_entry)
		{
			/* Exception case, just give up. */
			goto __TERMINAL;
		}
		/* Create allocation to hold. */
		pAlloc = (__DHCP_ALLOCATION*)_hx_malloc(sizeof(__DHCP_ALLOCATION));
		if (NULL == pAlloc)
		{
			goto __TERMINAL;
		}
		/*
		 * Now fetch the ip/mac/lt from item,
		 * and insert into allocation list of the genif.
		 */
		if (!__load_alloc_entry(alloc_entry, pAlloc))
		{
			goto __TERMINAL;
		}
		pAlloc->pNext = dhcp_if->alloc_head.pNext;
		pAlloc->pPrev = &dhcp_if->alloc_head;
		dhcp_if->alloc_head.pNext->pPrev = pAlloc;
		dhcp_if->alloc_head.pNext = pAlloc;
		/* Reset the pointer since it's used. */
		pAlloc = NULL; 
	}

__TERMINAL:
	if (pAlloc)
	{
		_hx_free(pAlloc);
	}
	return;
}

/* Save allocation to external database. */
static void __save_alloc(__DHCP_INTERFACE* pInterface, __DHCP_ALLOCATION* pAlloc)
{
	cJSON* alloc_table = NULL;
	cJSON* alloc_entry = NULL;
	char* table_buff = NULL;
	char lease_str[32];
	unsigned long offset = 0;

	if ((NULL == alloc_db) || (NULL == db_file))
	{
		goto __TERMINAL;
	}
	/* Get allocation array. */
	alloc_table = cJSON_GetObjectItem(alloc_db, pInterface->if_name);
	if (NULL == alloc_table)
	{
		goto __TERMINAL;
	}
	alloc_entry = cJSON_CreateObject();
	if (NULL == alloc_entry)
	{
		goto __TERMINAL;
	}
	cJSON_AddStringToObject(alloc_entry, "ip_addr", 
		inet_ntoa(pAlloc->ipaddr));
	cJSON_AddStringToObject(alloc_entry, "mac_addr", 
		ethmac_ntoa(pAlloc->hwaddr));
	cJSON_AddStringToObject(alloc_entry, "lease_t", 
		itoa(pAlloc->lease_t, lease_str, 10));
	cJSON_AddItemToArray(alloc_table, alloc_entry);

	/* Save to external file. */
	table_buff = cJSON_Print(alloc_db);
	if (table_buff)
	{
		SetFilePointer(db_file, &offset, NULL, FILE_FROM_BEGIN);
		WriteFile(db_file, strlen(table_buff), table_buff, NULL);
	}

__TERMINAL:
	if (table_buff)
	{
		cJSON_free(table_buff);
	}
	return;
}

/* Check if an IP address is used. */
static BOOL IpAddrIsUsed(__DHCP_INTERFACE* pInt, struct ip_addr* pAddr)
{
	__DHCP_ALLOCATION* pAlloc = NULL;
	BOOL bResult = FALSE;

	BUG_ON(NULL == pInt);
	BUG_ON(NULL == pAddr);

	pAlloc = pInt->alloc_head.pNext;
	while (pAlloc != &pInt->alloc_head)
	{
		if (pAlloc->ipaddr.addr == pAddr->addr)
		{
			bResult = TRUE;
			break;
		}
		pAlloc = pAlloc->pNext;
	}
	return bResult;
}

/* 
 * Allocate a new IP address from the local pool 
 * of a given dhcp enabled interface. 
 */
static BOOL GetValidIpAddr(__DHCP_INTERFACE* pInt, struct ip_addr* pAddr)
{
	uint32_t start = 0;
	uint32_t end = 0;
	uint32_t host = 0;
	struct ip_addr addr;

	BUG_ON(NULL == pInt);
	BUG_ON(NULL == pAddr);

	start = _hx_ntohl(pInt->pool_start.addr);
	end = _hx_ntohl(pInt->pool_end.addr);
	if (end < start)
	{
		return FALSE;
	}

	for (host = start; host <= end; host++)
	{
		addr.addr = _hx_htonl(host);
		if (!IpAddrIsUsed(pInt, &addr))
		{
			pAddr->addr = addr.addr;
			return TRUE;
		}
		/* Avoid overflow. */
		if (0xFFFFFFFF == host)
		{
			break;
		}
	}
	return FALSE;
}

/* Assign the specified IP addr to the host identified by MAC addr. */
static BOOL AssignIpAddrTo(__DHCP_INTERFACE* pInt, 
	struct ip_addr* pAddr, uint8_t* pMac)
{
	__DHCP_ALLOCATION* pAlloc = NULL;
	BOOL bResult = FALSE;

	BUG_ON(NULL == pInt);
	BUG_ON(NULL == pAddr);
	BUG_ON(NULL == pMac);

	/* Validate if the IP addr is available. */
	if (IpAddrIsUsed(pInt, pAddr))
	{
		goto __TERMINAL;
	}
	/* Create a new allocation. */
	pAlloc = _hx_malloc(sizeof(__DHCP_ALLOCATION));
	if (NULL == pAlloc)
	{
		goto __TERMINAL;
	}
	pAlloc->ipaddr.addr = pAddr->addr;
	memcpy(pAlloc->hwaddr, pMac, sizeof(pAlloc->hwaddr));
	pAlloc->lease_t = pInt->lease_time;
	/* Save to dhcp interface's allocation list. */
	pAlloc->pNext = pInt->alloc_head.pNext;
	pAlloc->pPrev = &pInt->alloc_head;
	pInt->alloc_head.pNext->pPrev = pAlloc;
	pInt->alloc_head.pNext = pAlloc;

	/* Save the new allocation into external database. */
	__save_alloc(pInt, pAlloc);

	/* OK. */
	bResult = TRUE;

__TERMINAL:
	if (!bResult)
	{
		if (pAlloc)
		{
			_hx_free(pAlloc);
		}
	}
	return bResult;
}

/* 
 * Return the assigned IP address for the give host,if already
 * assigned.This routine is mainly called in process of DISCOVER
 * message.
 */
static BOOL GetAssignedIpAddr(
	__DHCP_INTERFACE* pInt,
	uint8_t* pMac, struct ip_addr* pAddr)
{
	__DHCP_ALLOCATION* pAlloc = NULL;
	
	BUG_ON(NULL == pInt);
	BUG_ON(NULL == pMac);
	BUG_ON(NULL == pAddr);

	pAlloc = pInt->alloc_head.pNext;
	while (pAlloc != &pInt->alloc_head)
	{
		if (Eth_MAC_Match(pMac, pAlloc->hwaddr))
		{
			pAddr->addr = pAlloc->ipaddr.addr;
			return TRUE;
		}
		pAlloc = pAlloc->pNext;
	}
	return FALSE;
}

/* Release a allocated IP address. */
static BOOL ReleaseIpAddr(__DHCP_INTERFACE* pInt, uint8_t* pMac)
{
	__DHCP_ALLOCATION* pAlloc = NULL;

	BUG_ON(NULL == pInt);
	BUG_ON(NULL == pMac);

	pAlloc = pInt->alloc_head.pNext;
	while (pAlloc != &pInt->alloc_head)
	{
		if (Eth_MAC_Match(pMac,pAlloc->hwaddr))
		{
			pAlloc->pNext->pPrev = pAlloc->pPrev;
			pAlloc->pPrev->pNext = pAlloc->pNext;
			/* Release the allocation object. */
			DEBUG_PRINTF("Release IP[%s] from host[%s].\r\n",
				inet_ntoa(pAlloc->ipaddr), ethmac_ntoa(pMac));
			_hx_free(pAlloc);
			return TRUE;
		}
		pAlloc = pAlloc->pNext;
	}
	/* Can not find the specified IP address. */
	return FALSE;
}

/* Check if a given IP address already assigned to the specified host. */
static BOOL CheckOwner(__DHCP_INTERFACE* pInt, 
	struct ip_addr* pAddr, uint8_t* pMac)
{
	__DHCP_ALLOCATION* pAlloc = NULL;

	BUG_ON(NULL == pInt);
	BUG_ON(NULL == pAddr);
	BUG_ON(NULL == pMac);

	pAlloc = pInt->alloc_head.pNext;
	while (pAlloc != &pInt->alloc_head)
	{
		if (Eth_MAC_Match(pMac, pAlloc->hwaddr)) /* MAC address matched. */
		{
			if (pAddr->addr == pAlloc->ipaddr.addr) /* IP address also matched. */
			{
				DEBUG_PRINTF("Check owner success.\r\n");
				return TRUE;
			}
		}
		pAlloc = pAlloc->pNext;
	}
	return FALSE;
}

/* Show all allocations in system. */
void ShowDhcpAlloc()
{
	__DHCP_ALLOCATION* pAlloc = NULL;
	__DHCP_INTERFACE* pDhcpInt = NULL;

	if (NULL == pDhcpThread)
	{
		_hx_printf("service not started.\r\n");
		return;
	}

	_hx_printf("  DHCP allocations:\r\n");
	pDhcpInt = if_list_head;
	WaitForThisObject(if_mtx);
	while (pDhcpInt)
	{
		pAlloc = pDhcpInt->alloc_head.pNext;
		while (pAlloc != &pDhcpInt->alloc_head)
		{
			_hx_printf("  genif[%d](%s): MAC[%s] - IP[%s] - lt[%d]\r\n",
				pDhcpInt->genif_index,
				pDhcpInt->if_name,
				ethmac_ntoa(pAlloc->hwaddr),
				inet_ntoa(pAlloc->ipaddr.addr),
				pAlloc->lease_t);
			pAlloc = pAlloc->pNext;
		}
		pDhcpInt = pDhcpInt->pNext;
	}
	ReleaseMutex(if_mtx);
}

/* Send dhcp response to client. */
static int _low_level_dhcp_send(
	__DHCP_INTERFACE* pInt,
	/* Destination addr of client if specified. */
	struct sockaddr_in* pclient_addr,
	const void *buffer,
	size_t size)
{
	struct sockaddr_in addr_to;
	int ret = -1;

	/* Parameters checking. */
	BUG_ON((NULL == pInt) || (NULL == buffer) || (0 == size));

	/* Send the reply through socket. */
	addr_to.sin_family = AF_INET;
	addr_to.sin_addr.s_addr = inet_addr("255.255.255.255"); /* broadcast. */
	addr_to.sin_len = sizeof(struct sockaddr_in);
	addr_to.sin_port = htons(DHCP_PORT_CLIENT);
	memset(&addr_to.sin_zero[0], 0, sizeof(addr_to.sin_zero));
	ret = lwip_sendto(pInt->sock,
		buffer,
		size,
		0,
		(const struct sockaddr*)&addr_to,
		sizeof(addr_to));
	if (-1 == ret)
	{
		_hx_printf("sendto failed with err[%d]\r\n", ret);
	}
	return ret;
}

/* Show out different message type. */
static void ShowDhcpMessage(uint8_t msg_type)
{
	switch (msg_type)
	{
	case 1:
	case 2:
	case 3:
		__LOG("Message type[%d] should be processed but not.\r\n", msg_type);
		break;
	case 4:
		__LOG("Decline message.\r\n");
		break;
	case 5:
	default:
		__LOG("Unknow message[%d].\r\n", msg_type);
		break;
	}
}

/* Processes DHCP messages. */
static int dhcp_msg_handler(
	/* Interface where the DHCP msg received. */
	__DHCP_INTERFACE* pInt,
	struct dhcp_msg *msg,
	struct sockaddr_in client_addr)
{
	uint8_t *dhcp_opt;
	uint8_t option;
	uint8_t length;
	uint8_t* pMac = NULL;
	uint8_t message_type = 0;
	uint8_t finished = 0;
	uint32_t request_ip = 0;
	struct ip_addr addr;
	int result = 0;

	/* Validate parameters. */
	BUG_ON((NULL == pInt) || (NULL == msg));

	dhcp_opt = (uint8_t *)msg + DHCP_OPTIONS_OFS;
	while (finished == 0)
	{
		option = *dhcp_opt;
		length = *(dhcp_opt + 1);

		switch (option)
		{
		case DHCP_OPTION_REQUESTED_IP:
			request_ip = *(dhcp_opt + 2) << 24 | *(dhcp_opt + 3) << 16
				| *(dhcp_opt + 4) << 8 | *(dhcp_opt + 5);
			break;

		case DHCP_OPTION_END:
			finished = 1;
			break;

		case DHCP_OPTION_MESSAGE_TYPE:
			message_type = *(dhcp_opt + 2);
			break;

		default:
			break;
		} /* switch(option) */

		dhcp_opt += (2 + length);
	}

	/* reply. */
	dhcp_opt = (uint8_t *)msg + DHCP_OPTIONS_OFS;

	if ((request_ip) && (message_type != DHCP_DISCOVER))
	{
		/* 
		 * Check if the requested IP address already 
		 * owned by the requester. 
		 * Microsft client's discover message may
		 * with an IP address that it last used,we
		 * skip this scenario.
		 */
		pMac = &msg->chaddr[0];
		addr.addr = htonl(request_ip);
		if (!CheckOwner(pInt, &addr, pMac))
		{
			*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE;
			*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE_LEN;
			*dhcp_opt++ = DHCP_NAK;
			*dhcp_opt++ = DHCP_OPTION_END;

			addr.addr = ntohl(request_ip);
			DEBUG_PRINTF("requested IP[%s] invalid, reply DHCP_NAK\r\n", inet_ntoa(addr));
			if (pInt != NULL)
			{
				int send_byte = (dhcp_opt - (uint8_t *)msg);
				_low_level_dhcp_send(pInt,
					NULL,
					msg, send_byte);
				DEBUG_PRINTF("[%d] bytes sent.\r\n", send_byte);
			}
			result = 0;
			goto __TERMINAL;
		}
	}

	/* Build reply packet according message type. */
	if (message_type == DHCP_DISCOVER)
	{
		DEBUG_PRINTF("request message = DHCP_DISCOVER.\r\n");

		// DHCP_OPTION_MESSAGE_TYPE
		*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE;
		*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE_LEN;
		*dhcp_opt++ = DHCP_OFFER;

		// DHCP_OPTION_SERVER_ID
		dhcp_opt = __dhcp_append_ip(dhcp_opt,
			DHCP_OPTION_SERVER_ID, &pInt->if_addr);

		// DHCP_OPTION_LEASE_TIME
		dhcp_opt = __dhcp_append_dword(dhcp_opt,
			DHCP_OPTION_LEASE_TIME, pInt->lease_time);

		msg->op = DHCP_BOOTREPLY;
		if (!GetAssignedIpAddr(pInt, &msg->chaddr[0], &addr))
		{
			/*
			 * The first time of DISCOVER message of this host,
			 * just allocate a new IP address to it.
			 */
			if (!GetValidIpAddr(pInt, &addr))
			{
				_hx_printf("DHCP:no IP on if[%d].\r\n", pInt->if_index);
				result = 0;
				goto __TERMINAL;
			}
			AssignIpAddrTo(pInt, &addr, &msg->chaddr[0]);
			msg->yiaddr.addr = addr.addr;
			DEBUG_PRINTF("Assign IP addr[%s] to host[%s].\r\n",
				inet_ntoa(addr), ethmac_ntoa(&msg->chaddr[0]));
		}
		else 
		{
			/* 
			 * IP address already assigned to this host. 
			 * Windows implementations of dhcp client may send several 
			 * discover at first,so we may receive duplicated discover,
			 * just reply the assignd IP address to it.
			 */
			msg->yiaddr.addr = addr.addr;
		}

		/* Append DHCP option END flag. */
		*dhcp_opt++ = DHCP_OPTION_END;
		client_addr.sin_addr.s_addr = INADDR_BROADCAST;

		/* Send reply to client. */
		if (pInt != NULL)
		{
			int send_byte = (dhcp_opt - (uint8_t *)msg);
			_low_level_dhcp_send(pInt, 
				NULL, 
				msg, send_byte);
			DEBUG_PRINTF("[%d] bytes sent.\r\n", send_byte);
		}
	}
	else if (message_type == DHCP_REQUEST)
	{
		DEBUG_PRINTF("request message = DHCP_REQUEST.\r\n");
		msg->op = DHCP_BOOTREPLY;

		// DHCP_OPTION_MESSAGE_TYPE
		*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE;
		*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE_LEN;
		*dhcp_opt++ = DHCP_ACK;

		// DHCP_OPTION_SERVER_ID
		dhcp_opt = __dhcp_append_ip(dhcp_opt,
			DHCP_OPTION_SERVER_ID, &pInt->if_addr);

		// DHCP_OPTION_SUBNET_MASK
		dhcp_opt = __dhcp_append_ip(dhcp_opt,
			DHCP_OPTION_SUBNET_MASK, &pInt->if_mask);

		// DHCP_OPTION_ROUTER
		dhcp_opt = __dhcp_append_ip(dhcp_opt,
			DHCP_OPTION_ROUTER, &pInt->if_gw);

		// DHCP_OPTION_DNS_SERVER
		dhcp_opt = __dhcp_append_dns(dhcp_opt, pInt);

		// DHCP_OPTION_LEASE_TIME
		dhcp_opt = __dhcp_append_dword(dhcp_opt,
			DHCP_OPTION_LEASE_TIME, pInt->lease_time);

		// DHCP_OPTION_DOMAIN_NAME
		dhcp_opt = __dhcp_append_string(dhcp_opt,
			DHCP_OPTION_DOMAIN_NAME,
			(pInt->domain_name[0] ? pInt->domain_name : DEFAULT_DOMAIN_NAME));

		if (!GetAssignedIpAddr(pInt, &msg->chaddr[0], &addr))
		{
			/* Client may response to other dhcp server. */
			_hx_printf("No IP assigned to host[%s] but request received[if:%s].\r\n",
				ethmac_ntoa(&msg->chaddr[0]),
				pInt->if_name);
			*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE;
			*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE_LEN;
			*dhcp_opt++ = DHCP_NAK;
		}
		else
		{
			/* 
			 * Should check if the requested IP address is the 
			 * same one allocated to this host in discover phase.
			 * The request may send to other dhcp server by client
			 * and the IP address in request is not the same one
			 * yet allocated,so should release it in this case.
			 */
			msg->yiaddr.addr = addr.addr;
			/* Just update the lease time. */
			DEBUG_PRINTF("Ack req[%s] to host[%s].\r\n",
				inet_ntoa(addr), ethmac_ntoa(&msg->chaddr[0]));
		}

		/* Append DHCP option END flag. */
		*dhcp_opt++ = DHCP_OPTION_END;
		client_addr.sin_addr.s_addr = INADDR_BROADCAST;

		/* Send reply to client. */
		if (pInt != NULL)
		{
			int send_byte = (dhcp_opt - (uint8_t *)msg);
			_low_level_dhcp_send(pInt, 
				NULL, 
				msg, send_byte);
			DEBUG_PRINTF("[%d] bytes sent.\r\n", send_byte);
		}
	}
	else if (message_type == DHCP_RELEASE)
	{
		ReleaseIpAddr(pInt, &msg->chaddr[0]);
		/* Reply ACK msg. */
		*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE;
		*dhcp_opt++ = DHCP_OPTION_MESSAGE_TYPE_LEN;
		*dhcp_opt++ = DHCP_ACK;
		*dhcp_opt++ = DHCP_OPTION_END;
	}
	else
	{
		/* Unknown DHCP message,just show out. */
		ShowDhcpMessage(message_type);
	}

	result = 1;

__TERMINAL:
	return result;
}

/* 
 * Load at most 6 genif names from system 
 * configuration file. 
 * The return value is the number of loaded,
 * all these interfaces will be applied dhcp
 * server functions.
 */
static int __GetPreconfigedGenif(char* genif_name, int genif_num)
{
	HANDLE hCfgProfile = NULL;
	char value_buff[SYSTEM_CONFIG_MAX_KVLENGTH];
	int if_num = 0;

	if (genif_num > 8)
	{
		return 0;
	}

	hCfgProfile = SystemConfigManager.GetConfigProfile("dhcpd");
	if (NULL == hCfgProfile)
	{
		_hx_printf("[%s]could not get config profile\r\n", __func__);
		goto __TERMINAL;
	}

	/* Retrieve key-value and show it. */
	if (SystemConfigManager.GetConfigEntry(hCfgProfile, "default_if_1", value_buff, GENIF_NAME_LENGTH))
	{
		strncpy(genif_name + if_num * GENIF_NAME_LENGTH, value_buff, GENIF_NAME_LENGTH);
		if_num++;
	}
	else {
		goto __TERMINAL;
	}

	if (SystemConfigManager.GetConfigEntry(hCfgProfile, "default_if_2", value_buff, GENIF_NAME_LENGTH))
	{
		strncpy(genif_name + if_num * GENIF_NAME_LENGTH, value_buff, GENIF_NAME_LENGTH);
		if_num++;
	}
	else {
		goto __TERMINAL;
	}

	if (SystemConfigManager.GetConfigEntry(hCfgProfile, "default_if_3", value_buff, GENIF_NAME_LENGTH))
	{
		strncpy(genif_name + if_num * GENIF_NAME_LENGTH, value_buff, GENIF_NAME_LENGTH);
		if_num++;
	}
	else {
		goto __TERMINAL;
	}

	if (SystemConfigManager.GetConfigEntry(hCfgProfile, "default_if_4", value_buff, GENIF_NAME_LENGTH))
	{
		strncpy(genif_name + if_num * GENIF_NAME_LENGTH, value_buff, GENIF_NAME_LENGTH);
		if_num++;
	}
	else {
		goto __TERMINAL;
	}

	if (SystemConfigManager.GetConfigEntry(hCfgProfile, "default_if_5", value_buff, GENIF_NAME_LENGTH))
	{
		strncpy(genif_name + if_num * GENIF_NAME_LENGTH, value_buff, GENIF_NAME_LENGTH);
		if_num++;
	}
	else {
		goto __TERMINAL;
	}

	if (SystemConfigManager.GetConfigEntry(hCfgProfile, "default_if_6", value_buff, GENIF_NAME_LENGTH))
	{
		strncpy(genif_name + if_num * GENIF_NAME_LENGTH, value_buff, GENIF_NAME_LENGTH);
		if_num++;
	}

__TERMINAL:
	if (hCfgProfile)
	{
		SystemConfigManager.ReleaseConfigProfile(hCfgProfile);
	}
	return if_num;
}

/* 
 * Local helper to load external allocation database,
 * actually a data file, into memory and parse it
 * as json object, to record the dhcp allocations.
 */
static BOOL __load_alloc_db()
{
	BOOL bResult = FALSE;
	int file_sz = 0;
	char* file_buff = NULL;

	/* 
	 * Load saved dhcp allocations. 
	 * Sleep a short while to wait file system ready,
	 * since this thread is scheduled to another CPU
	 * that different with the one FS run.
	 */
	Sleep(1000);
	db_file = CreateFile(DHCP_SERVER_DBNAME, 
		FILE_ACCESS_READWRITE | FILE_OPEN_ALWAYS,
		0, NULL);
	if (NULL == db_file)
	{
		_hx_printf("[%s]open database[%s] fail.\r\n", __func__,
			DHCP_SERVER_DBNAME);
		goto __TERMINAL;
	}
	/*
	 * Load the whole file into memory, since the
	 * dhcp server is a lite one for home routers and there
	 * should not too many allocations.
	 */
	file_sz = GetFileSize(db_file, NULL);
	if (0 == file_sz)
	{
		/* File is newly created, no history allocations. */
		alloc_db = cJSON_CreateObject();
		bResult = alloc_db ? TRUE : FALSE;
		goto __TERMINAL;
	}
	file_buff = (char*)_hx_malloc(file_sz);
	if (NULL == file_buff)
	{
		_hx_printf("[%s]out of memory.\r\n", __func__);
		goto __TERMINAL;
	}
	memset(file_buff, 0, file_sz);
	if (!ReadFile(db_file, file_sz, file_buff, NULL))
	{
		_hx_printf("[%s]can not read file.\r\n", __func__);
		goto __TERMINAL;
	}
	/* Now format the database as json object. */
	alloc_db = cJSON_Parse(file_buff);
	if (alloc_db == NULL)
	{
		_hx_printf("[%s]database file may cruption.\r\n", __func__);
		goto __TERMINAL;
	}

	/* Load and parse OK. */
	bResult = TRUE;

__TERMINAL:
	if (file_buff)
	{
		_hx_free(file_buff);
	}
	return bResult;
}

/* Main thread of DHCP server. */
static DWORD dhcpd_thread_entry(void *parameter)
{
	__DHCP_INTERFACE* pInt = NULL;
	int sock, max_sock;
	int bytes_read;
	char *recv_data;
	uint32_t addr_len;
	struct sockaddr_in client_addr;
	struct dhcp_msg *msg;
	struct timeval tv;
	fd_set readset;
	int sel_ret = 0;

	/* Load history allocations. */
	if (!__load_alloc_db())
	{
		_hx_printf("[%s]can not load history allocations.\r\n",
			__func__);
	}

	/*
	 * Configured DHCP server interfaces are started by
	 * InstallGenifDhcpServer() when a genif's link goes up.
	 *
	 * The thread may be started before any interface is available,
	 * so just wait until at least one interface is added.
	 */
	while (NULL == if_list_head)
	{
		Sleep(100);
	}

	addr_len = sizeof(struct sockaddr);
	while (TRUE)
	{
		tv.tv_sec = DHCP_WAIT_TIMEOUT;
		tv.tv_usec = 0;

		/* Initializes readset. */
		FD_ZERO(&readset);
		/* Add all sockets into readset. */
		pInt = if_list_head;
		max_sock = 0;
		WaitForThisObject(if_mtx);
		while (pInt)
		{
			FD_SET(pInt->sock, &readset);
			if (pInt->sock > max_sock)
			{
				max_sock = pInt->sock;
			}
			pInt = pInt->pNext;
		}
		ReleaseMutex(if_mtx);

		/* Wait for incoming messages. */
		while (TRUE)
		{
			sel_ret = lwip_select(max_sock + 1, &readset, NULL, NULL, &tv);
			if (sel_ret <= 0)
			{
				/* Reinit readset and try again. */
				FD_ZERO(&readset);
				/* Add all sockets into readset. */
				pInt = if_list_head;
				max_sock = 0;
				WaitForThisObject(if_mtx);
				while (pInt)
				{
					FD_SET(pInt->sock, &readset);
					if (pInt->sock > max_sock)
					{
						max_sock = pInt->sock;
					}
					pInt = pInt->pNext;
				}
				ReleaseMutex(if_mtx);
				continue;
			}
			else /* At least 1 readable socket is selected. */
			{
				break;
			}
		}

		/* Selected a readable socket. */
		pInt = if_list_head;
		WaitForThisObject(if_mtx);
		while(pInt)
		{
			/* Handler for processing the client request. */
			sock = pInt->sock;
			recv_data = pInt->recv_buff;

			/* If the sock has incoming data. */
			if (FD_ISSET(sock, &readset))
			{
				FD_CLR(sock, &readset);
				bytes_read = lwip_recvfrom(sock, recv_data, DHCP_RECV_BUFSZ - 1, 0,
					(struct sockaddr *)&client_addr, &addr_len);
				if (bytes_read < DHCP_MSG_LEN)
				{
					DEBUG_PRINTF("packet too short[len = %d], wait for next!\r\n",
						bytes_read);
					continue;
				}

				msg = (struct dhcp_msg *)recv_data;
				/* check message type to make sure we can handle it */
				if ((msg->op != DHCP_BOOTREQUEST) || (msg->cookie != PP_HTONL(DHCP_MAGIC_COOKIE)))
				{
					continue;
				}

				/* Process the received DHCP message. */
				dhcp_msg_handler(pInt, msg, client_addr);
			}
			pInt = pInt->pNext;
		}
		ReleaseMutex(if_mtx);
	}

	/* Release global resources that used. */
	if (db_file)
	{
		CloseFile(db_file);
	}
	if (alloc_db)
	{
		cJSON_Delete(alloc_db);
	}
	return 0;
}

/* 
 * A local helper routine to get a genif's index 
 * by giving it's name. This routine obtains all
 * genif objects in system by invoking GetGenifInfo
 * routine,and returns one that matching the name.
 * NULL will be returned if no genif or no genif's
 * name matches the given name.
 */
static unsigned long __GetGenifByName(char* genif_name)
{
	unsigned long genif_index = -1;
	unsigned long buff_req = sizeof(__GENERIC_NETIF);
	__GENERIC_NETIF* pGenifSnap = NULL;
	int ret_val = -1;

	if (NULL == genif_name)
	{
		goto __TERMINAL;
	}

	/* Allocate genif snapshot memory pool. */
	pGenifSnap = (__GENERIC_NETIF*)_hx_malloc(buff_req);
	if (NULL == pGenifSnap)
	{
		__LOG("[%s]:out of memory.\r\n", __func__);
		goto __TERMINAL;
	}
	/* Try to capture all genifs in system. */
	while (TRUE)
	{
		ret_val = NetworkManager.GetGenifInfo(pGenifSnap, &buff_req);
		if (-1 == ret_val)
		{
			/* No genif in system at all. */
			ret_val = 0;
			goto __TERMINAL;
		}
		if (0 == ret_val)
		{
			/* Memory is not enough,realloc and try again. */
			_hx_free(pGenifSnap);
			pGenifSnap = (__GENERIC_NETIF*)_hx_malloc(buff_req);
			if (NULL == pGenifSnap)
			{
				__LOG("[%s]out of memory.\r\n", __func__);
				goto __TERMINAL;
			}
			continue;
		}
		/* Get genif info success. */
		break;
	}

	/* Locate the genif by it's name. */
	for (int i = 0; i < ret_val; i++)
	{
		if (0 == strncmp(genif_name, pGenifSnap[i].genif_name, 
			sizeof(pGenifSnap[i].genif_name)))
		{
			genif_index = pGenifSnap[i].if_index;
			break;
		}
	}

__TERMINAL:
	if (pGenifSnap)
	{
		/* Release the snapshot memory. */
		_hx_free(pGenifSnap);
	}
	return genif_index;
}

/* Creates and initializes a dhcp interface object. */
static __DHCP_INTERFACE* InitDhcpIf(const char* netif_name,
	const __DHCP_SERVER_CONFIG* pCfg)
{
	__DHCP_INTERFACE* dhcp_if = NULL;
	unsigned long genif_index = -1;
	int wait_count = 0;
	DWORD base = 0;

	if (NULL == netif_name)
	{
		_hx_printf("No interface specified.\r\n");
		goto __TERMINAL;
	}

	/*
	 * Get the corresponding genif object.
	 * We try several times and wait a short time
	 * for each try since the genif may not be added
	 * into system when boot up.
	 */
	while (wait_count < 10)
	{
		genif_index = __GetGenifByName((char*)netif_name);
		if (genif_index != -1)
		{
			break;
		}
		Sleep(1000);
		wait_count++;
	}
	if (-1 == genif_index)
	{
		__LOG("[%s]no genif[%s] found after[%d] retries.\r\n",
			__func__, netif_name, wait_count);
		goto __TERMINAL;
	}

	if (if_index >= DHCP_SERVER_MAX_INTERFACES)
	{
		_hx_printf("[%s]too many DHCP interfaces.\r\n", __func__);
		goto __TERMINAL;
	}

	/* Create a dhcp interface object and initializes it. */
	dhcp_if = (__DHCP_INTERFACE*)_hx_malloc(sizeof(__DHCP_INTERFACE));
	if (NULL == dhcp_if)
	{
		_hx_printf("[%s]:Out of memory.\r\n", __func__);
		goto __TERMINAL;
	}
	memset((void*)dhcp_if, 0, sizeof(__DHCP_INTERFACE));

	/* Allocate data recv buffer. */
	dhcp_if->recv_buff = (char*)_hx_malloc(DHCP_RECV_BUFSZ);
	if (NULL == dhcp_if->recv_buff)
	{
		_hx_printf("No memory for buff.\r\n");
		_hx_free(dhcp_if);
		dhcp_if = NULL;
		goto __TERMINAL;
	}

	/* Load saved allocations for this interface. */
	dhcp_if->alloc_head.pNext = dhcp_if->alloc_head.pPrev = &dhcp_if->alloc_head;
	__load_saved_alloc((char*)netif_name, dhcp_if);

	/* Initializes the interface object. */
	dhcp_if->genif_index = genif_index;
	strncpy(dhcp_if->if_name, netif_name, MAX_NETIF_NAME_LENGTH);
	dhcp_if->if_name[MAX_NETIF_NAME_LENGTH] = 0;
	dhcp_if->sock = -1;
	dhcp_if->if_index = if_index++;

	/*
	 * Fill default values first, so the behavior is
	 * same as old version if no config file exists.
	 */
	base = ((DWORD)DHCPD_SERVER_IPADDR0 << 24) |
		((DWORD)DHCPD_SERVER_IPADDR1 << 16) |
		((DWORD)(DHCPD_SERVER_IPADDR2 - dhcp_if->if_index) << 8) |
		(DWORD)DHCPD_SERVER_IPADDR3;
	dhcp_if->if_addr.addr = _hx_htonl(base);
	dhcp_if->if_mask.addr = _hx_htonl(0xFFFFFF00UL);
	dhcp_if->if_gw.addr = dhcp_if->if_addr.addr;
	dhcp_if->pool_start.addr = _hx_htonl((base & 0xFFFFFF00UL) | DHCPD_CLIENT_IP_MIN);
	dhcp_if->pool_end.addr = _hx_htonl((base & 0xFFFFFF00UL) | DHCPD_CLIENT_IP_MAX);
	dhcp_if->lease_time = DHCP_SERVER_LEASEDTIME;
	dhcp_if->dns_from_system = TRUE;
	strncpy(dhcp_if->domain_name, DEFAULT_DOMAIN_NAME, DOMAIN_NAME_LENGTH - 1);
	dhcp_if->domain_name[DOMAIN_NAME_LENGTH - 1] = 0;

	/* Apply config loaded from NETWORK.CFG. */
	if ((NULL != pCfg) && pCfg->enabled)
	{
		if (pCfg->server_ip)
		{
			dhcp_if->if_addr.addr = pCfg->server_ip;
		}
		if (pCfg->server_mask)
		{
			dhcp_if->if_mask.addr = pCfg->server_mask;
		}
		if (pCfg->gateway)
		{
			dhcp_if->if_gw.addr = pCfg->gateway;
		}
		if (pCfg->pool_start)
		{
			dhcp_if->pool_start.addr = pCfg->pool_start;
		}
		if (pCfg->pool_end)
		{
			dhcp_if->pool_end.addr = pCfg->pool_end;
		}
		if (pCfg->lease_time)
		{
			dhcp_if->lease_time = pCfg->lease_time;
		}
		if (pCfg->dns1)
		{
			dhcp_if->dns1.addr = pCfg->dns1;
		}
		if (pCfg->dns2)
		{
			dhcp_if->dns2.addr = pCfg->dns2;
		}
		dhcp_if->dns_from_system = pCfg->dns_from_system;
		if (pCfg->domain_name[0])
		{
			strncpy(dhcp_if->domain_name, pCfg->domain_name, DOMAIN_NAME_LENGTH - 1);
			dhcp_if->domain_name[DOMAIN_NAME_LENGTH - 1] = 0;
		}
	}

	/* If pool bounds are not specified, derive them from server IP. */
	if (0 == dhcp_if->pool_start.addr)
	{
		base = _hx_ntohl(dhcp_if->if_addr.addr);
		dhcp_if->pool_start.addr = _hx_htonl((base & 0xFFFFFF00UL) | DHCPD_CLIENT_IP_MIN);
	}
	if (0 == dhcp_if->pool_end.addr)
	{
		base = _hx_ntohl(dhcp_if->if_addr.addr);
		dhcp_if->pool_end.addr = _hx_htonl((base & 0xFFFFFF00UL) | DHCPD_CLIENT_IP_MAX);
	}

	/* Keep legacy fields up to date. */
	base = _hx_ntohl(dhcp_if->if_addr.addr);
	dhcp_if->net_part1 = (base >> 24) & 0xFF;
	dhcp_if->net_part2 = (base >> 16) & 0xFF;
	dhcp_if->net_part3 = (base >> 8) & 0xFF;
	dhcp_if->host_start = DHCPD_CLIENT_IP_MIN;

__TERMINAL:
	return dhcp_if;
}

/* 
 * Start dhcp service on an interface. 
 * It sets ipaddr,mask,and gateway on this interface,
 * create a server socket and listening on it.
 */
static BOOL StartDhcpIf(__DHCP_INTERFACE* pIf)
{
	BOOL bResult = FALSE;
	int sock = 0;
	int optval = 1;
	struct sockaddr_in server_addr;
	__COMMON_NETWORK_ADDRESS comm_addr[3];

	/*
	 * Release DHCP configuration on this genif
	 * and disable DHCP on the genif, since
	 * static address is used.
	 */
	NetworkManager.SetGenifConfig(pIf->genif_index, GENIF_CONFIG_DHCP, 2, NULL);
	NetworkManager.SetGenifConfig(pIf->genif_index, GENIF_CONFIG_DHCP, 1, NULL);

	/* Configure ip address on the genif. */
	BUG_ON(NULL == pIf);
	comm_addr[0].AddressType = NETWORK_ADDRESS_TYPE_IPV4;
	comm_addr[0].Address.ipv4_addr = pIf->if_addr.addr;
	comm_addr[1].AddressType = NETWORK_ADDRESS_TYPE_IPV4;
	comm_addr[1].Address.ipv4_addr = pIf->if_mask.addr;
	comm_addr[2].AddressType = NETWORK_ADDRESS_TYPE_IPV4;
	comm_addr[2].Address.ipv4_addr = pIf->if_gw.addr;
	if (0 != NetworkManager.AddGenifAddress(pIf->genif_index,
		NETWORK_PROTOCOL_TYPE_IPV4,
		comm_addr, 3, FALSE))
	{
		__LOG("Set ip failed.\r\n");
		goto __TERMINAL;
	}

	/* New a server sock and listen on it. */
		/* create a socket with UDP */
	if ((sock = socket(AF_INET, SOCK_DGRAM, 0)) == -1)
	{
		DEBUG_PRINTF("Sock fail[%d] on if[%d].\r\n", 
			errno, pIf->if_index);
		goto __TERMINAL;
	}

	/* set to receive broadcast packet */
	lwip_setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &optval, sizeof(optval));
	/* Make the dhcp server port bound to multiple sockets. */
	lwip_setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

	/* initialize server address */
	server_addr.sin_family = AF_INET;
	server_addr.sin_port = htons(DHCP_PORT_SERVER);
	server_addr.sin_addr.s_addr = pIf->if_addr.addr; /* addr of if already in network order. */
	memset(&(server_addr.sin_zero), 0, sizeof(server_addr.sin_zero));

	/* bind socket to the server address */
	if (bind(sock, (struct sockaddr *)&server_addr,
		sizeof(struct sockaddr)) == -1)
	{
		/* bind failed. */
		DEBUG_PRINTF("Bind server address fail[%d] on if[%d].\r\n", 
			errno, pIf->if_index);
		goto __TERMINAL;
	}
	/* Save sock to dhcp interface object. */
	pIf->sock = sock;

	DEBUG_PRINTF("Start dhcp server on if[%d].\r\n", pIf->genif_index);

	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/* Start routine of DHCP server. */
static BOOL dhcp_server_start(const char* netif_name, const __DHCP_SERVER_CONFIG* pCfg)
{
	__DHCP_INTERFACE* pIf = NULL;
	BOOL bResult = FALSE;

	BUG_ON(NULL == netif_name);

	/* Init the specified interface. */
	pIf = InitDhcpIf(netif_name, pCfg);
	if (NULL == pIf)
	{
		goto __TERMINAL;
	}

	/* Start DHCP service on the interface. */
	if (!StartDhcpIf(pIf))
	{
		_hx_printf("Start service failed on if[%d]\r\n", pIf->if_index);
		goto __TERMINAL;
	}

	/* Create the mutex object to protect interface list. */
	if (NULL == if_mtx)
	{
		if_mtx = CreateMutex();
		if (NULL == if_mtx)
		{
			_hx_printf("Create mtx failed.\r\n");
			goto __TERMINAL;
		}
	}

	/*
	 * Now add the interface to list so as it
	 * can be monitored and processed by main thread.
	 */
	WaitForThisObject(if_mtx);
	pIf->pNext = if_list_head;
	if_list_head = pIf;
	ReleaseMutex(if_mtx);

	/* Start the DHCP server thread now,if it is not started yet. */
	if (NULL == pDhcpThread)
	{
		unsigned int nAffinity = 0;
		pDhcpThread = KernelThreadManager.CreateKernelThread(
			(__COMMON_OBJECT*)&KernelThreadManager,
			0,
			KERNEL_THREAD_STATUS_SUSPENDED,
			PRIORITY_LEVEL_NORMAL,
			dhcpd_thread_entry,
			pIf,
			NULL,
			DHCP_SERVER_NAME);
		if (NULL == pDhcpThread)
		{
			_hx_printk("Start dhcp service failed.\r\n");
			goto __TERMINAL;
		}
#if defined(__CFG_SYS_SMP)
		/* Get a CPU to schedule DHCP server thread to. */
		nAffinity = ProcessorManager.GetScheduleCPU();
#endif
		KernelThreadManager.ChangeAffinity((__COMMON_OBJECT*)pDhcpThread, nAffinity);
		/* Resume the kernel thread to ready to run. */
		KernelThreadManager.ResumeKernelThread((__COMMON_OBJECT*)&KernelThreadManager,
			(__COMMON_OBJECT*)pDhcpThread);
	}

	/* Everything is in place. */
	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/* 
 * Add one interface to DHCP server enabled list. 
 * Server will listen on this interface after added.
 */
static BOOL AddOneInterface(const char* name, const __DHCP_SERVER_CONFIG* pCfg)
{
	__DHCP_INTERFACE* pIf = NULL;
	
	BUG_ON(NULL == name);

	/* Init the specified interface. */
	pIf = InitDhcpIf(name, pCfg);
	if (NULL == pIf)
	{
		return FALSE;
	}

	/* Start DHCP service on the interface. */
	if (!StartDhcpIf(pIf))
	{
		_hx_printf("Start service failed on if[%d]\r\n", pIf->if_index);
		return FALSE;
	}

	/* 
	 * Now add the interface to list so as it 
	 * can be monitored and processed by main thread. 
	 */
	WaitForThisObject(if_mtx);
	pIf->pNext = if_list_head;
	if_list_head = pIf;
	ReleaseMutex(if_mtx);

	return TRUE;
}

/* Find a DHCP interface by name. */
static __DHCP_INTERFACE* __FindDhcpIf(const char* name)
{
	__DHCP_INTERFACE* p = NULL;

	if ((NULL == if_mtx) || (NULL == name))
	{
		return NULL;
	}

	WaitForThisObject(if_mtx);
	p = if_list_head;
	while (p)
	{
		if (0 == strcmp(p->if_name, name))
		{
			break;
		}
		p = p->pNext;
	}
	ReleaseMutex(if_mtx);

	return p;
}

/* Start DHCP server on a given interface with configuration. */
BOOL DHCPSrv_Start_Onif_Ex(const char* ifName,
	const __DHCP_SERVER_CONFIG* pCfg)
{
	BOOL bResult = FALSE;

	if (NULL == ifName)
	{
		return FALSE;
	}

	/* Create if list mutex if not yet. */
	if (NULL == if_mtx)
	{
		if_mtx = CreateMutex();
		if (NULL == if_mtx)
		{
			__LOG("[%s]create mtx failed.\r\n", __func__);
			return FALSE;
		}
	}

	/*
	 * Do not start same interface twice, since link status
	 * may flap and ETH_MSG_LOADCHILD may be sent more than once.
	 */
	if (NULL != __FindDhcpIf(ifName))
	{
		return TRUE;
	}

	if (NULL == pDhcpThread)
	{
		/* First interface, start the server thread. */
		bResult = dhcp_server_start(ifName, pCfg);
	}
	else
	{
		/* Server thread already running, just add interface. */
		bResult = AddOneInterface(ifName, pCfg);
	}

	return bResult;
}

/* Start DHCP server on a given interface. */
BOOL DHCPSrv_Start_Onif(char* ifName)
{
	return DHCPSrv_Start_Onif_Ex(ifName, NULL);
}

/* 
 * start dhcp server thread in process of 
 * system initialization. 
 */
BOOL start_dhcp_server()
{
	BOOL bResult = FALSE;

	/* Create the mutex object to protect interface list. */
	if (NULL == if_mtx)
	{
		if_mtx = CreateMutex();
		if (NULL == if_mtx)
		{
			__LOG("[%s]create mtx failed.\r\n", __func__);
			goto __TERMINAL;
		}
	}

	/* Start the DHCP server thread now,if it is not started yet. */
	if (NULL == pDhcpThread)
	{
		unsigned int nAffinity = 0;
		pDhcpThread = KernelThreadManager.CreateKernelThread(
			(__COMMON_OBJECT*)&KernelThreadManager,
			0,
			KERNEL_THREAD_STATUS_SUSPENDED,
			PRIORITY_LEVEL_NORMAL,
			dhcpd_thread_entry,
			NULL,
			NULL,
			DHCP_SERVER_NAME);
		if (NULL == pDhcpThread)
		{
			__LOG("[%s]start dhcp service failed.\r\n", __func__);
			goto __TERMINAL;
		}
#if defined(__CFG_SYS_SMP)
		/* Get a CPU to schedule DHCP server thread to. */
		nAffinity = ProcessorManager.GetScheduleCPU();
#endif
		KernelThreadManager.ChangeAffinity((__COMMON_OBJECT*)pDhcpThread, nAffinity);
		/* Resume the kernel thread to ready to run. */
		KernelThreadManager.ResumeKernelThread((__COMMON_OBJECT*)&KernelThreadManager,
			(__COMMON_OBJECT*)pDhcpThread);
	}

	/* Everything is in place. */
	bResult = TRUE;

__TERMINAL:
	return bResult;
}
