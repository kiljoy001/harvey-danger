include "sys.m";
include "draw.m";

Panel: module
{
	PATH:	con "$Panel";

	open:		fn(w, h: int): int;
	close:		fn();
	size:		fn(): (int, int);
	fill:		fn(r: Draw->Rect, c: int);
	rect:		fn(r: Draw->Rect, c, width: int);
	line:		fn(p0, p1: Draw->Point, c, width: int);
	text:		fn(p: Draw->Point, s: string, style, c: int);
	textwidth:	fn(s: string, style: int): int;
	flush:		fn(r: Draw->Rect);
};
