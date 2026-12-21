//***********************************************************************/
//    Author                    : Garry
//    Original Date             : Sep,16 2005
//    Module Name               : TYPES.H
//    Module Funciton           : 
//                                Basic data types used by HelloX kernel.
//    Last modified Author      : Garry
//    Last modified Date        : Jun 4,2013
//    Last modified Content     :
//                                1. All basic data types are moved into this file from hellocn.h;
//                                2. Redefined the essential data type 'BYTE',changed to
//                                   'unsigned char' from 'signed char';
//                                3. All basic data types are redefined by 'typedef' key
//                                   word instead of 'define'.
//    Lines number              :
//***********************************************************************/

#ifndef __TYPES_H__
#define __TYPES_H__

#ifdef __cplusplus
extern "C" {
#endif

//
//HelloX's basic data type.
//

typedef unsigned char       BYTE;
typedef unsigned short      WORD;
typedef unsigned long       DWORD;
typedef unsigned long       BOOL;

typedef char                CHAR;
typedef short               SHORT;
typedef int                 INT;
typedef unsigned char       UCHAR;
typedef short               WCHAR;
typedef short               TCHAR;
typedef long                LONG;

typedef unsigned long       ULONG;
typedef unsigned int        UINT;
typedef unsigned short      USHORT;
typedef unsigned char       UCHAR;

typedef double              DOUBLE;
typedef float               FLOAT;

typedef char*               LPSTR;
typedef const char*         LPCTSTR;
typedef const char*         LPCSTR;

typedef void                VOID;
typedef void*               LPVOID;

typedef unsigned char*      LPBYTE;

/* HANDLE in kernel. */
typedef unsigned long __HANDLE;

/* Invalid HANDLE value. */
#define INVALID_HANDLE_VALUE (0)

/* 
 * Extra definitions maybe used by some GPL 
 * code,or you can add your specific data type 
 * definitions here to comply your code requirement,
 * such as __uint8,...
 */
typedef unsigned char       __U8;
typedef unsigned short      __U16;
typedef unsigned long       __U32;
//typedef unsigned long long  __U64;
typedef signed char         __S8;
typedef signed short        __S16;
typedef signed long         __S32;
typedef signed long long    __S64;

typedef unsigned char       __u8;
typedef unsigned short      __u16;
typedef unsigned long       __u32;
typedef unsigned long long  __u64;
typedef signed char         __s8;
typedef signed short        __s16;
typedef signed long         __s32;
typedef signed long long    __s64;

/* Exclusive operations for 64 bits integer. */
void LockedIncrement64(__u64* large_int);  /* *large_int ++ */
void LockedDecrement64(__u64* large_int);  /* *large_int -- */
void LockedGet64(__u64* dest, __u64* src); /* *dest = *src, *src is exclusive accessed.  */
void LockedPut64(__u64* dest, __u64* src); /* *dest = *src, *dest is exclusive accessed. */

//size_t for ANSI C library.
typedef unsigned int size_t;

//Calling convention specifier;it's a keyword under MSVC,a no-op for GCC.
#ifdef __GCC__
#ifndef __cdecl
#define __cdecl
#endif
#ifndef __stdcall
#define __stdcall
#endif
#ifndef __forceinline
#define __forceinline inline
#endif
#endif

//May used by some device drivers,refer to DMA address space.
typedef __u32 dma_addr_t;

/* CPU flags. */
typedef unsigned long cpuflags_t;

//Special values for basic data types defined above.
#define FALSE               0x00000000
#define TRUE                0x00000001

#define S_OK                0x00000000
#define S_FALSE             0x00000001

#define NULL                ((void*)0x00000000)

#define MAX_DWORD_VALUE     0xFFFFFFFF
#define MAX_WORD_VALUE      0xFFFF
#define MAX_BYTE_VALUE      0xFF
#define MAX_QWORD_VALUE     0xFFFFFFFFFFFFFFFF

//Macros to simplify programming.
#define LOWORD(dw)          WORD(dw)
#define HIWORD(dw)          WORD(dw >> 16)

#define LOBYTE(wr)          BYTE(wr)
#define HIBYTE(wr)          BYTE(wr >> 16)

//Atomic integer and it's operations.
typedef volatile unsigned int __ATOMIC_T;
typedef volatile unsigned int __atomic_t;

/* Initial value of atomic integer. */
#define ATOMIC_INIT_VALUE 0

#define INIT_ATOMIC(t)          __INIT_ATOMIC(t)       //t = 0;
#define INCREASE_ATOMIC(t)      __INCREASE_ATOMIC(t)   //t ++;
#define DECREASE_ATOMIC(t)      __DECREASE_ATOMIC(t)   //t --;
#define ADD_ATOMIC(t,a)         __ADD_ATOMIC(t,a)      //t ++ a;
#define MINUS_ATOMIC(t,a)       __MINUS_ATOMIC(t,a)    //t -= a;

/* spin lock and it's operations. */
typedef volatile unsigned int __SPIN_LOCK;

#define SPIN_LOCK_VALUE_UNLOCK 0
#define SPIN_LOCK_VALUE_LOCK 1

/* Initial value is unlocked. */
#define SPIN_LOCK_INIT_VALUE SPIN_LOCK_VALUE_UNLOCK

/* 
 * Read-write spin lock. 
 * Functions:
 * 1. Read can enter, if there is no write;
 * 2. Write can enter, if there is no read;
 * 3. Write can not enter, if there is read;
 * 4. Write can not enter, if there is write;
 * 5. Read can enter, if there is read;
 * 6. Read can not enter, if there is write.
 * The operations for rw spin lock is defined in
 * arch specific header files, such as smpx86.h.
 */
typedef struct tag__RW_SPIN_LOCK {
	volatile unsigned long rw_slock;
}__RW_SPIN_LOCK;

/* Init value of rw spin lock. */
#define __INIT_RW_SPIN_LOCK(rw_lock) {(rw_lock).rw_slock = 0;}

//
//The definition of unsigned 64 bit integer.
//
#define U64_ZERO {0,0}
#define U64_MAX  {0xFFFFFFFF,0xFFFFFFFF}

typedef struct{
	unsigned long dwLowPart;
	unsigned long dwHighPart;
}__U64;


//
//Add operations for unsigned 64 bits integer.
//lpu64_result = lpu64_1 + lpu64_2.
//
VOID u64Add(__U64* lpu64_1,__U64* lpu64_2,__U64* lpu64_result);

//
//Subtract operations for U64.
//lpu64_result = lpu64_1 - lpu64_2.
//
VOID u64Sub(__U64* lpu64_1,__U64* lpu64_2,__U64* lpu64_result);

//
//Compare operations for unsigned 64 bits integer.
//
BOOL EqualTo(__U64* lpu64_1,__U64* lpu64_2);    //TRUE if lpu64_1 == lpu64_2.
BOOL LessThan(__U64* lpu64_1,__U64* lpu64_2);   //TRUE if lpu64_1 < lpu64_2.
BOOL MoreThan(__U64* lpu64_1,__U64* lpu64_2);   //TRUE if lpu64_1 > lpu64_2.
VOID u64Div(__U64*,__U64*,__U64*,__U64*);

//
//Shift operation.
//
VOID u64RotateLeft(__U64* lpu64_1,DWORD dwTimes);  //Shift dwTimes bit(s) of lpu64_1 to left.
VOID u64RotateRight(__U64* lpu64_1,DWORD dwTimes); //Shift dwTimes bit(s) of lpu64_1 to right.

//Convert a 64 bits integer to string.
BOOL u64Hex2Str(__U64* lpu64,LPSTR lpszResult);

#ifdef __cplusplus
}
#endif

#endif  //__TYPES_H__
