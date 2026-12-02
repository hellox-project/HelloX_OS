//***********************************************************************/
//    Author                    : Garry.Xin
//    Original Date             : Oct 10, 2023
//    Module Name               : cfgload.c
//    Module Funciton           : 
//                                Configuration management functions for
//                                network subsystem. Includes the config
//                                file's loading, parsing, retrieve, and
//                                so on.
//
//    Last modified Author      : 
//    Last modified Date        : 
//    Last modified Content     : 
//                                
//    Lines number              :
//***********************************************************************/

#include <StdAfx.h>
#include <stdio.h>
#include <cJSON/cJSON.h>

#include "lwip/inet.h"
#include "lwip/netif.h"

#include "netcfg.h"
#include "genif.h"
#include "netmgr.h"
#include "netglob.h"
#include "routmgr/rtmgr.h"
#include "hhtt/hhtt.h"
#include "dhcp_srv/dhcp_srv.h"

/* Handle of the configure file. */
static HANDLE cfg_file = NULL;
/* Root json object after parsing. */
static cJSON* cfg_root = NULL;
/* Configure array of all genifs. */
static cJSON* cfg_genif_array = NULL;
/* Array for static routes. */
static cJSON* cfg_route_array = NULL;
/* Array for ht2 vti array. */
static cJSON* cfg_ht2vti_array = NULL;
/* Array for dhcp server configuration. */
static cJSON* cfg_dhcpsrv_array = NULL;

/* Error code for this file. */
#define CFGLOAD_ERROR_OUTOFMEMORY       -1
#define CFGLOAD_ERROR_OPENFILE          -2
#define CFGLOAD_ERROR_READFILE          -3
#define CFGLOAD_ERROR_FILEEMPTY         -4
#define CFGLOAD_ERROR_FILEPARSE         -5
#define CFGLOAD_ERROR_NOGENIFARRAY      -6
#define CFGLOAD_ERROR_GETJSONITEM       -7
#define CFGLOAD_ERROR_NOROUTEARRAY      -8

/* 
 * Load network configuration file into memory
 * and parse it into json object. So the configurations
 * could be retrieved later.
 */
BOOL LoadNetworkConfig()
{
	BOOL bResult = FALSE;
	unsigned int file_sz = 0, file_read = 0;
	char* file_buff = NULL;
	int error_code = 0;

	/* Try to open the configure file. */
	cfg_file = CreateFile(NETWORK_CONFIG_FILENAME,
		FILE_ACCESS_READWRITE, 0, NULL);
	if (NULL == cfg_file)
	{
		error_code = CFGLOAD_ERROR_OPENFILE;
		goto __TERMINAL;
	}
	file_sz = GetFileSize(cfg_file, NULL);
	if (0 == file_sz)
	{
		error_code = CFGLOAD_ERROR_FILEEMPTY;
		goto __TERMINAL;
	}
	file_buff = (char*)_hx_malloc(file_sz);
	if (NULL == file_buff)
	{
		error_code = CFGLOAD_ERROR_OUTOFMEMORY;
		goto __TERMINAL;
	}
	if (!ReadFile(cfg_file, file_sz, file_buff, &file_read))
	{
		error_code = CFGLOAD_ERROR_READFILE;
		goto __TERMINAL;
	}
	if (file_read != file_sz)
	{
		error_code = CFGLOAD_ERROR_READFILE;
		goto __TERMINAL;
	}

	/* Parse the configure file into json object. */
	cfg_root = cJSON_Parse(file_buff);
	if (NULL == cfg_root)
	{
		error_code = CFGLOAD_ERROR_FILEPARSE;
		goto __TERMINAL;
	}
	/* Load the genif configure array. */
	cfg_genif_array = cJSON_GetObjectItem(cfg_root, "genif_config");
	if (NULL == cfg_genif_array)
	{
		error_code = CFGLOAD_ERROR_NOGENIFARRAY;
		goto __TERMINAL;
	}
	/* Load static route's configure array. */
	cfg_route_array = cJSON_GetObjectItem(cfg_root, "static_route");
	if (NULL == cfg_route_array)
	{
		error_code = CFGLOAD_ERROR_NOROUTEARRAY;
		goto __TERMINAL;
	}

	/* Load HT2 configure array if exist. */
	cfg_ht2vti_array = cJSON_GetObjectItem(cfg_root, "vti_ht2");
	if (NULL == cfg_ht2vti_array)
	{
		/* Common scenario, just log it. */
		__LOG("[%s]no ht2 vti configure found.\r\n", __func__);
	}

	/* Load DHCP server configure array if exist. */
	cfg_dhcpsrv_array = cJSON_GetObjectItem(cfg_root, "dhcp_server");
	if (NULL == cfg_dhcpsrv_array)
	{
		/* Common scenario, just log it. */
		__LOG("[%s]no dhcp server configure found.\r\n", __func__);
	}

	/* Load and parse OK. */
	bResult = TRUE;

__TERMINAL:
	if (!bResult)
	{
		/* Show out error information. */
		_hx_printf("[%s]error code[%d]\r\n", __func__, error_code);
		if (cfg_file)
		{
			/* Close the configure file. */
			CloseFile(cfg_file);
			cfg_file = NULL;
		}
		if (cfg_root)
		{
			cJSON_Delete(cfg_root);
			cfg_root = NULL;
		}
		cfg_genif_array = NULL;
		cfg_route_array = NULL;
	}
	if (file_buff)
	{
		_hx_free(file_buff);
	}
	return bResult;
}

