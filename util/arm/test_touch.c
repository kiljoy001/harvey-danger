#include <stdio.h>
#include <string.h>
#include "touch.h"

typedef struct Expected Expected;
struct Expected {
	int	id, x, y, down, key, major, pressure;
};

typedef struct Case Case;
struct Case {
	char *name;
	unsigned char buf[32];
	int	n;
	int	alert;
	int	nevent;
	Expected ev[3];
	int esize;
};

static Case cases[] = {
	{
		"press slot 1",
		{0x06, 0xC1, 0x21, 0x23, 0x34, 0x0A, 0x14},
		7, 0, 1,
		{{0, 0x123, 0x234, 1, -1, 10, 20}},
	},
	{
		"move slot 1",
		{0x06, 0xC1, 0x21, 0x45, 0x56, 0x0B, 0x15},
		7, 0, 1,
		{{0, 0x145, 0x256, 1, -1, 11, 21}},
	},
	{
		"release slot 1",
		{0x06, 0x41, 0x21, 0x45, 0x56, 0x00, 0x00},
		7, 0, 1,
		{{0, 0x145, 0x256, 0, -1, 0, 0}},
	},
	{
		"key press 1",
		{0x06, 0x81, 0x00, 0x00, 0x00, 0x00, 0x05},
		7, 0, 1,
		{{-1, 0, 0, 1, 1, 0, 5}},
	},
	{
		"key release 1",
		{0x06, 0x01, 0x00, 0x00, 0x00, 0x00, 0x05},
		7, 0, 1,
		{{-1, 0, 0, 0, 1, 0, 5}},
	},
	{
		"two slots press",
		{0x0C, 0xC1, 0x21, 0x23, 0x34, 0x0A, 0x14,
		 0xC2, 0x43, 0x45, 0x56, 0x0B, 0x15},
		13, 0, 2,
		{{0, 0x123, 0x234, 1, -1, 10, 20},
		 {1, 0x345, 0x456, 1, -1, 11, 21}},
	},
	{
		"two slots release",
		{0x0C, 0x41, 0x21, 0x23, 0x34, 0x00, 0x00,
		 0x42, 0x43, 0x45, 0x56, 0x00, 0x00},
		13, 0, 2,
		{{0, 0x123, 0x234, 0, -1, 0, 0},
		 {1, 0x345, 0x456, 0, -1, 0, 0}},
	},
	{
		"alert ESD",
		{0x86, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00},
		7, 1, 0,
		{{0}},
	},
	{
		"alert wake",
		{0x86, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00},
		7, 2, 0,
		{{0}},
	},
	{
		"8-byte press",
		{0x08, 0xC1, 0x21, 0x23, 0x34, 0x14, 0x0A, 0x0B, 0x0C},
		9, 0, 1,
		{{0, 0x123, 0x234, 1, -1, 0x0B, 0x14}}, 8,
	},
	{
		"8-byte release",
		{0x08, 0x41, 0x21, 0x23, 0x34, 0x00, 0x00, 0x00, 0x00},
		9, 0, 1,
		{{0, 0x123, 0x234, 0, -1, 0, 0}}, 8,
	},
	{
		"8-byte key press",
		{0x08, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
		9, 0, 1,
		{{-1, 0, 0, 1, 1, 0, 0}}, 8,
	},
	{
		"high x/y bits",
		{0x06, 0xC1, 0xF3, 0x45, 0x56, 0x0A, 0x14},
		7, 0, 1,
		{{0, 0x345, 0xF56, 1, -1, 10, 20}},
	},
	{
		"reject slot 0",
		{0x06, 0xC0, 0x21, 0x23, 0x34, 0x0A, 0x14},
		7, -1, 0,
		{{0}},
	},
	{
		"reject size 3",
		{0x03, 0xC1, 0x21},
		3, -1, 0,
		{{0}},
	},
	{
		"reject short size 12",
		{0x0C, 0xC1, 0x21, 0x23, 0x34, 0x0A, 0x14},
		7, -1, 0,
		{{0}},
	},
};

int
main(void)
{
	int i, j, failures;

	failures = 0;
	for(i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++){
		Case *c = &cases[i];
		MipPacket p;
		int r;

		r = mip_parse(c->buf, c->n, c->esize ? c->esize : 6, &p);
		if(c->alert < 0){
			if(r == -1)
				continue;
			printf("FAIL %-20s expected reject, got %d events alert %d\n",
				c->name, r == 0 ? p.nevent : r, p.alert);
			failures++;
			continue;
		}
		if(r != 0){
			printf("FAIL %-20s parse returned %d\n", c->name, r);
			failures++;
			continue;
		}
		if(p.alert != c->alert || p.nevent != c->nevent){
			printf("FAIL %-20s alert %d/%d events %d/%d\n",
				c->name, p.alert, c->alert, p.nevent, c->nevent);
			failures++;
			continue;
		}
		for(j = 0; j < c->nevent; j++){
			MipEvent *e = &p.ev[j];
			Expected *x = &c->ev[j];
			if(e->id != x->id || e->x != x->x || e->y != x->y ||
			   e->down != x->down || e->key != x->key ||
			   e->major != x->major || e->pressure != x->pressure){
				printf("FAIL %-20s event %d: got id %d x %#x y %#x down %d key %d major %d pressure %d\n",
					c->name, j, e->id, e->x, e->y, e->down,
					e->key, e->major, e->pressure);
				failures++;
			}
		}
	}
	if(failures)
		printf("%d parser case(s) FAILED\n", failures);
	else
		printf("all %d parser cases PASS\n",
			(int)(sizeof cases / sizeof cases[0]));
	return failures != 0;
}
