#ifndef __APISET_H__
#define __APISET_H__

typedef struct tag__WIN_API_NAME {
	const char* api_set_name;
	int master_ver;
	int major_ver;
	int minor_ver;
	const char* dll_name;
}__WIN_API_NAME;

/* Original API set name, copied from WINE. */
extern const char* api_name_array[];

/* API set name array after formated. */
extern const __WIN_API_NAME win_api_name[];

#endif /* __APISET_H__*/
