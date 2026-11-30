# draw9 on Harvey: /dev/draw from hellatablet's stack

Harvey's display is a bare framebuffer: `#V/display/data` is one linear
XRGB8888 buffer, and anything that draws writes pixels itself.  What the
tablet already has is the other half -- a Plan 9 draw server with a CPU
reference target and a GPU target, `hellatablet`'s draw9 -- and the point
of this port is to land *that* stack, GPU path included, on Harvey
instead of inventing a second drawing layer.  `$Panel`
(`util/arm64/emu/panel.m`) is dropped; if the port turns out to need a
small in-VM API it will be a front end to this server, not a rival.

Sources are read from `hellatablet` at `704b1c0`, exported read-only at
`.ref/hellatablet-704b1c0`; nothing outside this repository is read.

## What the stack is

| file | lines | what it does | platform-free? |
|---|---|---|---|
| `src/draw9.h` | 204 | wire constants (`D9_RGBA32`, the Porter-Duff ops, the command bytes), `D9Point`/`D9Rect`, `D9Conn`, the `D9Target` callbacks, the message builders | yes (only `<stdint.h>`) |
| `src/draw9.c` | 912 | the codec: `d9_exec` (`draw9.c:130`) validates one batch and dispatches each message to the target; encoders for clients and tests | yes (`stdlib`, `string`) |
| `src/draw9mem.c` | 736 | the CPU reference target over `0xRRGGBBAA` images (`d9mem_new` `:676`, `d9mem_target` `:711`): alloc/free/clip, `draw` with source and mask, `SoverD`/`S`/`D`/`Clear`, self-copy, lines, polygons, even-odd and nonzero fill, axis-aligned ellipses, fonts and strings, `y` upload | yes (`stdlib`, `string`) |
| `src/draw9c.c` | 398 | the client: batches messages and flushes them to any `write(ctx,data,n)` sink; keeps glyph widths so text measures without a round trip | yes (`stdlib`, `string`) |
| `src/draw9d.c` | 773 | the display server: a listener per client, a hello frame, a control socket (`list`, `geom`, `snap`, `stats`), private windows and an optional shared screen, memory or GLES target | no: POSIX sockets, pthreads, EGL, the tablet's HWC |
| `src/draw9gles.c` | 1310 | the GPU target on GLES2: one RGBA8 texture plus FBO per image, textured quads with an optional mask texture, scissor clipping, `SoverD` as `GL_SRC_ALPHA`/`GL_ONE_MINUS_SRC_ALPHA` (`draw9gles.c:606-608`), lines as quads, stencil for concave `fillpoly`, 64-segment ellipse fans, glyphs as textures | no: needs an EGL/GLES context the caller owns |
| `tests/draw9_test.c` | 629 | 76 codec checks: every encoder, the decoder's error paths, delta-encoded polygon points | yes |
| `tests/draw9mem_test.c` | 276 | 35 pixel checks: fills, alpha, masks, clipping, scroll, lines, polygons, ellipses, text | yes |
| `tests/draw9d_test.c` | 586 | 81 end-to-end checks over the sockets | no |
| `tests/draw9gles_test.c` | 282 | 39 GPU checks on an EGL/GLES2 pbuffer | no |

### The boundary

`D9Target` (`draw9.h:99-140`) is the whole interface a backend implements:
`image_alloc`/`image_free`/`image_clip`/`image_info`/`image_write`/
`image_read`, `screen`, `draw`, `line`, `poly`, `fillpoly`, `ellipse`,
`font_init`/`font_char`/`string`, `top`, `visible`.  A NULL callback means
"unsupported" and the decoder reports it; nothing above the boundary knows
about windows, focus, screens or the tablet.  Image ids are per client, image
0 is that client's screen, the drawop is set by `O` and resets to `SoverD`
after each drawing command.

That is the property worth keeping: `draw9mem.c` is a complete, byte-exact
implementer of the boundary, so every accelerated backend is judged against
it, and a backend that can only do some of it can say so per callback.

## Where it lands in Harvey

