/*
 * net80211.h - shared declarations for the clean-room libnet80211
 * leaf objects (B43).
 *
 * These objects sit above libpp and below the blob's bigger
 * net80211 objects; they use the blob's g_ic softc and nvs config
 * by pointer, so those stay external.  Register/global offsets are
 * cited in re/B43-NET80211.md.
 */
#ifndef NET80211_H
#define NET80211_H

#include <stdint.h>

/* blob globals (defined by the remaining net80211 objects) */
extern uint8_t g_ic[];
extern uint8_t *g_wifi_nvs;

/* ieee80211_ets.o */
void ieee80211_getmgtframe(int *frm, int headroom, int len);

/* ieee80211_phy.o (g_ic+0x14 rates, +0x64 mode, +0x163/+0x164 phy) */
uint8_t ieee80211_phy_type_get(void *ic, const void *node);
void ieee80211_setup_ratetable(int mode);
void ieee80211_phy_init(int mode);

/* ieee80211_rfid.o (g_ic+0x154 callback, WDEV 0x3ff2006c bit22) */
int ieee80211_rfid_locp_recv_open(void);
void ieee80211_rfid_locp_recv_close(void);
void ieee80211_rfid_locp_recv_reset(void);
void ieee80211_rfid_locp_recv(void *frame);
int register_ieee80211_rfid_locp_recv_cb(void *cb);
void unregister_ieee80211_rfid_locp_recv_cb(void);
int esp_wifi_register_rfid_locp_recv_cb(void *cb);
void esp_wifi_unregister_rfid_locp_recv_cb(void);
void esp_wifi_rfid_locp_recv_open(void);
void esp_wifi_rfid_locp_recv_close(void);

/* ieee80211_ie_vendor.o */
uint8_t *ieee80211_add_ie_vendor_esp_head(uint8_t *p, uint8_t type,
					  uint8_t subtype, uint8_t len);
void ieee80211_add_ie_vendor_esp_simple_pair(uint8_t *p, uint8_t p2,
					     uint8_t p3, uint8_t p4,
					     uint8_t p5, const void *data,
					     uint8_t len);
uint8_t *ieee80211_add_ie_vendor_esp_freq_annon(uint8_t *p, uint8_t p2,
						uint8_t p3, uint32_t freq);
uint8_t *ieee80211_add_ie_vendor_esp_now(uint8_t *p, const void *data,
					 uint8_t len);
uint8_t *ieee80211_add_ie_vendor_esp_ssid(uint8_t *p, const void *data,
					  uint8_t len);
uint8_t *ieee80211_add_ie_vendor_esp_manufacturer(uint8_t *p,
						  const uint8_t *mac3,
						  const void *data,
						  uint8_t len);

#endif /* NET80211_H */
