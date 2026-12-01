/*
 * Goyave USB gadget bring-up self-test (ARM32USBGADGET).
 *
 * Vendor order, doc/boards/goyave/usb-gadget-bringup.md:
 *   power/clock/reset/PHY tune (usb_hw.c:243-263) ->
 *   core init (dwc_otg_cil.c:1235-1265,1646-1978) ->
 *   DCTL.SftDiscon=1 (no connect) ->
 *   fake SET_CONFIGURATION: FIFO 4/5 + DEPCTL (dwc_otg_pcd.c:1482-1608,
 *   dwc_otg_cil.c:3268-3292).
 * Nothing appears on the host; the core is left disconnected.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "hwguard.h"
#include "usbpower.h"
#include "usbbringup.h"
#include "usbinit.h"
#include "usbenum.h"
#include "usbep0.h"
#include "usbgrx.h"
#include "usbgadget.h"

#ifdef BOARD_GOYAVE
enum {
	AnaBase		= 0x40038800,
	AonBase		= 0x402e0000,
	AhbBase		= 0x20d00000,
	ApbBase		= 0x71300000,
	OtgBase		= 0x20200000,
	AdiBase		= 0x40030000,
	AdiRdCmd	= 0x24,
	AdiRdData	= 0x28,
	AdiBusy		= 1u << 31,
};

static u32
usbbankbase(int bank)
{
	switch(bank){
	case UsbBankAna:	return AnaBase;
	case UsbBankAon:	return AonBase;
	case UsbBankAhb:	return AhbBase;
	case UsbBankApb:	return ApbBase;
	}
	return 0;
}

/* adi.c:163-192: ANA registers are read through the ADI command. */
static int
anard(u32 pa, u32 *vp)
{
	u32 v;
	int i;

	hwwr(AdiBase + AdiRdCmd, pa, "usb");
	for(i = 0; i < 2000; i++){
		v = hwrd(AdiBase + AdiRdData, "usb");
		if((v & AdiBusy) == 0){
			*vp = v & 0xffff;
			return 0;
		}
		microdelay(1);
	}
	return -1;
}

static void
usbpowrun(UsbPowerOp *ops, int n)
{
	u32 a, v;
	int i;

	for(i = 0; i < n; i++){
		if(ops[i].op == UsbPowDelay){
			microdelay(ops[i].val);
			continue;
		}
		a = usbbankbase(ops[i].bank) + ops[i].off;
		if(ops[i].bank == UsbBankAna){
			if(anard(a, &v) < 0)
				v = 0;
		}else
			v = hwrd(a, "usb");
		switch(ops[i].op){
		case UsbPowSet:
			hwwr(a, v | ops[i].val, "usb");
			break;
		case UsbPowClear:
			hwwr(a, v & ~ops[i].val, "usb");
			break;
		case UsbPowWrite:
			hwwr(a, ops[i].val, "usb");
			break;
		}
	}
}

static unsigned
usbcore_rd(void *aux, unsigned off)
{
	USED(aux);
	return hwrd(OtgBase + off, "usb");
}

static void
usbcore_wr(void *aux, unsigned off, unsigned v)
{
	USED(aux);
	hwwr(OtgBase + off, v, "usb");
}

static void
usbcore_delay(void *aux, unsigned us)
{
	USED(aux);
	microdelay(us);
}

#ifdef ARM32USBNUM
/*
 * RxFLvl path: IRQ 87 = SCI_IRQ(55) (vendor-sc/mach/__irqs-sc8830.h:
 * 21,28,85).  The handler drains GRXSTSP in bounded batches, reads the
 * FIFO in 32-bit words, and hands each entry to the pure EP0 machine
 * (doc/boards/goyave/usb-rx-transport.md).
 */
enum {
	UsbGrxIrq	= 32 + 55,
	UsbGrxMaxPkt	= 64,	/* EP0 maxpacket, dwc_otg_pcd_if.h:49 */
	UsbGrxDrain	= 64,	/* bounded drain, vendor loop :320-330 */
};

static UsbInitBus usbbus;
static UsbEp0 usbgrxep;
static int usbgrxnsetup, usbgrxnout, usbgrxbad;

int
usbgrxid(void)
{
	return UsbGrxIrq;
}

int
usbgrxsetups(void)
{
	return usbgrxnsetup;
}

int
usbgrxouts(void)
{
	return usbgrxnout;
}

int
usbgrxerrs(void)
{
	return usbgrxbad;
}

static void
usbgrxgic(void)
{
	UsbGrxGicOp ops[8];
	int i, n;

	/* GICD ID 87, bank bit 23; same shape as timer.c:141-153. */
	n = usbgrx_gic_seq(ops, nelem(ops));
	for(i = 0; i < n; i++)
		*(volatile u32*)((u32)GICD + ops[i].off) = ops[i].val;
}

