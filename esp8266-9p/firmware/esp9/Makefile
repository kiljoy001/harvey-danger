# esp9: Plan 9-shaped 9P server on the kernel shim
# (RTOS-generation Wi-Fi blobs hosted by p9 + freertos_shim).
PROJECT_NAME := esp9

# Clean-room objects (B24 esf_buf, B31 rate_control,
# B36 trc, B37 pp, B38 pm, B39 if_hwctrl, B40 lmac, B42 wdev,
# B43 net80211 leaves): link ours directly so the linker satisfies
# their symbols from them and never pulls the blob
# members out of libpp.a (all archives sit in one
# --start-group, so archive order cannot do this).
EXTRA_LDFLAGS += $(BUILD_DIR_BASE)/freertos/esf_buf.o \
	$(BUILD_DIR_BASE)/freertos/pp_esf.o \
	$(BUILD_DIR_BASE)/freertos/pp_lldesc.o \
	$(BUILD_DIR_BASE)/freertos/rate_control.o \
	$(BUILD_DIR_BASE)/freertos/trc.o \
	$(BUILD_DIR_BASE)/freertos/trc_tables.o \
	$(BUILD_DIR_BASE)/freertos/pp.o \
	$(BUILD_DIR_BASE)/freertos/pm.o \
	$(BUILD_DIR_BASE)/freertos/if_hwctrl.o \
	$(BUILD_DIR_BASE)/freertos/lmac.o \
	$(BUILD_DIR_BASE)/freertos/wdev.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_ets.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_phy.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_rfid.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_ie_vendor.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_action.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_regdomain.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_proto.o \
	$(BUILD_DIR_BASE)/freertos/ieee80211_chm.o \


include $(IDF_PATH)/make/project.mk
