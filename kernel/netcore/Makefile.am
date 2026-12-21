#
# Network core of HelloX(ethernet manager,IPSEC,NAT,PPPoE,HHTT,DPI,etc.).
#
include $(top_srcdir)/kernel/kernel.mk

noinst_LIBRARIES = libnetcore.a

libnetcore_a_SOURCES = cap/capture.c cfgload.c dhcp_srv/dhcp_srv.c \
	dpi/dearray.c dpi/dpi.c dpi/dpidns.c dpi/dpihttp.c dpi/dpiicmp.c \
	dpi/dpiland.c dpi/dpimgr.c \
	drivers/e1000/e1000ex.c drivers/e1000/e1000_wd.c \
	drivers/r8152/r8152_e.c drivers/r8152/r8152_fw.c \
	drivers/r8152/rtl8152.c drivers/rtl8111/rtl8111.c \
	ebridge/ethbrg.c ethentry.c ethio.c ethmgr.c genip.c \
	gre/gretun.c hhtt/hhtt.c hhtt/ipcomm.c hx_eth.c hx_inet.c \
	ipsec/aes.c ipsec/tinyaes.c ipsec/ah.c ipsec/des.c ipsec/esp.c \
	ipsec/ipsectun.c ipsec/ipsec_init.c ipsec/ipsec.c ipsec/sa.c ipsec/samgr.c \
	ipsec/test/aes_test.c ipsec/test/ah_test.c ipsec/test/des_test.c \
	ipsec/test/esp_test.c ipsec/test/md5_test.c ipsec/test/sa_test.c \
	ipsec/test/sha_test.c ipsec/test/util_test.c \
	ipsec/_md5.c ipsec/_sha1.c ipsec/util.c \
	nat/easynat.c nat/hash.c nat/naticmp.c nat/nattcp.c \
	netentry.c netglob.c netmgr.c \
	pppox/auth.c pppox/chap.c pppox/chpms.c pppox/fsm.c pppox/genifpp.c \
	pppox/ipcp.c pppox/lcp.c pppox/magic.c pppox/chapmd5.c pppox/oe_pro.c \
	pppox/oemgr.c pppox/pap.c pppox/ppp.c pppox/ppp_oe.c pppox/randm.c pppox/vj.c \
	protos.c routmgr/rtmgr.c services/ttysvr.c tmo.c

# End of file.
