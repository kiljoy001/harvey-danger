/*
 * Pure MIP packet parser for the MMS-449 (M4HP firmware).
 * No kernel or libc dependencies: the host test and the arm32 kernel
 * compile the same source.
 */
#ifndef HARVEY_MIPTOUCH_H
#define HARVEY_MIPTOUCH_H

typedef struct MipEvent MipEvent;
struct MipEvent {
	int	id;		/* 0..15, -1 for a touchkey */
	int	x, y;		/* 0..1023, 0..599 */
	int	down;		/* press/move = 1, release = 0 */
	int	key;		/* key number 1.., -1 for a finger */
	int	major;
	int	pressure;
};

typedef struct MipPacket MipPacket;
struct MipPacket {
	int	alert;		/* 0 touch, 1 ESD, 2 wake */
	int	nevent;
	MipEvent ev[24];
};

enum {
	MipMaxslot = 16,
	Mipeventsize = 6,
};

int	mip_parse(const unsigned char *buf, int n, int event_size, MipPacket *p);

/* touchfs.c: inject one decoded touch into #t and #m. */
void	touchinject(int id, int x, int y, int down);
void	touchdiag(void);
void	touchpoll(int haveTouch, int esize);

#endif