/* Release the loaded configuration registry. */
void ReleaseNetworkConfig()
{
	if (cfg_file)
	{
		CloseFile(cfg_file);
		cfg_file = NULL;
	}
	if (cfg_root)
	{
		cJSON_Delete(cfg_root);
		cfg_root = NULL;
	}
	cfg_genif_array = NULL;
	cfg_route_array = NULL;
	cfg_ht2vti_array = NULL;
	cfg_dhcpsrv_array = NULL;
}

/* 
 * Local helper routine used to get the
 * configure object from genif's config array
 * given a genif's name.
 */
static cJSON* __get_genif_config(const char* genif_name)
{
	cJSON* cfg_genif = NULL;
	cJSON* cfg_item = NULL;
	int array_sz = 0;
	cJSON* name_item = NULL;
	char* name = NULL;

	/* Get the config object from array. */
	BUG_ON(NULL == cfg_genif_array);
	array_sz = cJSON_GetArraySize(cfg_genif_array);
	if (0 == array_sz)
	{
		goto __TERMINAL;
	}
	for (int i = 0; i < array_sz; i++)
	{
		cfg_item = cJSON_GetArrayItem(cfg_genif_array, i);
		if (NULL == cfg_item)
		{
			goto __TERMINAL;
		}
		name_item = cJSON_GetObjectItem(cfg_item, "genif_name");
		if (NULL == name_item)
		{
			goto __TERMINAL;
		}
		name = cJSON_GetStringValue(name_item);
		if (NULL == name)
		{
			goto __TERMINAL;
		}
		if (strcmp(genif_name, name) == 0)
		{
			cfg_genif = cfg_item;
			goto __TERMINAL;
		}
	}

__TERMINAL:
	return cfg_genif;
}

/*
 * Local helper to get a string value from a JSON object.
 */
static char* __dhcp_cfg_get_string(cJSON* obj, const char* key)
{
	cJSON* item = NULL;

	if ((NULL == obj) || (NULL == key))
	{
		return NULL;
	}
	item = cJSON_GetObjectItem(obj, key);
	if (NULL == item)
	{
		return NULL;
	}
	return cJSON_GetStringValue(item);
}

/*
 * Local helper to get an IPv4 address from a JSON object.
 */
static BOOL __dhcp_cfg_get_ip(cJSON* obj, const char* key, DWORD* pAddr)
{
	char* value = NULL;
	ip_addr_t addr;

	if ((NULL == obj) || (NULL == key) || (NULL == pAddr))
	{
		return FALSE;
	}
	value = __dhcp_cfg_get_string(obj, key);
	if (NULL == value)
	{
		return FALSE;
	}
	if (!inet_aton(value, &addr))
	{
		return FALSE;
	}
	*pAddr = addr.addr;
	return TRUE;
}