**A user-level 9P server, not a kernel device.**

- Both accelerators are user processes holding `#P` claims: `rgafs` owns the
  RGA2 and `gpufs` the Mali.  A kernel `/dev/draw` would have to call into
  them, or duplicate them, which is exactly the layering `#P` exists to
  avoid.
- The geometry is floating point (`sqrt` in the GLES line path, ellipse
  fans, shader vertices).  Harvey's kernel is built `-mgeneral-regs-only`;
  a draw device in the kernel cannot do the maths a target needs.
- The file set is a service: Plan 9's draw(3) is `new`, `winname`, `label`,
  `wctl`, `refresh`, `snarf`, and per-image `data`/`ctl`.  That is what
  `ext2srv`, `pmicfs` and `u9fs` are -- a process serving 9P -- and what
  `wm9dev` already publishes on the tablet (`draw/new`,
  `draw/<id>/data`, `draw/<id>/ctl`, `draw/<id>/refresh`).
- A draw server that dies must not take the console with it; a user process
  can be restarted and the framebuffer survives.

The one thing a kernel device would buy -- letting a client write draw
messages without a copy -- is not worth it: the messages are small, and the
server has to copy into DMA memory for the accelerator anyway.

### Two front doors, one target

- **Plan 9 clients** (`libdraw`) expect a devdir: `geninitdraw(devdir, ...)`
  opens `<devdir>/new`, reads the window name, then allocates images under
  `<dir>/<id>/...`.  Our server publishes the same shape, so the mount point
  can be `/dev` (giving `/dev/draw/new`) or a private tree.
- **The Dis `Draw` module** (infernode's `libinterp/draw.c`; the current VM
  build leaves it out of `LIBINTERP`, so `$Draw` is not registered yet)
  talks to `kdraw`/`kcreate`/`kimage`/... which in a full emu are `devdraw`
  calls on `#m`.  Harvey has no `#m` and no Inferno Chan layer (`k9.c`
  replaces it).  The adapter is a `kdraw` shim in the glue that speaks the
  *same* wire messages through `draw9c` to the *same* server.  That is why
  the Plan 9 message format is the internal ABI: both client families
  already speak it.

### Where the sources live

```
util/arm64/draw9/            copied from .ref/hellatablet-704b1c0 at 704b1c0
	draw9.c draw9.h          codec and boundary, verbatim
	draw9mem.c draw9mem.h    the reference target, verbatim
	draw9c.c draw9c.h        the client, verbatim
	COMMIT                   the commit they were copied from
	copy_hellatablet.sh      the copy, so a re-copy is reproducible
	docs/DRAW9.md            the upstream note, verbatim
	tests/                   the platform-free tests, verbatim
```

`draw9d.c` is **not** copied: its sockets, threads, listener and HWC are the
tablet's platform, and Harvey's server is a 9P service.  `draw9gles.c` is
not copied either; it is the reference for what the GL target does, and the
Harvey GPU target implements the same callbacks over gpufs.  The copy is
recorded in `draw9/COMMIT`, the way `gen/INFERNODE` records the VM.

The platform-free files are kept verbatim so they can be diffed and
re-copied.  Harvey's differences are confined to a `draw9compat.h`
(`<stdint.h>` types, `stdbool`-free, `print` instead of `printf`) and to
the server and targets written here.

## The Harvey targets

### First: the framebuffer through draw9mem

Image 0 is the screen, 1920x1080.  `#V/display/data` is a linear XRGB8888
buffer (`sys/src/9/aarch64/devvop.c`: "a single linear XRGB8888 buffer");
draw9 stores `0xRRGGBBAA` little-endian, which is the same byte order with
the alpha byte where the display's unused byte sits, so presenting is a word
copy of the damaged rectangle -- no channel conversion, and the alpha byte is
ignored by the VOP.  `visible` marks damage, a timer or the last batch
presents.

Images are allocated from `#P/dma/clone`, not `malloc`: both accelerators
address physical memory, the server maps the chunk cacheable for the CPU
reference, and a chunk is already what `rgafs` and `gpufs` want.  A memory
target over chunks therefore needs no change to `draw9mem.c` beyond the
allocator hook.

