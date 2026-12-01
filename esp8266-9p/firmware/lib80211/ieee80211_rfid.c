/*
 * ieee80211_rfid.o replacement (B43): RIFS/location-packet receive.
 *
 * The blob keeps the callback at g_ic+0x154, enables the receive path
 * by setting bit 22 of WDEV 0x3ff2006c (the same register wdev uses
 * for RX mode) and only does so when the nvs mode byte is 2 or 3
 * (AP/APSTA).  The esp_wifi_* wrappers take the FreeRTOS critical
 * section around the internal functions; the blob uses rsil/wsr
 * directly, which is the same exclusion.
 */
#include <stdint.h>
#include <stddef.h>
#include "net80211.h"

#ifdef NET80211_HOST_TEST
#include "test/net80211_host.h"
#define MEMW()		((void)0)
#define REG32(a)	(*net80211_host_reg((uint32_t)(a)))
#else
#define MEMW()		__asm__ volatile ("memw" ::: "memory")
#define REG32(a)	(*(volatile uint32_t *)(uintptr_t)(a))
extern void vPortETSIntrLock(void);
extern void vPortETSIntrUnlock(void);
#endif

#define RFID_REG	0x3ff2006c
#define RFID_BIT	0x00400000u
#define RFID_CB		(*(void **)(g_ic + 0x154))

int
ieee80211_rfid_locp_recv_open(void)
{
	if ((uint8_t)(g_wifi_nvs[0] - 2) < 2) {
		MEMW();
		MEMW();
		REG32(RFID_REG) = REG32(RFID_REG) | RFID_BIT;
		return 0;
	}
	return -1;
}

void
ieee80211_rfid_locp_recv_close(void)
{
	MEMW();
	MEMW();
	REG32(RFID_REG) = REG32(RFID_REG) & ~RFID_BIT;
}

void
ieee80211_rfid_locp_recv_reset(void)
{
	MEMW();
	MEMW();
	REG32(RFID_REG) = REG32(RFID_REG) & ~RFID_BIT;
	RFID_CB = NULL;
}

void
ieee80211_rfid_locp_recv(void *frame)
{
	if ((((uint8_t *)frame)[4] & 1) != 0 && RFID_CB != NULL)
		((void (*)(void *))RFID_CB)(frame);
}

int
register_ieee80211_rfid_locp_recv_cb(void *cb)
{
	if (cb == NULL)
		return -1;
	RFID_CB = cb;
	return 0;
}

void
unregister_ieee80211_rfid_locp_recv_cb(void)
{
	RFID_CB = NULL;
}

int
esp_wifi_register_rfid_locp_recv_cb(void *cb)
{
	int r;

	vPortETSIntrLock();
	r = register_ieee80211_rfid_locp_recv_cb(cb);
	vPortETSIntrUnlock();
	return r;
}

void
esp_wifi_unregister_rfid_locp_recv_cb(void)
{
	vPortETSIntrLock();
	unregister_ieee80211_rfid_locp_recv_cb();
	vPortETSIntrUnlock();
}

void
esp_wifi_rfid_locp_recv_open(void)
{
	vPortETSIntrLock();
	(void)ieee80211_rfid_locp_recv_open();
	vPortETSIntrUnlock();
}

void
esp_wifi_rfid_locp_recv_close(void)
{
	vPortETSIntrLock();
	ieee80211_rfid_locp_recv_close();
	vPortETSIntrUnlock();
}
