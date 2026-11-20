#!/usr/bin/env python3
"""Generate canonic 32-bit Dis structs and frame thunks.

The interpreter calls a `$Sys` builtin with the caller's frame, and a
frame built from a 32-bit module has 32-bit reference slots.  The C
implementation of the builtin expects the host layout, where a pointer
is eight bytes.  Both layouts come from the same `runt.h`: this script
reads the host one, emits a canonic copy (`Ref32` slots), and emits one
thunk per builtin that converts a canonic frame into a host frame, calls
the real function, and converts the results back.

Out-parameters are the only place that needs care:

  * WORD*/LONG* point at a word/64-bit slot in the frame; the host
    pointer is the canonic address converted with R2P, and the callee's
    store lands in the right place.
  * T** points at a reference slot, so the callee gets a pointer to a
    host temporary and the result is written back as a Ref32.
  * a struct{...}* result (stat, dirread, tokenize, dial, ...) is a
    tuple in the frame; the callee gets a host tuple temporary and the
    fields are converted back.

Usage: gen_thunks.py RUNT_H SYSMOD_H OUTDIR
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

PRIM = {"WORD", "UWORD", "LONG", "ULONG", "REAL", "SREAL", "SHORT",
        "uchar", "char", "BYTE"}
BYVAL = {"Sys_Dir", "Sys_Qid", "Sys_Connection"}


def cname(t: str) -> str:
    return "C_" + t


def parse_one(stmt: str):
    stmt = stmt.strip()
    if not stmt:
        return None
    if not stmt.endswith(";"):
        stmt += ";"
    if stmt.startswith("struct{") or stmt.startswith("struct {"):
        i = stmt.index("{")
        j = stmt.rindex("}")
        inner = stmt[i + 1:j]
        rest = stmt[j + 1:].strip()
        m = re.match(r"(\*+)\s*(\w+)\s*;$", rest)
        if not m:
            raise SystemExit("cannot parse member: " + stmt)
        members = []
        for piece in inner.split(";"):
            pm = parse_one(piece)
            if pm is not None:
                members.append(pm)
        return {"kind": "anon", "stars": len(m.group(1)), "name": m.group(2),
                "inner": members, "type": None, "array": None}
    m = re.match(r"([A-Za-z_]\w*)\s*(\*+)?\s*(\w+)\s*(\[[^\]]*\])?;$",
                 stmt)
    if not m:
        raise SystemExit("cannot parse member: " + stmt)
    t, stars, name, arr = m.group(1), m.group(2) or "", m.group(3), m.group(4)
    return {"kind": "ptr" if stars else "val", "type": t,
            "stars": len(stars), "name": name, "array": arr, "inner": None}


def parse_members(body: str):
    out = []
    for line in body.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        m = parse_one(line)
        if m is not None:
            out.append(m)
    return out


def canon_member(m) -> str:
    if m["kind"] == "anon":
        return f"\tRef32\t{m['name']};"
    if m["stars"]:
        return f"\tRef32\t{m['name']};"
    t = cname(m["type"]) if m["type"] in BYVAL else m["type"]
    return f"\t{t}\t{m['name']}{m['array'] or ''};"


def conv_in(dst: str, src: str, m) -> list[str]:
    if m["array"]:
        return [f"\tmemmove(&{dst}, &{src}, sizeof {dst});"]
    if m["stars"] == 1:
        return [f"\t{dst} = ({m['type']}*)rp({src});"]
    if m["stars"] == 2:
        return [f"\t{dst} = &tmp_{m['name']};"]
    if m["type"] in PRIM:
        return [f"\t{dst} = {src};"]
    if m["type"] == "Sys_Dir":
        return [f"\tcvt_dir(&{dst}, &{src});"]
    if m["type"] == "Sys_Connection":
        return [f"\tcvt_conn(&{dst}, &{src});"]
    if m["type"] == "Sys_Qid":
        return [f"\tmemmove(&{dst}, &{src}, sizeof {dst});"]
    raise SystemExit("conv_in: unhandled " + str(m))


def conv_out(dst: str, src: str, m) -> list[str]:
    if m["array"]:
        return [f"\tmemmove(&{dst}, &{src}, sizeof {src});"]
    if m["stars"] == 1:
        return [f"\t{dst} = pr({src});"]
    if m["type"] in PRIM:
        return [f"\t{dst} = {src};"]
    if m["type"] == "Sys_Dir":
        return [f"\tcvt_dirback(&{dst}, &{src});"]
    if m["type"] == "Sys_Connection":
        return [f"\tcvt_connback(&{dst}, &{src});"]
    if m["type"] == "Sys_Qid":
        return [f"\tmemmove(&{dst}, &{src}, sizeof {src});"]
    raise SystemExit("conv_out: unhandled " + str(m))


def tuple_name(fname: str, mname: str) -> str:
    return f"C_tup_{fname[2:]}_{mname}"


HAND = r'''
/*
 * The module's nil reference is zero or Refnil (initmem); the runtime's
 * is H.  rp()/pr() are the only place that distinction is made.
 */
static void *
rp(Ref32 r)
{
	return (r == 0 || r == Refnil) ? (void*)H : R2P(r);
}

static Ref32
pr(void *p)
{
	return (p == H || p == nil) ? Refnil : P2R(p);
}

/*
 * Varargs builtins read the argument list that follows the format in
 * the frame.  There is no fixed frame size to copy, so these run on the
 * canonic frame directly; xprint reads 32-bit slots (runt.c).
 */
static int
th_fdchk(Sys_FD *fd)
{
	return fd == (Sys_FD*)H ? -1 : fd->fd;
}

/* A C string as a Dis String reference. */
static Ref32
sref(char *s)
{
	return s == nil ? 0 : P2R(c2string(s, strlen(s)));
}

/* libc's Dir (from kdirread) to the canonic Sys_Dir. */
static void
cvt_libdir(C_Sys_Dir *c, Dir *d)
{
	c->name = sref(d->name);
	c->uid = sref(d->uid);
	c->gid = sref(d->gid);
	c->muid = sref(d->muid);
	c->qid.path = d->qid.path;
	c->qid.vers = d->qid.vers;
	c->qid.qtype = d->qid.type;
	c->mode = d->mode;
	c->atime = d->atime;
	c->mtime = d->mtime;
	c->length = d->length;
	c->dtype = d->type;
	c->dev = d->dev;
}

/*
 * dirread returns an array whose element type is canonic (the module
 * allocates it with the array opcodes), so it cannot use unpackdir()
 * into host Sys_Dirs.  Build the array with canonic elements.
 */
static Type *tdircanon;

static void
th_dirread(void *fp)
{
	C_F_Sys_dirread *c = fp;
	C_tup_Sys_dirread_ret *cr;
	Dir *b;
	Array *a;
	C_Sys_Dir *cd;
	Heap *h;
	int n, i;

	cr = (C_tup_Sys_dirread_ret*)R2P(c->ret);
	if(cr->t1 != 0 && cr->t1 != Refnil)
		destroy(R2P(cr->t1));
	cr->t0 = -1;
	cr->t1 = 0;
	release();
	n = kdirread(th_fdchk((Sys_FD*)rp(c->fd)), &b);
	acquire();
	if(n <= 0){
		cr->t0 = n;
		free(b);
		return;
	}
	if(tdircanon == nil){
		uchar map[] = {0xf0};
		tdircanon = dtype(freeheap, sizeof(C_Sys_Dir), map, 1);
	}
	h = nheap(sizeof(Array) + n*sizeof(C_Sys_Dir));
	h->t = &Tarray;
	Tarray.ref++;
	a = H2D(Array*, h);
	a->t = tdircanon;
	tdircanon->ref++;
	a->len = n;
	a->root = H;
	a->data = (uchar*)a + sizeof(Array);
	cd = (C_Sys_Dir*)a->data;
	for(i = 0; i < n; i++)
		cvt_libdir(&cd[i], b+i);
	cr->t0 = n;
	cr->t1 = P2R(a);
	free(b);
}

static void
th_print(void *fp)
{
	C_F_Sys_print *c = fp;
	int n;
	Prog *p;
	Chan *ch;
	char buf[1024], *b = buf;

	ch = up->env->fgrp->fd[1];
	if(ch == nil)
		return;
	p = currun();

	release();
	n = xprint(p, c, &c->vargs, (String*)rp(c->s), buf, sizeof(buf));
	if(n >= sizeof(buf)-UTFmax-2)
		n = bigxprint(p, c, &c->vargs, (String*)rp(c->s), &b, sizeof(buf));
	*(WORD*)R2P(c->ret) = kwrite(1, b, n);
	if(b != buf)
		free(b);
	acquire();
}

static void
th_fprint(void *fp)
{
	C_F_Sys_fprint *c = fp;
	int n;
	Prog *p;
	char buf[1024], *b = buf;

	p = currun();
	release();
	n = xprint(p, c, &c->vargs, (String*)rp(c->s), buf, sizeof(buf));
	if(n >= sizeof(buf)-UTFmax-2)
		n = bigxprint(p, c, &c->vargs, (String*)rp(c->s), &b, sizeof(buf));
	*(WORD*)R2P(c->ret) = kwrite(th_fdchk((Sys_FD*)R2P(c->fd)), b, n);
	if(b != buf)
		free(b);
	acquire();
}

static void
th_aprint(void *fp)
{
	C_F_Sys_aprint *c = fp;
	int n;
	char buf[256], *b = buf;
	Ref32 *r;

	n = xprint(currun(), c, &c->vargs, (String*)rp(c->s), buf, sizeof(buf));
	if(n >= sizeof(buf)-UTFmax-2)
		n = bigxprint(currun(), c, &c->vargs, (String*)rp(c->s), &b,
			sizeof(buf));
	r = (Ref32*)R2P(c->ret);
	destroy(rp(*r));
	*r = P2R(mem2array(b, n));
	if(b != buf)
		free(b);
}

static void
th_sprint(void *fp)
{
	C_F_Sys_sprint *c = fp;
	int n;
	char buf[256], *b = buf;
	String *s;

	n = xprint(currun(), c, &c->vargs, (String*)rp(c->s), buf, sizeof(buf));
	if(n >= sizeof(buf)-UTFmax-2)
		n = bigxprint(currun(), c, &c->vargs, (String*)rp(c->s), &b,
			sizeof(buf));
	b[n] = '\0';
	s = nil;
	retstr(b, &s);
	*(Ref32*)R2P(c->ret) = pr(s);
	if(b != buf)
		free(b);
}
'''


def main(argv: list[str]) -> None:
    runt_h, sysmod_h, outdir = Path(argv[1]), Path(argv[2]), Path(argv[3])
    text = runt_h.read_text()
    outdir.mkdir(parents=True, exist_ok=True)

    structs = {}
    for m in re.finditer(r"struct ([A-Za-z_]\w*)\n\{(.*?)\n\};", text, re.S):
        name = m.group(1)
        # Only the builtin frames and the types they embed by value are
        # needed; the other modules' structs (Draw, Crypt, ...) are not
        # linked and some of them use unions.
        if name.startswith("F_Sys_") or name in BYVAL:
            structs[name] = parse_members(m.group(2))

    # ---- canonical structs ----
    lines = ["/* generated by gen_thunks.py: 32-bit canonic layouts */", ""]
    for name in ("Sys_Qid", "Sys_Dir", "Sys_Connection"):
        if name not in structs:
            continue
        lines.append(f"typedef struct {cname(name)} {cname(name)};")
        lines.append(f"struct {cname(name)}\n{{")
        for mem in structs[name]:
            lines.append(canon_member(mem))
        lines.append("};\n")
    tuples = {}
    for name, mems in structs.items():
        if not name.startswith("F_Sys_"):
            continue
        lines.append(f"typedef struct C_{name} C_{name};")
        lines.append(f"struct C_{name}\n{{")
        for mem in mems:
            if mem["kind"] == "anon":
                tn = tuple_name(name, mem["name"])
                tuples[(name, mem["name"])] = tn
                lines.append(f"\tRef32\t{mem['name']};")
            else:
                lines.append(canon_member(mem))
        lines.append("};\n")
    for (fname, mname), tn in tuples.items():
        mem = next(m for m in structs[fname] if m["name"] == mname)
        lines.append(f"typedef struct {tn} {tn};")
        lines.append(f"struct {tn}\n{{")
        for im in mem["inner"]:
            lines.append(canon_member(im))
        lines.append("};\n")
    (outdir / "runt_canon.h").write_text("\n".join(lines) + "\n")

    # ---- thunks ----
    th = ['#include "dat.h"', '#include "fns.h"', '#include "error.h"',
          '#include "isa.h"', '#include "interp.h"', '#include "runt.h"',
          '#include "runt_canon.h"', '',
          'static void',
          'cvt_dir(Sys_Dir *d, C_Sys_Dir *c)',
          '{',
          '\td->name = (String*)R2P(c->name);',
          '\td->uid = (String*)R2P(c->uid);',
          '\td->gid = (String*)R2P(c->gid);',
          '\td->muid = (String*)R2P(c->muid);',
          '\td->qid.path = c->qid.path;',
          '\td->qid.vers = c->qid.vers;',
          '\td->qid.qtype = c->qid.qtype;',
          '\td->mode = c->mode;',
          '\td->atime = c->atime;',
          '\td->mtime = c->mtime;',
          '\td->length = c->length;',
          '\td->dtype = c->dtype;',
          '\td->dev = c->dev;',
          '}',
          '',
          'static void',
          'cvt_dirback(C_Sys_Dir *c, Sys_Dir *d)',
          '{',
          '\tc->name = P2R(d->name);',
          '\tc->uid = P2R(d->uid);',
          '\tc->gid = P2R(d->gid);',
          '\tc->muid = P2R(d->muid);',
          '\tc->qid.path = d->qid.path;',
          '\tc->qid.vers = d->qid.vers;',
          '\tc->qid.qtype = d->qid.qtype;',
          '\tc->mode = d->mode;',
          '\tc->atime = d->atime;',
          '\tc->mtime = d->mtime;',
          '\tc->length = d->length;',
          '\tc->dtype = d->dtype;',
          '\tc->dev = d->dev;',
          '}',
          '',
          'static void',
          'cvt_conn(Sys_Connection *d, C_Sys_Connection *c)',
          '{',
          '\td->dfd = (Sys_FD*)R2P(c->dfd);',
          '\td->cfd = (Sys_FD*)R2P(c->cfd);',
          '\td->dir = (String*)R2P(c->dir);',
          '}',
          '',
          'static void',
          'cvt_connback(C_Sys_Connection *c, Sys_Connection *d)',
          '{',
          '\tc->dfd = P2R(d->dfd);',
          '\tc->cfd = P2R(d->cfd);',
          '\tc->dir = P2R(d->dir);',
          '}',
          '',
          HAND]

    for name, mems in structs.items():
        if not name.startswith("F_Sys_"):
            continue
        base = name[len("F_Sys_"):]
        if base in ("print", "fprint", "aprint", "sprint", "dirread"):
            continue
        th.append(f"static void\nth_{base}(void *fp)\n{{")
        th.append(f"\tC_{name} *c = fp;")
        th.append(f"\t{name} f;")
        th.append("\tmemset(&f, 0, sizeof f);")
        for mem in mems:
            if mem["stars"] == 2 and mem["name"] != "ret":
                raise SystemExit(f"{name}: unsupported {mem['name']}**")
        # locals for T** returns and anon tuples
        for mem in mems:
            if mem["stars"] == 2:
                th.append(f"\t{mem['type']} *tmp_{mem['name']} = ({mem['type']}*)H;")
        for mem in mems:
            if mem["kind"] == "anon":
                th.append(f"\t__typeof__(*f.{mem['name']}) tmp_{mem['name']};")
                th.append(f"\tmemset(&tmp_{mem['name']}, 0, "
                          f"sizeof tmp_{mem['name']});")
        # inputs
        for mem in mems:
            n = mem["name"]
            if mem["kind"] == "anon":
                tn = tuple_name(name, n)
                th.append(f"\t{{ {tn} *cr = ({tn}*)R2P(c->{n});")
                for im in mem["inner"]:
                    if im["array"]:
                        th.extend(conv_in(f"tmp_{n}.{im['name']}",
                                          f"cr->{im['name']}", im))
                    elif im["stars"] or im["type"] in ("Sys_Dir",
                                                       "Sys_Connection"):
                        th.append(f"\tmemset(&tmp_{n}.{im['name']}, 0, "
                                  f"sizeof tmp_{n}.{im['name']});")
                    else:
                        th.extend(conv_in(f"tmp_{n}.{im['name']}",
                                          f"cr->{im['name']}", im))
                th.append("\t}")
                th.append(f"\tf.{n} = &tmp_{n};")
                continue
            th.extend(conv_in(f"f.{n}", f"c->{n}", mem))
        th.append(f"\t{name[2:]}(&f);")
        # outputs
        for mem in mems:
            n = mem["name"]
            if mem["stars"] == 2:
                th.append(f"\t*(Ref32*)R2P(c->{n}) = pr(tmp_{n});")
            elif mem["kind"] == "anon":
                tn = tuple_name(name, n)
                th.append(f"\t{{ {tn} *cr = ({tn}*)R2P(c->{n});")
                for im in mem["inner"]:
                    th.extend(conv_out(f"cr->{im['name']}",
                                       f"tmp_{n}.{im['name']}", im))
                th.append("\t}")
        th.append("}\n")

    # ---- table, keeping the canonic sizes and maps ----
    entries = re.findall(
        r'^\s*"([^"]+)",(0x[0-9a-fA-F]+|\d+),(\w+),(\d+),(\d+),\{([^}]*)\},',
        sysmod_h.read_text(), re.M)
    if not entries:
        raise SystemExit("no entries in " + str(sysmod_h))
    th.append("typedef struct{char *name; long sig; void (*fn)(void*); "
              "int size; int np; uchar map[16];} Runtab;")
    th.append("Runtab SysmodtabCanon[] = {")
    for name, sig, fn, size, np, mp in entries:
        th.append(f'\t"{name}",{sig},th_{name},{size},{np},{{{mp}}},')
    th.append("\t0\n};")
    (outdir / "thunks.c").write_text("\n".join(th) + "\n")
    print(f"thunks.c: {len(entries)} builtins, runt_canon.h")


if __name__ == "__main__":
    main(sys.argv)