### Then: RGA2 for what it does exactly

`rgafs` today: solid fill (render mode 2), 1:1 bitblt, uniform scale, and a
constant-alpha blend verified as `src*sa + dst*(1-sa)` (alpha mode `0x3020`
packed as `ALPHA_CTRL1 = 0x13004c`).  Mapping:

| draw9 operation | RGA2 | status |
|---|---|---|
| `draw` with `repl` from a 1x1 image (every solid fill) | fill, render mode 2 | works today |
| opaque 1:1 `draw`, `S` or `SoverD` with alpha 255 | bitblt, `rgafs` `blit` | works today |
| `draw` with a global alpha | bitblt, alpha 0x13004c | works today |
| `draw` where the source is a glyph/mask image (per-pixel alpha) | bitblt from an ARGB8888 source with `SRC_ALPHA` as the source factor | not exercised: `rgafs`'s surface is RGB888 today; needs an ARGB format and a pixel-alpha test |
| `draw` with `D`, `Clear` | fill with the destination colour / zero | works today |
| `line`, `poly`, `fillpoly`, `ellipse` | none -- RGA2 has no path, polygon or stencil engine | fallback |
| `top`, `visible` | no; damage tracking is the server's | server |

So the first accelerated target is a *hybrid*: the destination images live in
chunks, `draw9mem` fills and strokes into them for the primitives RGA2 lacks,
and RGA2 does the fills and blits.  Because both operate on the same memory,
the reference and the accelerator can be compared on the same image, byte for
byte.

### Then: the GPU for the rest

`draw9gles` needs five things from its backend: a textured quad with an
optional second (mask) texture, scissor, blending, stencil, and readback.
The Harvey route:

| GLES operation | Harvey equivalent | status |
|---|---|---|
| one RGBA8 texture + FBO per image | a `#P/dma` chunk mapped into gpufs's MMU | gpufs maps chunks (`mapgpu`) |
| textured quad, source + mask | the gpufs job chain: tiler + fragment, one texture and one sampler already in the pack (`shader_blitfrag`, descriptors at `0xa004100`/`0xa004200`) | the texture blit runs; a *rectangular* quad with a chosen source rect does not yet (mode 9: per-vertex colour is plumbed, colour channels are still wrong and a full-screen quad times out) |
| `SoverD` | the blend descriptor (`shader_blend`) or a shader-side `mix` with the fragment alpha | not yet exercised beyond opaque writes |
| scissor clipping | the viewport scissor (`0x138`/`0x13c`) | used by mode 9 |
| stencil for concave `fillpoly` | nothing on the Mali path yet | fallback to the CPU |
| `glReadPixels` | read the render target back (gpufs `peek`/surface) | exists |
| present | RGA blit of the damaged rectangle to the scanout, or render into the scanout directly | the tiled clear already renders into the scanout |

The GPU target is therefore second, and it is incremental: fill and opaque
quad first (finishes the mode 9 work), then texture+mask for text, then
blending.  Everything it cannot do falls back to the hybrid path per
primitive, which is the point of the boundary.

There is no GLES on Harvey and none is planned: `draw9gles.c` is a semantic
reference, not something to port.

## Keeping it general

The target interface is already vendor-free: image ids, rectangles, drawops.
A later discrete GPU (Intel Arc) target implements the same `D9Target`
callbacks over whatever API that driver offers.  Two rules keep that true:

- the server holds no device knowledge; it has a reference target
  (`draw9mem`) and an optional accelerator table beside it, and picks per
  primitive;
- `draw9.h` stays verbatim: capabilities are in the Harvey layer, not as new
  callbacks on the boundary.

The only Harvey-specific contract is that an accelerated image must be
device-addressable (a chunk) and that `visible` means "present".

## Tests

Everything runs in QEMU on the arm64 image; the board is not touched.

**Unchanged on Harvey**

