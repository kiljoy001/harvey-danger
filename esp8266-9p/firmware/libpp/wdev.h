/*
 * wdev.h - Clean-room ESP8266 WDEV (replaces wdev.o from libpp.a).
 *
 * Transliterated from the Xtensa disassembly and Ghidra decompiles
 * in re/inventory/b42/ and the linked-image cross-checks recorded in
 * re/B42-WDEV.md.  wdev owns the MAC register bank
 * 0x3ff20000-0x3ff21fff, the RX/TX descriptor rings built at init,
 * the FIQ dispatcher, the key table (0x3ff21400) and the sniffer.
 *
 * Layouts shared with pp/lmac/esf_buf by pointer (byte-exact):
 *   wDevCtrl  (COMMON, 0x2c bytes):
 *     +0x00 u8   sniffer/init flag
 *     +0x04 ptr  RX ring head (lldesc_build_chain #1)
 *     +0x08 u32  embedded RX control word
 *     +0x0c u32  zeroed at init
 *     +0x10 u32  zeroed at init
 *     +0x14/+0x18/+0x1c  chain region pointers
 *     +0x20 ptr  TX chain head (lldesc_build_chain #3)
 *     +0x24/+0x28 u32 per-interface key bitmaps
 *   RX buffers are 12-byte lldesc {ctrl, buf, next}; buf points at the
 *   RX packet header (word0 len<<16|flags, word1 flags, byte +8 rssi,
 *   byte +12 rate), followed by the 802.11 frame at +0x0c.
 */

#ifndef WDEV_H
#define WDEV_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Control block and hardware-mirrored state. */
extern uint8_t wDevCtrl[0x2c];
extern uint8_t NMIIrqIsOn;
extern uint8_t WdevTimOffSet[8];
extern uint32_t WDEV_INTEREST_EVENT;
extern uint32_t sniffer_enable;

void wDev_Initialize(void);
void wDev_Option_Init(void);
void wDev_Enable_Beacon_Tsf(void);
void wDev_Disable_Beacon_Tsf(void);
void wDev_Set_Beacon_Int(uint32_t interval);
void wDev_Reset_TBTT(void);
void wDev_Get_Next_TBTT(void);
void wDev_MacTimSetFunc(uint32_t fn);
void wDev_MacTimArm(int32_t delta);
void wDev_MacTim1SetFunc(uint32_t fn);
void wDev_MacTim1Arm(int32_t delta);
void wDevForceAck6M(uint8_t force);
void wDev_EnableTransmit(uint32_t ac, uint32_t aifs, uint32_t backoff);
void wDev_ProcessFiq(void);

void wDev_Check_And_Move_hwbuf(void);
void wDev_Set_hwrxdescbit(void *desc);
void wDev_Clear_hwrxdescbit(void *desc);
int RxNodeNum(void);
uint8_t wDev_hwbuf_cnt(void);
void wDev_recycle_hw_rx_buf(void *esf);
void wDev_debug_rx_buf(void);

void wDev_SetMacAddress(uint8_t ifidx, const uint8_t *mac);
void wDev_SetBssid(uint8_t ifidx, const uint8_t *mac);
void wDev_SetRxPolicy(int policy, uint8_t ifidx, const uint8_t *bssid);

void wDev_Get_KeyEntry(uint32_t *alg, uint8_t *bit24, uint32_t *keyid,
		       uint8_t *mac6, int slot, void *keydata, uint32_t keylen);
void wDev_remove_KeyEntry(uint32_t slot);
void wDev_Insert_KeyEntry(uint32_t alg, uint32_t ifidx, uint8_t keyid,
			  const uint8_t *mac, uint32_t keyidx, const void *keydata,
			  uint32_t keylen);
void wDev_remove_KeyEntry_all_cnx(uint32_t ifidx);
void wDev_Crypto_Conf(uint8_t ifidx, uint32_t alg, uint8_t gtk);
void wDev_Crypto_Disable(uint32_t ifidx);
void wDev_AddRXBA(uint32_t ac, const uint8_t *addr, uint32_t tid,
		  uint32_t start_seq, uint32_t win);
void wDev_RemoveRXBA(uint32_t ac);

void wDev_set_promiscuous_filter(const uint8_t *f);
void wDev_get_promiscuous_filter(uint8_t *f);
void wDev_set_promiscuous_ctrl_filter(const uint8_t *f);
void wDev_get_promiscuous_ctrl_filter(uint8_t *f);

void wdev_go_sniffer(void);
void wdev_exit_sniffer(void);
void wdev_disable_unicast_pkt(void);
void wdev_set_sniffer_addr(const uint8_t *mac);

void esp_wifi_set_promiscuous_data_len(uint32_t len);
void esp_wifi_get_promiscuous_data_len(uint32_t *out);
void esp_wifi_set_promiscuous_len_filter(uint32_t min, uint32_t max);
void esp_wifi_get_promiscuous_len_filter(uint32_t *out_min, uint32_t *out_max);
int esp_wifi_set_recv_data_frame_payload(uint8_t on);
int esp_wifi_get_recv_data_frame_payload(uint8_t *on);

void wdev_reg_store(void *dst, const void *src, int count);
void wdev_reg_restore(void *dst, const void *src, int count);
void wdev_hw_mac_reset(void);
void wdev_print_mac(void);
void wdev_dbg_reg(void);
void print_rx_buff(void);

#ifdef __cplusplus
}
#endif

#endif /* WDEV_H */
