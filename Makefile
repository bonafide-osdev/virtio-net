MODULE_NAME = virtio-net
C_CODE = main.c nic.c
ASM_CODE =
CLEAN =
ALL_TARGETS =

LDOPTS = $(STAGING)/lib/libvirtio.a $(STAGING)/lib/libdevmgr.a
ALL_OBJS = $(STAGING)/lib/libvirtio.a $(STAGING)/lib/libdevmgr.a

include $(BUILD_HELPERS)/Makefile.user