- `tests/draw9_test.c` (76 codec checks) and `tests/draw9mem_test.c` (35
  pixel checks) are pure C over the boundary.  They need `<stdint.h>` and a
  `CHECK`/`printf` shim, nothing else, and they are the first thing that runs.
- The glyph tests in `draw9mem_test.c` upload glyph pixels as image data, so
  they need no font files.

**Host only**

- `draw9d_test.c` (81 checks) needs sockets and threads; it stays where the
  tablet is.
- `draw9gles_test.c` (39 checks) needs an EGL context; the GL semantics it
  pins are what the GPU target must reproduce, not what it runs.

**Still, byte for byte, in QEMU**

The tablet's drawrec idea: a vector is a message batch plus the pixels it
must produce.  Two levels:

1. **In process.** A test builds a batch, runs it through `draw9mem` and
   through the Harvey target, and compares the two images word for word.  No
   host round trip, no golden file, and a failure names the first differing
   pixel.  This is how fill, blit and alpha are pinned.
2. **End to end.** A client sends the batch over 9P, the server presents,
   and the test reads the screen image back (`r`, or `#V/display/data`) and
   compares against a golden file checked into the tree.  This covers the
   server, the transport and the present step.

Byte-exactness holds for the operations Harvey accelerates (opaque fill,
opaque and constant-alpha blit, masks with alpha 0 or 255).  Alpha edges are
where GLES and RGA differ in rounding; those vectors assert against
`draw9mem`'s output, which is the defined answer.

**What a QEMU still compare needs**: a way to reach the server from the
test (9P, so the test is a client), a way to read the screen (`r` is part of
the protocol, so the server must implement it), and a deterministic image
source -- no host fonts, no clock.

## Steps

1. Copy the platform-free sources and tests with `copy_hellatablet.sh` and
   `draw9/COMMIT`; build the codec and memory-target tests for aarch64 with
   `draw9compat.h` and run them in QEMU.  No server yet.
2. The server: `drawd`, one 9P service publishing `draw/new`,
   `draw/<id>/{data,ctl,refresh}`, `winname`, and `label`; one client; the
   memory target; present to `#V` on `visible`.  End-to-end still compare.
3. `draw9c` over 9P: the client transport, so apps and tests share one path.
4. The RGA accelerator: chunk-backed images, fill and blit, per-primitive
   fallback, byte-exact against `draw9mem`.
5. The GPU target: textures and the quad (finish mode 9), then mask and
   blend; stencil keeps falling back.
6. `$Draw` in `disvm`: a `kdraw` shim over `draw9c`, once the server has an
   image-read reply.
7. A discrete target (Arc) when there is hardware; nothing in the server
   changes.

## Open questions for Scott

1. **The mount point.** A bind at `/dev` gives `libdraw` its familiar
   `/dev/draw`, but it puts a second tree under `/dev`.  A private tree
   (`/n/draw` or the tablet's per-app `draw/<id>/...`) is tidier and is what
   `wm9dev` does.  Which do Plan 9 clients get, and do we keep the per-app
   tree shape from the tablet?
2. **The control protocol.** `draw9d` publishes `list`/`geom`/`snap`/`stats`
   on a second socket.  On Harvey that is naturally a 9P `ctl`; do we keep
   the same verbs, and does anything besides tests consume them?
3. **When to present.** On `visible`, on a timer, or on a batch boundary
   like the tablet's frame file?  A calendar redraws rarely; an animated
   client wants a frame clock.
4. **Fonts.** draw9 carries glyph *images*, not font files.  Who produces
   them on Harvey -- `truetypefs`, a `k8` loader, or the app?  This decides
   whether text is an application concern or a server one.
5. **`$Draw` now or later.** The Dis VM runs, but its `Draw` module needs
   `image_read`, `screen` and font loading through the shim.  Is the Dis
   path part of this port, or does it wait until the server is stable?
6. **Accelerated first.** Fills and blits (RGA, today) or text (GPU, after
   mode 9)?  The calendar is mostly text and tiles, so the GPU mask path may
   matter more than the fill path, even though it is further away.