/*
 * Get the DHCP server configure object from the in memory
 * config database, given the interface's name.
 */
static cJSON* __get_dhcpsrv_config(const char* genif_name)
{
	cJSON* cfg_item = NULL;
	cJSON* name_item = NULL;
	char* name = NULL;
	int array_sz = 0;

	if ((NULL == cfg_dhcpsrv_array) || (NULL == genif_name))
	{
		return NULL;
	}
	array_sz = cJSON_GetArraySize(cfg_dhcpsrv_array);
	for (int i = 0; i < array_sz; i++)
	{
		cfg_item = cJSON_GetArrayItem(cfg_dhcpsrv_array, i);
		if (NULL == cfg_item)
		{
			continue;
		}
		name_item = cJSON_GetObjectItem(cfg_item, "genif_name");
		if (NULL == name_item)
		{
			continue;
		}
		name = cJSON_GetStringValue(name_item);
		if (NULL == name)
		{
			continue;
		}
		if (0 == strcmp(name, genif_name))
		{
			return cfg_item;
		}
	}
	return NULL;
}

/* Check if dhcp_server array is loaded from config file. */
BOOL IsDhcpServerConfigured(void)
{
	return (NULL != cfg_dhcpsrv_array);
}

/*
 * Get DHCP server configuration of a given interface.
 * Defaults are filled for items that are not present.
 */
BOOL GetDhcpServerConfig(const char* genif_name, __DHCP_SERVER_CONFIG* pConfig)
{
	cJSON* cfg_item = NULL;
	char* value = NULL;

	if ((NULL == genif_name) || (NULL == pConfig))
	{
		return FALSE;
	}

	/* Initialize with default value. */
	memset(pConfig, 0, sizeof(__DHCP_SERVER_CONFIG));
	pConfig->enabled = TRUE;
	pConfig->dns_from_system = TRUE;
	pConfig->lease_time = DHCP_SERVER_LEASEDTIME;
	strncpy(pConfig->domain_name, DEFAULT_DOMAIN_NAME, DOMAIN_NAME_LENGTH - 1);
	pConfig->domain_name[DOMAIN_NAME_LENGTH - 1] = 0;

	/* Locate the configuration object. */
	cfg_item = __get_dhcpsrv_config(genif_name);
	if (NULL == cfg_item)
	{
		return FALSE;
	}

	/* enabled */
	value = __dhcp_cfg_get_string(cfg_item, "enabled");
	if ((NULL != value) && (0 == strcmp(value, "false")))
	{
		pConfig->enabled = FALSE;
	}

	/* Server address, mask and gateway. */
	__dhcp_cfg_get_ip(cfg_item, "server_ip", &pConfig->server_ip);
	__dhcp_cfg_get_ip(cfg_item, "server_mask", &pConfig->server_mask);
	__dhcp_cfg_get_ip(cfg_item, "gateway", &pConfig->gateway);

	/* Client address pool. */
	__dhcp_cfg_get_ip(cfg_item, "pool_start", &pConfig->pool_start);
	__dhcp_cfg_get_ip(cfg_item, "pool_end", &pConfig->pool_end);

	/* DNS servers. */
	__dhcp_cfg_get_ip(cfg_item, "dns_server1", &pConfig->dns1);
	__dhcp_cfg_get_ip(cfg_item, "dns_server2", &pConfig->dns2);
	value = __dhcp_cfg_get_string(cfg_item, "dns_from_system");
	if ((NULL != value) && (0 == strcmp(value, "false")))
	{
		pConfig->dns_from_system = FALSE;
	}

	/* Lease time. */
	value = __dhcp_cfg_get_string(cfg_item, "lease_time");
	if (NULL != value)
	{
		pConfig->lease_time = (DWORD)atoi(value);
	}

	/* Domain name. */
	value = __dhcp_cfg_get_string(cfg_item, "domain_name");
	if (NULL != value)
	{
		strncpy(pConfig->domain_name, value, DOMAIN_NAME_LENGTH - 1);
		pConfig->domain_name[DOMAIN_NAME_LENGTH - 1] = 0;
	}

	return TRUE;
}

