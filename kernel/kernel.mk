AM_CFLAGS=-nostdlib -nostdinc -fno-builtin @cflags@
AM_CFLAGS += -D__GCC__ -D_POSIX_ -D_M_IX86 -DMEM_LIBC_MALLOC
AM_CFLAGS += -Os -fno-pie -ffunction-sections -fdata-sections -fno-strict-aliasing -fno-asynchronous-unwind-tables
AM_CFLAGS += -I$(top_srcdir)/kernel/include -I$(top_srcdir)/kernel/config -I$(top_srcdir)/kernel/lib/sys -I$(top_srcdir)/kernel/lib -I$(top_srcdir)/kernel/usb -I$(top_srcdir)/kernel/syscall -I$(top_srcdir)/kernel/netcore -I$(top_srcdir)/kernel/network -I$(top_srcdir)/kernel/fs -I$(top_srcdir)/kernel/arch/x86 -I$(top_srcdir)/kernel/drivers/x86
HX_SELFTEST_CFLAGS =
AM_CFLAGS += $(HX_SELFTEST_CFLAGS)
