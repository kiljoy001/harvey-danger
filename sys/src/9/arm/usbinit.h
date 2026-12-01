#ifndef HARVEY_USBINIT_H
#define HARVEY_USBINIT_H

/*
 * Pure device-mode core-init sequence for the DWC OTG, mirroring
 * doc/boards/goyave/usb-core-init.md rows 1-11.  Offsets and bits are
 * from dwc_otg_regs.h (struct comments at :71-150, :1070-1135,
 * :1465-1522, :1787-1798) and the bit unions (:232-430, :1138-1230,
 * :1529-1621, :1650-1685).  No hardware access lives here.
 *
 * Runtime gaps kept out of the fixed table: GHWCFG2 architecture selects
 * the GAHBCFG branch (slave param), the EP counts come from GHWCFG
 * (nin/nout), and the GINTMSK branches depend on DMA/multiple-FIFO/
 * multiproc.  The default sequence is slave, single FIFO, non-multiproc,
 * EP0-only; callers pass the probe's values where the table has a gap.
 */

enum {
	UsbInitReadCheck = 0,	/* (rd(reg) & mask) == val */
	UsbInitWrite,		/* wr(reg, val) */
	UsbInitOr,		/* wr(reg, rd(reg) | val) */
	UsbInitAnd,		/* wr(reg, rd(reg) & ~val) */
	UsbInitPollSet,		/* wait (rd(reg) & mask) == mask */
	UsbInitPollZero,	/* wait (rd(reg) & mask) == 0 */
	UsbInitDelay,		/* delay val microseconds */
};

/* DWC register offsets, dwc_otg_regs.h:71-150,1070-1135,1465-1522,
 * 1787-1798.  DTXFIZ4 is the FIFO-4 size register at 104h+(4-1)*4. */
enum {
	UsbRegGahbcfg	= 0x008,
	UsbRegGusbcfg	= 0x00c,
	UsbRegGrstctl	= 0x010,
	UsbRegGintsts	= 0x014,
	UsbRegGintmsk	= 0x018,
	UsbRegGrxstsp	= 0x020,	/* GRXSTSP read&pop, dwc_otg_regs.h:97-98 */
	UsbRegGrxfsiz	= 0x024,
	UsbRegGnptxfsiz	= 0x028,
	UsbRegGsnpsid	= 0x040,
	UsbRegDtxfiz4	= 0x110,
	UsbRegDataFifo0	= 0x1000,	/* DWC_OTG_DATA_FIFO_OFFSET, dwc_otg_cil.h:842 */
	UsbRegDcfg	= 0x800,
	UsbRegDctl	= 0x804,
	UsbRegDiepmsk	= 0x810,
	UsbRegDoepmsk	= 0x814,
	UsbRegDaint	= 0x818,
	UsbRegDaintmsk	= 0x81c,
	UsbRegDiepctl0	= 0x900,
	UsbRegDiepint0	= 0x908,
	UsbRegDieptsiz0	= 0x910,
	UsbRegDiepdma0	= 0x914,
	UsbRegDoepctl0	= 0xb00,
	UsbRegDoepint0	= 0xb08,
	UsbRegDoeptsiz0	= 0xb10,
	UsbRegDoepdma0	= 0xb14,
	UsbRegPcgcctl	= 0xe00,
};

/* Bit values used by the sequence (vendor unions cited in the header). */
enum {
	UsbGusbPhyIf	= 1 << 3,	/* GUSBCFG.phyif, :267-306 */
	UsbGusbUlpiSel	= 1 << 4,	/* GUSBCFG.ulpi_utmi_sel */
	UsbGrstCsftRst	= 1 << 0,	/* GRSTCTL.csftrst, :307-430 */
	UsbGrstIntknq	= 1 << 3,
	UsbGrstRxfflsh	= 1 << 4,
	UsbGrstTxfflsh	= 1 << 5,
	UsbGrstAhbIdle	= 1u << 31,
	UsbGrstTxAll	= (0x10 << 6) | UsbGrstTxfflsh,
	UsbGahbIncr4Dma	= (3 << 1) | (1 << 5),	/* INCR4 + DMAEnable */
	UsbGahbGlblIntr	= 1 << 0,	/* GAHBCFG.glblintrmsk, :237; cil.c:331-338 */
	UsbGintRxFlvl	= 1 << 4,	/* GINTSTS/GINTMSK.rxstsqlvl, :440,486 */
	UsbGintUsbReset	= 1 << 12,	/* GINTSTS.usbreset, :471-510 */
	UsbGintEnumDone	= 1 << 13,	/* GINTSTS.enumdone */
	UsbGintInEp	= 1 << 18,	/* GINTSTS.inepint */
	UsbGintOutEp	= 1 << 19,	/* GINTSTS.outepintr */
	UsbDctlSftDiscon = 1 << 1,	/* DCTL.sftdiscon, :1177-1230 */
	UsbDiepTxFiFoUnder = 1 << 8,	/* DIEPMSK.txfifoundrn, :1230-1290 */
	UsbDoeptsiz0	= (3u << 29) | (1u << 19) | 24,
	UsbDoepctl0Arm	= (1u << 31) | (1u << 27),	/* EPena | SNAK */
	UsbGintmskDev	= 0xd01e3c16,	/* common | device, slave/single */
};

typedef struct UsbInitOp UsbInitOp;
struct UsbInitOp {
	int op;
	unsigned reg;
	unsigned val;
	unsigned mask;
};

/*
 * Fill ops with the fixed sequence.  highspeed selects DCFG.DevSpd
 * (0 = HS, 1 = HS PHY at FS); slave selects the GAHBCFG branch (and the
 * GINTMSK rxstsqlvl bit); nin/nout are the data-EP counts from GHWCFG
 * (0 means EP0 only).  snpsid gates the 2.94a DCTL.SftDiscon clear.
 * Returns the number of ops, or -1 if max is too small.
 */
int	usbinit_seq(UsbInitOp *, int max, int highspeed, int slave,
		unsigned snpsid, int nin, int nout);

typedef struct UsbInitBus UsbInitBus;
struct UsbInitBus {
	unsigned (*rd)(void *, unsigned);
	void (*wr)(void *, unsigned, unsigned);
	void (*delay)(void *, unsigned);
	void *aux;
};

/* Run the sequence against a bus.  Returns 0, or -1 on a failed check,
 * an unresponsive poll (10000 tries), or a malformed op. */
int	usbinit_run(UsbInitOp *, int n, UsbInitBus *);

#endif