/*
 * Install DHCP server service on a given genif, according
 * to the configuration loaded from NETWORK.CFG.
 * It's called when a genif link goes up, just like
 * LoadChildGenif() for HT2 VTI.
 */
BOOL InstallGenifDhcpServer(__GENERIC_NETIF* pGenif)
{
	__DHCP_SERVER_CONFIG cfg;
	BOOL bResult = FALSE;

	BUG_ON(NULL == pGenif);

	/* No dhcp_server array in config file. */
	if (!IsDhcpServerConfigured())
	{
		return FALSE;
	}

	/* No configuration for this interface. */
	if (!GetDhcpServerConfig(pGenif->genif_name, &cfg))
	{
		return FALSE;
	}

	/* Configured but disabled on this interface. */
	if (!cfg.enabled)
	{
		__LOG("[%s]dhcp server disabled on genif[%s].\r\n",
			__func__, pGenif->genif_name);
		return TRUE;
	}

	/* Start DHCP server on this interface. */
	bResult = DHCPSrv_Start_Onif_Ex(pGenif->genif_name, &cfg);
	if (!bResult)
	{
		__LOG("[%s]failed to start dhcp server on genif[%s].\r\n",
			__func__, pGenif->genif_name);
	}
	else
	{
		__LOG("[%s]dhcp server started on genif[%s].\r\n",
			__func__, pGenif->genif_name);
	}

	return bResult;
}

/*
 * Set genif's attributes according configure object.
 */
static BOOL __set_genif_attr(cJSON* cfg_object, __GENERIC_NETIF* pGenif)
{
	BOOL bResult = FALSE;
	cJSON* config_item = NULL;
	char* config_value = NULL;

	/* Parse pre-defined config one by one. */
	config_item = cJSON_GetObjectItem(cfg_object, "nat_flag");
	if (config_item)
	{
		config_value = cJSON_GetStringValue(config_item);
		if (config_value)
		{
			if (0 == strcmp(config_value, "true"))
			{
				pGenif->genif_flags |= GENIF_FLAG_NAT;
				bResult = TRUE;
			}
		}
	}

	return bResult;
}

/*
 * Get a specified genif's configure information
 * from in memory config database.
 */
BOOL GetGenifConfig(__GENERIC_NETIF* pGenif)
{
	BOOL bResult = FALSE;
	cJSON* genif_config = NULL;

	/* Check if configure loaded into memory. */
	if ((NULL == cfg_file) || (NULL == cfg_root) || (NULL == cfg_genif_array))
	{
		goto __TERMINAL;
	}

	/* Get the configure object from in memory database. */
	genif_config = __get_genif_config(pGenif->genif_name);
	if (NULL == genif_config)
	{
		goto __TERMINAL;
	}

	/* Initializes genif's attributes using config object. */
	bResult = __set_genif_attr(genif_config, pGenif);

__TERMINAL:
	return bResult;
}

/* Helper to install static route. */
static BOOL __parse_install_route(cJSON* route_item)
{
	ip_addr_t dest, mask;
	unsigned int metric = ROUTE_METRIC_STATIC;
	char* genif_name = NULL;
	cJSON* attr_item = NULL;
	char* item_value = NULL;
	BOOL bResult = FALSE;

#define LOCAL_GET_ITEM_VALUE(item_string) \
	attr_item = cJSON_GetObjectItem(route_item, item_string); \
	if (NULL == attr_item) \
	{ \
		goto __TERMINAL; \
	} \
	item_value = cJSON_GetStringValue(attr_item); \
	if (NULL == item_value) \
	{ \
		goto __TERMINAL; \
	}

	LOCAL_GET_ITEM_VALUE("dest_cidr");
	inet_aton(item_value, &dest);
	LOCAL_GET_ITEM_VALUE("dest_mask");
	inet_aton(item_value, &mask);
	LOCAL_GET_ITEM_VALUE("metric");
	metric = atoi(item_value);
	LOCAL_GET_ITEM_VALUE("out-genif");
	genif_name = item_value;
#undef LOCAL_GET_ITEM_VALUE

	/* No add the route to routing table. */
	bResult = RoutingManager.add_iproute(&dest, &mask,
		metric, NULL, IP_ROUTE_TYPE_STATIC, genif_name);

__TERMINAL:
	return bResult;
}

