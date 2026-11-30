#ifndef HARVEY_ARM64_RKIOMMU_H
#define HARVEY_ARM64_RKIOMMU_H

#include <u.h>
#include "fdt.h"

/*
 * Rockchip IOMMU v2 (RK3568).
 *
 * Two-level table:
 *   1024 directory entries -> 1024 page-table entries -> 4 KiB pages
 * This covers 4 GiB of IOVA.  PTEs carry a 40-bit physical address, so
 * pages from the RK3566's high DRAM bank can be mapped into the VOP's
 * 32-bit IOVA space.
 */

typedef struct Rkdomain Rkdomain;
typedef struct Rkiommu Rkiommu;

enum {
	RkiommuDtes = 1024,
	RkiommuPtes = 1024,
	RkiommuPagesz = 4096,
	RkiommuDteshift = 22,
	RkiommuPteshift = 12,
	RkiommuDtemask = 0x3ff,
	RkiommuPtemask = 0x3ff,
	Maxrkiommu = 8,
};

struct Rkdomain {
	Lock l;
	u32 *dt;
	u64 dtpa;
	u32 *pt[RkiommuDtes];
	u64 ptpa[RkiommuDtes];
};

struct Rkiommu {
	char name[32];
	u64 base[2];
	u32 size[2];
	int nbase;
	u32 irq;
	Rkdomain *dom;
	int enabled;
	int revoked;		/* faulted: tables emptied, unit left on */
	int watching;		/* fault interrupt has a handler */
	u32 faults;
	u64 lastfault;
};

Rkiommu *rkiommuinit(Fdtinfo *);
Rkiommu *rkiommubybase(u64);
Rkdomain *rkiommudomain(void);
void rkiommudomainfree(Rkdomain *);
int rkiommuattach(Rkiommu *, Rkdomain *);
void rkiommuwatch(Rkiommu *);
void rkiommudetach(Rkiommu *);
int rkiommuenable(Rkiommu *);
int rkiommudisable(Rkiommu *);
int rkiommumap(Rkiommu *, u64 iova, u64 pa, usize size, int writable);
int rkiommuunmap(Rkiommu *, u64 iova, usize size);
void rkiommuzap(Rkiommu *, u64 iova, usize size);
void rkiommurevoke(Rkiommu *);
void rkiommumask(Rkiommu *);
int rkiommureset(Rkiommu *);
u64 rkiommufault(Rkiommu *, int ack);
int rkiommuptest(void);

/*
 * Called from the fault interrupt with the unit's fault address.  Returns
 * nonzero when a claim owns the unit and the fault was handled by revoking
 * it; the interrupt then leaves the access stalled.  A zero return (or no
 * hook) means nobody owns the unit -- the kernel's own VOP2, say -- and the
 * fault is acknowledged so the master retries.
 */
extern int (*rkiommufaulthook)(Rkiommu *, u64);

#endif
