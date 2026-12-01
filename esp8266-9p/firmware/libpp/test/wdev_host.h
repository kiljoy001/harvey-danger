/*
 * wdev_host.h - Host-test seam for wdev.c (WDEV_HOST_TEST only).
 * Declares the blob/SDK symbols wdev.c references so the host test
 * can provide controllable stubs. Never included in device builds.
 */
#ifndef WDEV_HOST_H
#define WDEV_HOST_H

#include <stdint.h>
#include <stddef.h>

/* host register file: one 4 KiB window 0x3ff20000-0x3ff22000 */
uint32_t *wdev_host_reg(uint32_t addr);

/* blob globals (defined by the host test) */
extern uint8_t g_ic[];
extern uint8_t g_wifi_menuconfig[];
extern const uint8_t ieee80211_ethbroadcast[6];
extern void *wifi_sta_rx_probe_req;

/* SDK / substrate symbols (stubbed by the host test) */
void *_heap_caps_malloc(uint32_t size, uint32_t caps, const char *file,
			int line);
void *_heap_caps_zalloc(uint32_t size, uint32_t caps, const char *file,
			int line);
void _heap_caps_free(void *p, const char *file, int line);
uint32_t heap_caps_get_dram_free_size(void);
void lldesc_build_chain(void *desc, uint32_t desc_size, void *buf,
			uint32_t buf_len, uint32_t buf_size, uint32_t flag,
			void *out0, void *out1);
void *esf_rx_buf_alloc(int type);
int32_t pp_post(uint32_t type, uint32_t arg);
void lmacRxDone(void *node);
void lmac_set_status(uint32_t ac, uint32_t status);
void lmacProcessTxSuccess(uint32_t ac, uint8_t arg);
void lmacProcessTxRtsError(uint32_t code, uint32_t ac);
void lmacProcessCtsTimeout(uint32_t ac);
void lmacProcessAckTimeout(uint32_t ac);
void lmacProcessTxError(uint32_t code, uint32_t ac);
uint32_t chm_get_current_channel(void);
int16_t phy_get_bb_freqoffset(void);
uint32_t esp_log_early_timestamp(void);
void esp_log_write(int level, const char *tag, const char *fmt, ...);
int ets_printf(const char *fmt, ...);
void ets_delay_us(uint32_t us);
void vPortETSIntrLock(void);
void vPortETSIntrUnlock(void);
int printf(const char *fmt, ...);

#endif /* WDEV_HOST_H */