/* 
 * Install one configured HT2 vti instance into system. 
 * It retrieves the attributes such as peer-addr and key-file
 * from in memory configure database, and invokes ht2tun_add
 * routine directly.
 */
static BOOL __install_ht2_vti(cJSON* vti_item)
{
	BOOL bResult = FALSE;
	cJSON* attr_item = NULL;
	char* item_value = NULL;
	char* vti_name = NULL;
	char* ip_addr = NULL;
	char* parent_name = NULL;
	char* peer_addr = NULL;
	char* key_file = NULL;
	char* peer_port = NULL;
	char* local_port = NULL;

	/* Simplify programming. */
#define LOCAL_GET_ITEM_VALUE(item_string) \
	attr_item = cJSON_GetObjectItem(vti_item, item_string); \
	if (NULL == attr_item) \
	{ \
		goto __TERMINAL; \
	} \
	item_value = cJSON_GetStringValue(attr_item); \
	if (NULL == item_value) \
	{ \
		goto __TERMINAL; \
	}

	LOCAL_GET_ITEM_VALUE("vti_name");
	vti_name = item_value;
	LOCAL_GET_ITEM_VALUE("local_ip_addr");
	ip_addr = item_value;
	LOCAL_GET_ITEM_VALUE("parent_genif");
	parent_name = item_value;
	LOCAL_GET_ITEM_VALUE("peer_addr");
	peer_addr = item_value;
	LOCAL_GET_ITEM_VALUE("key_file");
	key_file = item_value;
	LOCAL_GET_ITEM_VALUE("peer_port");
	peer_port = item_value;
	LOCAL_GET_ITEM_VALUE("local_port");
	local_port = item_value;
#undef LOCAL_GET_ITEM_VALUE

	/* Add ht2 tunnel into system. */
	bResult = ht2tun_add(vti_name,
		parent_name, ip_addr);
	if (!bResult)
	{
		_hx_printf("[%s]failed to add ht2 vti.\r\n", __func__);
		goto __TERMINAL;
	}

	/* Set ht2 tunnel's peer address. */
	bResult = ht2tun_set(vti_name, "peer_addr", peer_addr);
	if (!bResult)
	{
		_hx_printf("[%s]failed to set peer addr\r\n", __func__);
		goto __TERMINAL;
	}

	/* Set ht2 tunnel's peer UDP port. */
	bResult = ht2tun_set(vti_name, "peer_port", peer_port);
	if (!bResult)
	{
		_hx_printf("[%s]failed to set peer port\r\n", __func__);
		goto __TERMINAL;
	}

	/* Set ht2 tunnel's local UDP port. */
	bResult = ht2tun_set(vti_name, "local_port", local_port);
	if (!bResult)
	{
		_hx_printf("[%s]failed to set local port\r\n", __func__);
		goto __TERMINAL;
	}

	/* Set ht2 tunnel's key file. */
	bResult = ht2tun_set(vti_name, "key_file", key_file);
	if (!bResult)
	{
		_hx_printf("[%s]failed to set key file\r\n", __func__);
		goto __TERMINAL;
	}

__TERMINAL:
	return bResult;
}

/*
 * Load and install all child genif of the specified
 * one. It travels all configured VTI or other type of
 * genifs from in memory configure database, if the
 * genif's parent is the specified one, then add it into
 * system using VTI specific add/init routines.
 */
