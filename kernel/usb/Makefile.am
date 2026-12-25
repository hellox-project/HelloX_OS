#
# USB subsystem(HC drivers and USB core).
#
include $(top_srcdir)/kernel/kernel.mk

noinst_LIBRARIES = libusb.a

libusb_a_SOURCES = ehciint.c ehciiso.c ehci_pci.c ent_ary.c fmt_ucmp.c \
	usb.c usbasync.c usbkbd.c usbmgr.c usbmouse.c usb_de.c usb_diag.c \
	usb_ehci.c usb_hd.c usb_hub.c usb_ohci.c usb_storage.c uvc.c \
	uvc_diag.c uvc_drv.c xhci.c xhciint.c xhci_mem.c xhci_pci.c xhci_ring.c

# End of file.
