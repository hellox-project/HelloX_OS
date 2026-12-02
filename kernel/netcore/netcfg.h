//***********************************************************************/
//    Author                    : Garry.Xin
//    Original Date             : Sep 02,2017
//    Module Name               : netcfg.h
//    Module Funciton           : 
//                                Network subsystem configure switches,enable
//                                or disable a certain network function by
//                                defining a macro in this file.
//
//    Last modified Author      : 
//    Last modified Date        : 
//    Last modified Content     : 
//                                
//    Lines number              :
//***********************************************************************/

#ifndef __NETCFG_H__
#define __NETCFG_H__

#include <kapi.h>  /* For system level configuration. */

/* IPv4 or IPv6 stack should be enabled before all other modules. */
#if (defined(__CFG_NET_IPv4) || defined(__CFG_NET_IPv6))

/* Default domain name if not specified by user. */
#define DEFAULT_DOMAIN_NAME "HelloX.COM"

/* Domain name length. */
#define DOMAIN_NAME_LENGTH  64

/*
 * DHCP server configuration loaded from NETWORK.CFG.
 * All IP addresses are in network byte order.
 */
typedef struct tag__DHCP_SERVER_CONFIG {
	BOOL enabled;
	/* Server address, mask, gateway. */
	DWORD server_ip;
	DWORD server_mask;
	DWORD gateway;
	/* Client address pool. */
	DWORD pool_start;
	DWORD pool_end;
	/* Lease time in seconds. */
	DWORD lease_time;
	/* DNS servers assigned to clients. */
	DWORD dns1;
	DWORD dns2;
	/* TRUE: use system DNS if dns1/dns2 are not configured. */
	BOOL dns_from_system;
	/* Domain name assigned to clients. */
	char domain_name[DOMAIN_NAME_LENGTH];
} __DHCP_SERVER_CONFIG;

/* Maximal link layer header's length,used to allocate pbuf. */
#define MAX_L2_HEADER_LEN   64

/* Maximal netif name's length. */
#define MAX_NETIF_NAME_LENGTH 32

/* Enable DHCP Server module. */
#define __CFG_NET_DHCP_SERVER

/* Enable PPPoE support in HelloX kernel. */
#define __CFG_NET_PPPOE

/* Enable Routing functions in system. */
#define __CFG_NET_ROUTING

/* Enable NAT functions in system. */
#define __CFG_NET_NAT

/* Enable DPI(Deep Packet Inspection) function in network sub-system. */
#define __CFG_NET_DPI

#endif //defined(__CFG_NET_IPv4) || defined(__CFG_NET_IPv6)

/* Configure file's name of network system. */
#define NETWORK_CONFIG_FILENAME "C:\\SYSCFG\\NETWORK.CFG"

#endif //__NETCFG_H__