BOOL LoadChildGenif(__GENERIC_NETIF* pParent)
{
	BOOL bResult = FALSE;
	__GENERIC_NETIF* pChild = NULL;
	int array_sz = 0;
	cJSON* vti_item = NULL;
	cJSON* attr_item = NULL;
	char* parent_name = NULL;

	BUG_ON(NULL == pParent);

	/* Process HT2 vti. */
	if (NULL == cfg_ht2vti_array)
	{
		goto __TERMINAL;
	}
	array_sz = cJSON_GetArraySize(cfg_ht2vti_array);
	if (0 == array_sz)
	{
		goto __TERMINAL;
	}
	for (int i = 0; i < array_sz; i++)
	{
		/* 
		 * Campare the vti's parent genif name, 
		 * then add into system if match. 
		 */
		vti_item = cJSON_GetArrayItem(cfg_ht2vti_array, i);
		if (NULL == vti_item)
		{
			_hx_printf("[%s]no item get from ht2_vti array.\r\n",
				__func__);
			goto __TERMINAL;
		}
		attr_item = cJSON_GetObjectItem(vti_item, "parent_genif");
		if (NULL == attr_item)
		{
			_hx_printf("[%s]get parent attr failed.\r\n", __func__);
			goto __TERMINAL;
		}
		parent_name = cJSON_GetStringValue(attr_item);
		if (NULL == parent_name)
		{
			_hx_printf("[%s]get parent name fail.\r\n", __func__);
			goto __TERMINAL;
		}
		/* Campare with specified genif. */
		if (strcmp(parent_name, pParent->genif_name))
		{
			/* Can not match. */
			continue;
		}

		/* Install into system. */
		if (!__install_ht2_vti(vti_item))
		{
			_hx_printf("[%s]failed to install VTI genif[%d]\r\n",
				__func__, i);
			continue;
		}

		/* Any VTI install success leads result success. */
		bResult = TRUE;
	}

__TERMINAL:
	return bResult;
}

/*
 * Install manually configured static route from
 * in memory configure database.
 * It travels all static routes entry in memory
 * and add it through routing manager if the
 * route's out going interface is the specified
 * genif.
 */
BOOL InstallGenifRoute(const char* genif_name)
{
	BOOL bResult = FALSE;
	int array_sz = 0;
	cJSON* route_item = NULL;
	cJSON* attr_item = NULL;
	char* route_genif = NULL;

	if (NULL == cfg_route_array)
	{
		/* May no config file exist. */
		__LOG("[%s]no static route array found.\r\n", __func__);
		goto __TERMINAL;
	}
	array_sz = cJSON_GetArraySize(cfg_route_array);
	if (0 == array_sz)
	{
		__LOG("[%s]no static route configured.\r\n", __func__);
		goto __TERMINAL;
	}
	for (int i = 0; i < array_sz; i++)
	{
		route_item = cJSON_GetArrayItem(cfg_route_array, i);
		if (NULL == route_item)
		{
			__LOG("[%s]can not get route item at[%d]\r\n", __func__, i);
			goto __TERMINAL;
		}

		/* Check out going genif. */
		attr_item = cJSON_GetObjectItem(route_item, "out-genif");
		if (NULL == attr_item)
		{
			/* Object format invalid. */
			goto __TERMINAL;
		}
		route_genif = cJSON_GetStringValue(attr_item);
		if (strcmp(route_genif, genif_name))
		{
			/* 
			 * The route's out going genif does not 
			 * match the specified one, check next. 
			 */
			continue;
		}

		/* Now parse the route item and install it. */
		if (!__parse_install_route(route_item))
		{
			__LOG("[%s]install route fail.\r\n", __func__);
			goto __TERMINAL;
		}
	}

	bResult = TRUE;

__TERMINAL:
	return bResult;
}

/* Release error code for this file. */
#undef CFGLOAD_ERROR_OUTOFMEMORY
#undef CFGLOAD_ERROR_OPENFILE
#undef CFGLOAD_ERROR_READFILE
#undef CFGLOAD_ERROR_FILEEMPTY
#undef CFGLOAD_ERROR_FILEPARSE
#undef CFGLOAD_ERROR_NOGENIFARRAY
#undef CFGLOAD_ERROR_GETJSONITEM
#undef CFGLOAD_ERROR_NOROUTEARRAY
