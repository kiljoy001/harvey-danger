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
extern uint8_t ccmp[];		/* crypto header length at +4 */
extern uint8_t BcnEb_update;	/* set when the regdomain changes */

/* SDK / other net80211 entry points used by these objects */
extern void cnx_auth_timeout(void *arg);
extern void ieee80211_tx_mgt_cb(void *arg);
extern void ieee80211_sta_new_state(void *ic, int state, int arg);
extern void ic_set_ac_param(uint8_t ac, uint8_t aifs, uint8_t cwmin,
			    uint8_t cwmax, uint16_t txop);
extern int ppRegisterTxCallback(void *fn, uint32_t idx);
extern void os_timer_disarm(void *timer);
extern void os_timer_setfn(void *timer, void (*fn)(void *), void *arg);
extern void os_timer_arm(void *timer, uint32_t ms, int repeat);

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

/* ieee80211_action.o */
typedef int (*ieee80211_send_action_fn)(void *ni, int category, int action);
typedef int (*ieee80211_recv_action_fn)(void *arg, void *frame,
					uint8_t *body);
int ieee80211_send_action_register(int category, uint32_t subtype,
				   ieee80211_send_action_fn fn);
void ieee80211_send_action_unregister(int category, uint32_t subtype);
int ieee80211_send_action(void *ni, int category, uint32_t action);
int ieee80211_recv_action_register(int category, uint32_t subtype,
				   ieee80211_recv_action_fn fn);
void ieee80211_recv_action_unregister(int category, uint32_t subtype);
void ieee80211_recv_action(void *arg, void *frame, uint8_t *body);

/* ieee80211_regdomain.o */
int ieee80211_regdomain_update(uint8_t *dest, const uint8_t *ie);
void ieee80211_regdomain_update_in_connect(void *ic, const uint8_t *ie);
void ieee80211_regdomain_update_in_scan(void *ic, const uint8_t *ie);
uint8_t *ieee80211_regdomain_get_country(void);
uint8_t *ieee80211_add_countryie(uint8_t *p);
uint8_t ieee80211_regdomain_max_chan(void);
uint8_t ieee80211_regdomain_min_chan(void);
uint8_t ieee80211_regdomain_chan_num(void);
uint32_t ieee80211_regdomain_policy(void);
int ieee80211_regdomain_chan_in_range(uint32_t chan);
int ieee80211_regdomain_is_active_scan(uint32_t chan);

/* wl_chm.o */
void chm_init(void *ic);
void chm_end_op(uint32_t status);
int chm_start_op(uint8_t channel, uint32_t duration, uint32_t timeout,
		 void (*startcb)(uint32_t, uint32_t),
		 void (*endcb)(uint32_t, uint32_t), uint32_t cbarg);
void chm_cancel_op(void);
int chm_acquire_lock(uint8_t prio, void (*cb)(uint32_t, uint32_t),
		     uint32_t arg);
void chm_release_lock(void);
void chm_set_current_channel(uint32_t channel);
void chm_return_home_channel(void);
uint8_t chm_get_current_channel(void);
int chm_check_same_channel(void);

/* PM / PHY seam used by wl_chm.o */
extern int pm_rf_is_closed(void);
extern void phy_change_channel(uint32_t freq, int a, int b);
extern void wifi_pm_open_rf(void);
extern void wifi_pm_close_rf(void);
extern void __wifi_task_suspend_all(void);
extern void __wifi_task_resume_all(void);
extern void vPortETSIntrLock(void);
extern void vPortETSIntrUnlock(void);

/* ieee80211_proto.o */
void ieee80211_proto_attach(void *ic);
void ieee80211_set_shortslottime(void *ic, int on);
int ieee80211_iserp_rateset(const uint8_t *rs);
void ieee80211_wme_initparams(void);
void ieee80211_wme_updateparams(void *unused, const uint8_t *params);
void ieee80211_mlme_connect_bss(void *bssid, uint32_t p2, uint32_t p3);

#endif /* NET80211_H */
