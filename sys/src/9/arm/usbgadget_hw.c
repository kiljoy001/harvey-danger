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

		cn = usbenum_connect_seq(c, nelem(c));
		if(usbinit_run(c, cn, &bus) == 0)
			print("usb: gadget connected, EP0 armed\n");
		else
			print("usb: gadget connect failed\n");

		/* Kernel self-test of the EP0 handler (no FIFO/IRQ yet). */
		{
			UsbEp0 e;
			unsigned char pkt[8] = { 0x80, 6, 0x00, 0x01,
				0, 0, 64, 0 };
			unsigned char b[64];
			int k;

			usbep0_init(&e, 1);
			if(usbep0_setup(&e, pkt, 8) == 0 &&
			   (k = usbep0_in(&e, b, sizeof b)) > 0)
				print("usb: ep0 selftest device %d bytes state %d\n",
					k, usbep0_state(&e));
			else
				print("usb: ep0 selftest failed\n");
		}
	}
#else
	print("usb: gadget no-connect (SftDiscon=1)\n");
#endif
	splx(pl);
}
#endif