void
usbgrxirq(void)
{
	UsbInitOp a[16];
	UsbGrxStatus st;
	u32 w[UsbGrxMaxPkt/4];
	unsigned v, g, d;
	static int resetseen, enumseen;
	int i, k, n, nw, r;

	n = usbgrx_mask_seq(a, nelem(a));
	usbinit_run(a, n, &usbbus);

	for(i = 0; i < UsbGrxDrain; i++){
		v = hwrd(OtgBase + UsbRegGrxstsp, "usb");
		if(v == 0)
			break;
		usbgrx_decode(v, &st);
		if(st.bcnt > UsbGrxMaxPkt){
			usbgrxbad++;
			break;
		}
		nw = usbgrx_dwords(&st);
		if(nw < 0){
			usbgrxbad++;
			break;
		}
		for(k = 0; k < nw; k++)
			w[k] = hwrd(OtgBase + UsbRegDataFifo0, "usb");
		r = usbgrx_packet(&usbgrxep, &st, (uchar*)w, nw * 4);
		if(r == 1){
			usbgrxnsetup++;
			if(usbgrxnsetup == 1)
				print("usb: rx setup %d.%d v%#x l%#x\n",
					usbgrxep.setup.type,
					usbgrxep.setup.request,
					usbgrxep.setup.value,
					usbgrxep.setup.length);
		}else if(r == 2){
			usbgrxnout++;
			if(usbgrxnout == 1)
				print("usb: rx out %d bytes\n", st.bcnt);
		}else if(r < 0)
			usbgrxbad++;
	}

	n = usbgrx_unmask_seq(a, nelem(a));
	usbinit_run(a, n, &usbbus);

	/*
	 * Bus/endpoint events.  Vendor order is LSB-first, so the RxFLvl
	 * drain above runs before these (dwc_otg_pcd_intr.c:4560-4600).
	 */
	g = hwrd(OtgBase + UsbRegGintsts, "usb");
	if(g & UsbGintUsbReset){
		/* Reset re-arms the EP0 masks (dwc_otg_pcd_intr.c:904-1000). */
		n = usbgrx_reset_seq(a, nelem(a));
		usbinit_run(a, n, &usbbus);
		usbep0_init(&usbgrxep, 1);
		if(!resetseen++)
			print("usb: bus reset, EP0 masks armed\n");
	}
	if(g & UsbGintEnumDone){
		/* Enumeration done re-arms EP0 OUT (dwc_otg_pcd_intr.c:
		 * 1043-1064). */
		n = usbenum_connect_seq(a, nelem(a));
		usbinit_run(a, n, &usbbus);
		if(!enumseen++)
			print("usb: enum done, EP0 armed\n");
	}
	if(g & UsbGintOutEp){
		/* EP0 OUT complete: clear DOEPINT0 by write-1 and finish
		 * the status phase (dwc_otg_pcd_intr.c:3865-3872,
		 * 3956-3960, 3283-3300). */
		d = hwrd(OtgBase + UsbRegDoepint0, "usb");
		if(d != 0){
			hwwr(OtgBase + UsbRegDoepint0, d, "usb");
			if((d & 1) && usbep0_state(&usbgrxep) ==
			   UsbEp0StatusOut)
				usbep0_out(&usbgrxep, nil, 0);
		}
	}
	if(g != 0)
		hwwr(OtgBase + UsbRegGintsts, g, "usb");
}
#endif

void
usbgadgetstart(void)
{
	UsbPowerOp p[16];
	UsbInitOp o[80];
	UsbInitBus bus;
	UsbGadget g;
	Mpl pl;
	int n;
	u32 snpsid;

	pl = splhi();
	print("usb: gadget bring-up\n");

	n = usbpower_seq(p, nelem(p));
	usbpowrun(p, n);

	snpsid = hwrd(OtgBase + UsbRegGsnpsid, "usb");
	print("usb: gadget snpsid 0x%08x\n", snpsid);

	bus.rd = usbcore_rd;
	bus.wr = usbcore_wr;
	bus.delay = usbcore_delay;
	bus.aux = nil;
#ifdef ARM32USBNUM
	usbbus = bus;
#endif

	/* Slave path (vendor-supported) and the fixed gadget's EP0..EP2. */
	n = usbinit_seq(o, nelem(o), 1, 1, snpsid, 2, 2);
	if(usbinit_run(o, n, &bus) < 0){
		print("usb: gadget core init stopped\n");
		splx(pl);
		return;
	}

	/* No connect: the vendor clears SftDiscon at the end of core init. */
	{
		UsbInitOp d = { UsbInitOr, UsbRegDctl, UsbDctlSftDiscon, 0 };

		usbinit_run(&d, 1, &bus);
	}

	/* Fake SET_CONFIGURATION so the FIFO/DEPCTL stage is exercised. */
	memset(&g, 0, sizeof g);
	g.configured = UsbConfigValue;
	g.highspeed = 1;
	n = usbenum_config_ops(&g, o, nelem(o));
	if(n < 0)
		print("usb: gadget ep config skipped\n");
	else{
		usbinit_run(o, n, &bus);
		print("usb: gadget ep0..2 armed, FIFO 4/5\n");
	}

#ifdef ARM32USBNUM
	{
		UsbInitOp c[8];
		int cn;

		/* RX path before connect: EP0 state, GIC 87, then the
		 * GAHBCFG global interrupt gate (dwc_otg_cil.c:331-338;
		 * dwc_otg_pcd_linux.c:1119-1123). */
		usbep0_init(&usbgrxep, 1);
		usbgrxgic();
		{
			UsbInitOp gi = { UsbInitOr, UsbRegGahbcfg,
				UsbGahbGlblIntr, 0 };

			usbinit_run(&gi, 1, &usbbus);
		}

		cn = usbenum_connect_seq(c, nelem(c));
		if(usbinit_run(c, cn, &usbbus) == 0)
			print("usb: gadget connected, EP0 armed, rx irq %d\n",
				UsbGrxIrq);
		else
			print("usb: gadget connect failed\n");
		print("usb: rx gintmsk %#x gahbcfg %#x\n",
			hwrd(OtgBase + UsbRegGintmsk, "usb"),
			hwrd(OtgBase + UsbRegGahbcfg, "usb"));
	}
#else
	print("usb: gadget no-connect (SftDiscon=1)\n");
#endif
	splx(pl);
}
#endif
