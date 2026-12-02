// apiset.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#include "pch.h"
#include <iostream>
#include "apiset.h"

/* 
 * Process the original string, only 
 * keep api name and dll name. 
 */
static void ParseOriginalString(const char* original_str)
{
	char api_prefix[16];
	char api_name[128];
	char dll_name[64];
	char equal;
	int master_ver, major_ver, minor_ver;
	int api_name_len = 0;

	sscanf_s(original_str, "\t%s %s %c %s\t", 
		api_prefix, 16, 
		api_name, 128, 
		&equal, 1, 
		dll_name, 64);

	api_name_len = strlen(api_name) - 1;
	minor_ver = api_name[api_name_len];
	minor_ver -= '0';
	/* Skip minor version and '-'. */
	api_name_len -= 2;
	major_ver = api_name[api_name_len];
	major_ver -= '0';
	/* Skip major version and '-'. */
	api_name_len -= 2;
	master_ver = api_name[api_name_len];
	master_ver -= '0';
	/* Skip the version segment. */
	api_name_len -= 2;
	api_name[api_name_len] = 0;
	
	printf("{\"%s\", %d, %d, %d, \"%s\"},\n", 
		api_name, 
		master_ver, major_ver, minor_ver,
		dll_name);
}

/* Convert a api set name string to struct. */
static int ConvertAPISet(char* api_set_name,
	__WIN_API_NAME* pResult)
{
	int name_len = strlen(api_set_name);
	int index = 0;

	if (name_len < 16)
	{
		/* api set name's length must longer 16. */
		return -1;
	}
	name_len -= 4;
	if (strncmp(&api_set_name[name_len], ".dll", 4))
	{
		/* Must has sufix '.dll'. */
		return -1;
	}

	name_len -= 1;
	pResult->minor_ver = api_set_name[name_len];
	pResult->minor_ver -= '0';
	name_len -= 2;
	pResult->major_ver = api_set_name[name_len];
	pResult->major_ver -= '0';
	name_len -= 2;
	pResult->master_ver = api_set_name[name_len];
	pResult->master_ver -= '0';
	name_len -= 2;
	api_set_name[name_len] = 0;
	pResult->api_set_name = api_set_name;
	pResult->dll_name = NULL;

	return 0;
}

#define MAX_MODULE_NAME_LEN 64

/* Get the container DLL's name given the API set name. */
static const char* GetContainerDLLName(const char* api_set_name,
	const __WIN_API_NAME* name_array)
{
	__WIN_API_NAME api_set;
	char api_set_string[MAX_MODULE_NAME_LEN];
	const __WIN_API_NAME* current = NULL;
	const char* result = NULL;

	/* 
	 * Use local array to hold api set name, 
	 * since it's will be changed in convert 
	 * routine. 
	 */
	strncpy_s(api_set_string, api_set_name, MAX_MODULE_NAME_LEN);
	if (ConvertAPISet(api_set_string, &api_set) < 0)
	{
		printf("Can not convert API set string.\r\n");
		goto __TERMINAL;
	}
	printf("%s, %d, %d, %d\r\n", api_set.api_set_name,
		api_set.master_ver, api_set.major_ver, api_set.minor_ver);
	
	/* Search array to find the api set. */
	current = name_array;
	while (current->api_set_name)
	{
		if (0 == strncmp(current->api_set_name, api_set_string, MAX_MODULE_NAME_LEN))
		{
			break;
		}
		current++;
	}
	if (NULL == current->api_set_name)
	{
		/* Can not match. */
		goto __TERMINAL;
	}

	/* 
	 * Find the api set element, compare 
	 * one by one since there maybe many. 
	 */
	while (current->api_set_name)
	{
		if (strncmp(current->api_set_name, api_set_string, MAX_MODULE_NAME_LEN))
		{
			goto __TERMINAL;
		}
		if (current->master_ver > api_set.master_ver)
		{
			result = current->dll_name;
			goto __TERMINAL;
		}
		if (current->master_ver < api_set.master_ver)
		{
			current++;
			continue;
		}
		/* Master version equal. */
		if (current->major_ver > api_set.major_ver)
		{
			result = current->dll_name;
			goto __TERMINAL;
		}
		if (current->major_ver < api_set.major_ver)
		{
			current++;
			continue;
		}
		/* Major version equal. */
		if (current->minor_ver < api_set.minor_ver)
		{
			current++;
			continue;
		}
		result = current->dll_name;
		goto __TERMINAL;
	}

__TERMINAL:
	return result;
}

static const char* example_api_set_name = "api-ms-win-core-registry-l1-1-3.dll";

int main()
{
	const __WIN_API_NAME* current = &win_api_name[0];
	const char* result = NULL;
	
	result = GetContainerDLLName(example_api_set_name, 
		win_api_name);
	if (result)
	{
		printf("API set:%s, container: %s\r\n",
			example_api_set_name, result);
	}
	else
	{
		printf("Can not find the container DLL.\r\n");
	}
	//int index = 0;
	//while (api_name_array[index])
	//{
	//	ParseOriginalString(api_name_array[index]);
	//	index++;
	//}
}

// Run program: Ctrl + F5 or Debug > Start Without Debugging menu
// Debug program: F5 or Debug > Start Debugging menu

// Tips for Getting Started: 
//   1. Use the Solution Explorer window to add/manage files
//   2. Use the Team Explorer window to connect to source control
//   3. Use the Output window to see build output and other messages
//   4. Use the Error List window to view errors
//   5. Go to Project > Add New Item to create new code files, or Project > Add Existing Item to add existing code files to the project
//   6. In the future, to open this project again, go to File > Open > Project and select the .sln file
