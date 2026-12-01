/*
 * net80211_host.h - Host-test seam for the libnet80211 leaf objects
 * (B43).  Only included with -DNET80211_HOST_TEST.
 */
#ifndef NET80211_HOST_H
#define NET80211_HOST_H

#include <stdint.h>

uint32_t *net80211_host_reg(uint32_t addr);
void vPortETSIntrLock(void);
void vPortETSIntrUnlock(void);
void *esf_buf_alloc(void *data, uint32_t type, uint32_t len);

#endif /* NET80211_HOST_H */
