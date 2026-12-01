#ifndef _DOM_H_
#define _DOM_H_

/*
 * IL-shaped framing for the page channel.
 *
 * One duplex pipe carries two independent message streams.  Each
 * message is one 18-byte IL header, big-endian, followed by a
 * type-specific payload.  The header's type byte is the message
 * letter; there is no second opcode.
 *
 * The pipe is reliable and ordered, so IL's retransmission is not
 * used.  The sequence, ack and credit fields are: they detect a
 * truncated frame and keep a producer from overrunning a slow
 * codec.  Credit is the cumulative number of payload bytes the
 * receiver has consumed.
 *
 * This is IL-shaped framing, not IL over IP.  The ports are
 * reserved (zero) and there is no query/state handshake; a sync
 * message carries the version and the initial credit.
 */

enum {
	DomHdr		= 18,
	DomMax		= 65535,
	DomVersion	= 1,
	DomWindow	= 16,
	DomCredit	= 64*1024,

	DomFlow		= 0x80,	/* sync: peer may use read credits */
	DomMore		= 0x01,	/* payload continues in the next message */
	DomReply	= 0x02,
	DomCoalesce	= 0x04,	/* safe to drop under pressure */
	DomUrgent	= 0x08,
};

/* message types: the header's type byte */
enum {
	DomSync		= 'S',
	DomAck		= 'K',
	DomClose	= 'C',
	DomError	= 'X',

	DomCreate	= 'c',
	DomText		= 't',
	DomAttr		= 'a',
	DomAttrDel	= 'A',
	DomAppend	= 'n',
	DomRemove	= 'r',
	DomListen	= 'e',
	DomUnlisten	= 'u',
	DomQuery	= 'q',
	DomReplyMsg	= 'Q',
	DomEvent	= 'E',
	DomMutate	= 'M',
	DomResize	= 'R',
	DomLoad		= 'L',

	DomImage	= 'B',
	DomDraw		= 'D',
	DomFill		= 'F',
	DomTextDraw	= 'T',
	DomPresent	= 'P',
};

#define Domget2(p)	((uint)((p)[0])<<8 | (uint)((p)[1]))
#define Domget4(p)	((ulong)((p)[0])<<24 | (ulong)((p)[1])<<16 | \
			 (ulong)((p)[2])<<8 | (ulong)((p)[3]))
#define Domput2(p, v)	((p)[0] = (uchar)((v)>>8), (p)[1] = (uchar)(v))
#define Domput4(p, v)	((p)[0] = (uchar)((v)>>24), (p)[1] = (uchar)((v)>>16), \
			 (p)[2] = (uchar)((v)>>8), (p)[3] = (uchar)(v))

#define Domlen(h)	Domget2((uchar*)(h)+2)
#define Domtype(h)	((h)[4])
#define Domspec(h)	((h)[5])
#define Domid(h)	Domget4((uchar*)(h)+10)
#define Domack(h)	Domget4((uchar*)(h)+14)

uint	domcksum(uchar*, int);
int	domcheck(uchar*, int);
void	domseal(uchar*, int);

#endif
