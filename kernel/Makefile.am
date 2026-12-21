SUBDIRS = kernel kthread network shell syscall lib osentry fs usb appldr netcore ssh @hx_arch@ @hx_drivers@

ACLOCAL_AMFLAGS = -I m4
AUTOMAKE_OPTIONS = foreign



HX_INCLUDES =

HX_INCLUDES += -I$(top_srcdir)/kernel/include 
HX_INCLUDES += -I$(top_srcdir)/kernel/config 
HX_INCLUDES += -I$(top_srcdir)/kernel/lib/sys -I$(top_srcdir)/kernel/lib

HX_FLAGS =
HX_FLAGS += -nostdlib  -nostdinc -fno-stack-protector -fno-builtin -m32
HX_FLAGS += -Os -fno-pie -fno-strict-aliasing -fno-asynchronous-unwind-tables
HX_FLAGS += -D_M_IX86 -DHAVE_CONFIG_H -D__CFG_SYS_MMFBL -D__CFG_SYS_DDF
HX_FLAGS += $(HX_INCLUDES)
HX_FLAGS += -Wall


HXLDFLAGS = -e__OS_Entry
HXLDFLAGS += -nostdlib -nostdinc -m32 -no-pie -static -Wl,--build-id=none -Wl,--gc-sections -T$(top_srcdir)/kernel/scripts/kernel.ld
HXLDFLAGS += $(HX_FLAGS)

LDADD =

# All kernel static libraries,wrapped with --start-group to resolve
# the circular references between the kernel core and other subsystems.
KERNEL_LIBS = ./osentry/entry_jmp.o
KERNEL_LIBS += ./osentry/libosentry.a
#KERNEL_LIBS += ./usb/libusb.a  ;USB disabled for size
KERNEL_LIBS += ./lib/libhellolib.a
KERNEL_LIBS += ./$(hx_drivers)/libdrivers.a
KERNEL_LIBS += ./shell/libshell.a
KERNEL_LIBS += ./appldr/libappldr.a
KERNEL_LIBS += ./network/libnetwork.a
KERNEL_LIBS += ./netcore/libnetcore.a
#KERNEL_LIBS += ./ssh/libssh.a  ;SSH disabled for size
KERNEL_LIBS += ./kthread/libkthread.a
KERNEL_LIBS += ./$(hx_arch)/libarch.a
KERNEL_LIBS += ./fs/libfs.a
KERNEL_LIBS += ./syscall/libsyscall.a
KERNEL_LIBS += ./kernel/libkernel.a

AM_CFLAGS=$(HX_FLAGS)

bin_PROGRAMS = kernel.elf
kernel_elf_SOURCES =
kernel_elf_LDADD =
# Force relink when any kernel library changes.
kernel_elf_DEPENDENCIES = $(KERNEL_LIBS)
# Custom link rule,automake's default one can not handle the group
# wrapping of the static libraries.
kernel_elf_LINK = $(CC) $(HXLDFLAGS) -Wl,--start-group \
	$(KERNEL_LIBS) -lgcc -Wl,--end-group -o $@
