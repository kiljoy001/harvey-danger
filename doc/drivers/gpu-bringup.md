# Mali-G52 (Bifrost) bring-up

Board: Orange Pi 3B v1.1 (RK3566). GPU: Mali-G52, one shader core, one
tiler, one L2 slice, one core stack, three job slots, eight address spaces.

Status: **identification and feature block work on hardware**. `gpufs`
powers PD_GPU, un-gates the GPU clocks, releases the CRU resets, soft-resets
the GPU, reads the feature registers, and serves them at `/srv/gpu`. There is
no GPU MMU, no job submission, no shader/tiler power management, and no
userspace graphics stack yet.

```text
HARVEY-ARM64 GPU PROBE g52 id 0x7002 rev 0x1000
HARVEY-ARM64 DRVMAN gpu PASS
```

## The register evidence

Read through `/srv/gpu/regs` on the board:

```text
0000 GPU_ID               0x74021000
0004 L2_FEATURES          0x07110206
0008 CORE_FEATURES        0x00000002
000c TILER_FEATURES       0x00000209
0010 MEM_FEATURES         0x00000001
0014 MMU_FEATURES         0x00002823     va 35, pa 40
0018 AS_PRESENT           0x000000ff     8 address spaces
001c JS_PRESENT           0x00000007     3 job slots
0020 INT_RAWSTAT          0x00000000
0028 INT_MASK             0x00030781     fault sources masked
0034 STATUS               0x00000000
003c FAULT_STATUS         0x00000000
00a0 THREAD_MAX           0x00000300     768 threads
0100 SHADER_PRESENT_LO    0x00000001
0120 L2_PRESENT_LO        0x00000001
0300 COHERENCY            0x00000000     no ACE/ACE-lite
```

`GPU_ID` is in the GPU_ID2 format: arch major 7, arch minor 4, product
major 2, version 1.0. Panfrost masks the arch minor off (`& 0xf00f`) before
matching a model, which turns `0x7402` into product `0x7002` — a G52. The
driver does the same, and prints both the model id and the raw register.

The 35-bit VA / 40-bit PA of the GPU MMU are independent of the RK IOMMU;
the GPU's own MMU translates for the shader cores.

## Power, clock, reset

The RK3568 PMU controller is at `0xfdd90000`; PD_GPU is power bit 0, and
its idle request/ack is bit 1:

```c
wm(pmu, 0xa0, 1<<0, 0);        /* clear power-down */
/* wait until PMU_STATUS (0x98) bit 0 clears */
wm(pmu, 0x50, 1<<1, 0);        /* clear idle request */
/* wait until PMU_ACK (0x60) and PMU_IDLE (0x68) bit 1 clear */
```

The GPU core rate is owned by the firmware through SCMI, so the CRU mux and
divider for `clk_gpu_src` are read-only. The driver only touches the gates
and the resets:

```c
wm(cru, 0x300 + 2*4, (1<<0)|(1<<3), 0);  /* CLK_GPU_SRC, CLK_GPU */
wm(cru, 0x400 + 2*4, (1<<0)|(1<<1), 0);  /* SRST_GPU (32), SRST_A_GPU_NIU (33) */
```

The regulator is already up: `vdd_gpu` is DCDC2 of the RK809 at 900 mV
(`pmic-bringup.md`). After the clocks, the driver writes `GPU_CMD = 1`
(soft reset), waits for `INT_RAWSTAT` bit 8, clears the pending interrupts
and masks every source. The GPU has no interrupt handler yet, so the mask
stays on; the mask reads back `0x30781` (the GPU does not implement every
bit of the requested `0x30f87`).

## Using it

On the board, after `drvman` starts it:

```text
mkdir /gpu
mount -c /srv/gpu /gpu
cat /gpu/status
cat /gpu/regs
echo power off > /gpu/ctl
echo power on  > /gpu/ctl
echo reset     > /gpu/ctl
```

`gpufs -i` is the standalone probe: power on, reset, identify, print, exit.
It is what the board boot runs before posting the service.

Files:

```text
sys/src/cmd/gpufs/gpufs.c   the driver
sys/include/drv.h           drvfindreg, the rest of the kit
sys/src/cmd/drvman/drvman.c "gpu" -> /boot/gpufs -> /srv/gpu
```

## GPU MMU and the first job

### Which page-table format

Linux panfrost only uses AArch64 page tables when a GPU carries
`GPU_QUIRK_FORCE_AARCH64_PGTABLE`. **G52 does not**, so on this board Linux
runs the **Mali LPAE** format:

```c
if (pfdev->comp->gpu_quirks & BIT(GPU_QUIRK_FORCE_AARCH64_PGTABLE))
        fmt = ARM_64_LPAE_S1;
else
        fmt = ARM_MALI_LPAE;        /* what G52 gets */
```

`gpufs` now uses that path. It is a four-level table (`pgd_bits = 0`),
`AS_TRANSTAB = pgd | READ_INNER | ADRMODE_TABLE` (`pgd | 7`),
`AS_TRANSCFG = ADRMODE_LEGACY` (0), `AS_MEMATTR = 0x008d0088`, and leaves are
`pa | 0x2c5`: `TYPE_BLOCK`, `AttrIndx 1` (write-allocate), `SH_OS`, and both
permission bits. Mali uses "block" descriptors at every level and never sets
`AF`.

Bits [7:6] of a Mali LPAE leaf are **stage-2-like (HAP) permissions**, not
ARM's `AP[2:1]`. `echo 'leaf <bits>' > /srv/gpu/ctl` sweeps them on hardware
and the result is unambiguous:

| leaf | HAP | result |
| --- | --- | --- |
| `0x205` | 00 | `PERMISSION_FAULT`, READ -- no access |
| `0x245` | 01 | `PERMISSION_FAULT`, WRITE -- read only |
| `0x285` | 10 | `PERMISSION_FAULT`, READ -- write only |
| `0x2c5` | 11 | both allowed |

`0x2c5` is the only value that lets the job manager fetch the descriptor
*and* write the exception status back. (Linux's `arm_lpae_prot_to_pte`
produces `0x245` for a writable mapping, i.e. read-only under Mali's
interpretation; that is why the HAP sweep is worth recording.)

The earlier AArch64 experiment is instructive but wrong for this part: the
vendor's `AS_TRANSTAB_BASE_SHIFT` is 4, so an AArch64 `TRANSTAB` carries the
table base shifted left by four. `gpufs` wrote it unshifted and the GPU
never fetched the descriptor. Keep that in mind if AArch64 is revisited.

### The MMU really is in the path

`echo unmap > /srv/gpu/ctl` clears the leaf PTE for the job address and
submits a NULL job. The result is unambiguous:

```text
gpufs: unmap raw 0x0 js 0x8 mmuint 0x1        asfault 0x7c1002c3 asaddr 0x10000000
```

`0x...c3` is `TRANSLATION_FAULT_3`, access type 2 is READ, and the fault
address is the job VA. So the job manager walks our tables, reads the level-3
table, and faults on the missing leaf. The head fetch goes through the GPU
MMU.

### The root cause of DATA_INVALID_FAULT

`struct Gpu` declared `u64 *job`, but every job builder indexed it as 32-bit
dwords.  So the `JOB_HEADER` word 4 (`is64b | type << 1 | index << 16`) was
written at byte 32 instead of byte 16, and the job manager read a zero type
field.  That is the whole reason a `NULL` job returned `DATA_INVALID_FAULT`
with no MMU fault.  With `u32 *job`:

```text
gpufs: diag cfg 0x87300 slot 0 raw 0x1 status 0x0 ...
gpufs: diag got 0x0 0x0 0x0 0x0 0x10003 0x0 0x0 0x0
```

`raw 0x1` is the slot-0 completion bit and `status 0x0` is "no exception".
NULL jobs now complete on JS0 and JS1.

### GPU clear

`/dev/display/phys` publishes the scanout buffer's physical address and size
(1920x1080 XRGB8888 at `0x47400000`, 0x7e9000 bytes).  `gpufs` has a `clear`
command that builds, from the captured Linux chain:

- a framebuffer descriptor at the job page,
- one `RENDER_TARGET` at +0x80 (writeback base/stride at dwords 8..11, clear
  colour at 12..15),
- a `FRAGMENT` job at +0xc0 (`is64b`, type 9, index 1, `Next=0`) whose payload
  bounds are in 16x16 tiles,
- 4 KiB leaves for the whole scanout buffer, under 2 MiB tables.

It submits on JS0 and the job manager accepts it, but the first attempts ended
in `CONFIG_FAULT` (0x40) with no MMU fault.  Tracing that down took a Linux
control experiment; the resolution is in the next section.

A second capture with `PAN_MESA_DEBUG=trace,linear,nocrc` gives the exact
**linear** framebuffer descriptor, which is what scanout needs:

```text
Has ZS CRC Extension: false      CRC Write Enable: false
Tiler: 0x0                       Effective Tile Size: 256
Writeback Block Format: Linear
RGB: Base: 0xa004000  Row Stride: 256  Surface Stride: 0
Framebuffer tag: 0xa008001       Fragment Job Payload: bounds 0..3
```

The linear path has no CRC extension, no tiler and no tile-enable map, and
`Row Stride` is `width * 4` with `Surface Stride` 0.  `PAN_MESA_DEBUG=...dump`
also hexdumps every graphics buffer, which showed that `gpufs` matched the
captured descriptor byte for byte except for the addresses and one field:
`z_internal_format`, which is `1` (D24) even with no depth buffer.

Reading the GPU registers from Linux after its successful submit (via
`devmem` on `/dev/mem`, which reaches the device window) gives:

```text
0xfde61800 0x0A008140   JS0_HEAD    = the job header address
0xfde61818 0x00007B00   JS0_CONFIG  = AS 0, pri 8, start/end clean+invalidate,
                                     flush reduction, job-chain flag
0xfde61824 0x00000000   JS0_STATUS  = no exception
```

which is one of the values `gpufs` sweeps, and the writable configuration
registers (`JM_CONFIG 0x000f0000`, `SHADER_CONFIG`, `TILER_CONFIG` and
`L2_MMU_CONFIG` all zero) match as well.

`contrib/gpucap/panclr.c` is the control that settled the descriptor
question.  It submits the same chain from Linux userspace through the
kernel's own panfrost driver, at completely different addresses:

```text
PANCLR job va 0x2000000 handle 1, rt va 0x2004000 handle 2
PANCLR submitted
PANCLR pixel 0xff0000ff  PASS
```

So the descriptor, the slot, `JS_CONFIG` and the writable configuration were
all right, and the fault was in `gpufs`' own kernel-side setup.  The
`/dev/mem` version of the same capture also showed that a *reused* job header
fails with `DATA_INVALID_FAULT`: the GPU writes its exception status back
into the header, so a fresh header is required for every submission.

## The first GPU clear

`gpufs` now renders into the live VOP2 scanout buffer.  The command is

```text
echo 'clear 0xff00ff00' > /mnt/g/ctl
gpufs: clear pa 0x47400000 size 0x7e9000 1920 x 1080 stride 7680
gpufs: clear tiles 120 x 68 stride 7680 PASS raw 0x1 js 0x0 as 0x0 addr 0x0
```

and it is verifiable from the CPU side through `/dev/display/data`
(`echo 'peek 0' > /mnt/g/ctl`):

```text
gpufs: peek 4147200 n 16: 0xff00ff00 0xff00ff00 0xff00ff00 0xff00ff00
```

A 640x480 clear at the origin leaves the rest of the frame alone:

```text
gpufs: peek 0    : 0xff0000ff ...   (cleared)
gpufs: peek 2800 : 0xffff0000 ...   (x=700, outside the 640-wide rect)
gpufs: peek 3080000: 0xff0000ff ... (y=400, x=80, inside)
```

An arbitrary rectangle fill uses the same chain with the framebuffer
descriptor's bound box set to the rectangle and the fragment job's tile
range limited to the tiles that rectangle touches:

```text
echo 'fill 100 100 200 150 0xff00ff00' > /mnt/g/ctl
gpufs: clear tiles 13 x 10 stride 7680 PASS raw 0x1 js 0x0 as 0x0
```

over a red frame leaves `(150,150)` green, `(400,150)` red and `(150,400)`
red, so the clip is exact.

The chain is the one Mesa emits for a clear-only frame, and it needs no
tiler job and no shader: a framebuffer descriptor with per-render-target
clear colours, plus one `FRAGMENT` job whose payload carries the tile
bounds and points at the descriptor.  `gpufs` builds the descriptor, the
render target and the sample-locations table in DMA pages, maps the scanout
buffer into the GPU address space and submits on JS0.

### What actually blocked it

Three separate things, in the order they were found:

1. **`CONFIG_FAULT` (JS_STATUS 0x40).**  The framebuffer and render target
   were mapped with level-3 page tables filled through a `u32 *`.  Mali
   LPAE tables hold 512 **64-bit** descriptors, so this wrote half-width,
   double-spaced entries: each hardware descriptor covered 8 KiB of VA and
   pointed at a page twice as far along in PA, and only half the table was
   populated.  A 64x64 clear inside the first megabyte still "completed",
   but wrote to the wrong physical pages; anything larger hit
   `AS_FAULTSTATUS` at exactly +1 MiB.  The tables must be filled as `u64`.
2. **Leaf attributes.**  The Mali MMU uses *stage-2-like* permissions
   (`HAP`, bits 6:7) with *stage-1-like* attributes, so the correct leaf is

   ```text
   TYPE_BLOCK | ATTRIDX_CACHE | HAP_READ | HAP_WRITE | SH_OS  ==  0x2c5
   ```

   `HAP_READ|HAP_WRITE` is what lets the GPU fetch the job header *and*
   write the exception status back into it.  Copying the ARM stage-1
   `AP_RDONLY` bit (7) clears `HAP_WRITE` instead, and the job then faults
   on its own header address (observed as `0x7c0003c8` at `0x10000000`).
3. **Descriptor contents.**  The only field `gpufs` had wrong versus the
   captured chain was `z_internal_format`, which is `1` (D24) even with no
   depth buffer.

`contrib/gpucap/panclr.c` remains the control: it submits the same chain
through the Linux panfrost driver and gets the same pixels, which is what
proved the descriptor was right and the faults were driver-side.

### Two layouts, both working

`clear ... 1` packs the descriptor at the start of the job page with the
header at +0xc0.  `clear ... 2` gives the descriptor its own page and
starts the job at the base of the job page, which is how Linux lays it out.
Both complete, so the packing was never the problem.

## A real shader draw

`/srv/gpu/ctl` has a `draw` verb that replays the captured Mesa draw chain
(see `contrib/gpucap/panfrost-draw-job.txt`) at the captured virtual
addresses, with a 64x64 render target:

```text
echo draw > /mnt/g/ctl
gpufs: draw tiler PASS raw 0x2 js 0x0 as 0x0 addr 0x0
gpufs: draw frag  PASS raw 0x1 js 0x0 as 0x0 addr 0x0
gpufs: draw pixel 0xff0000ff 0xff0000ff (row 1 0xff0000ff, row 63 0xff0000ff)
```

To make the test unambiguous the framebuffer's clear colour is patched to
green and the fragment shader writes red, so a red pixel can only come from
the shader.  It does.

This is a full graphics chain on `gpufs`' own MMU, job manager and
submission path: a tiler job on JS1 with an attribute buffer, a vertex
shader, a tiler context and a tiler heap, then a fragment job on JS0 with a
fragment shader, renderer state, blend state and the framebuffer descriptor.

### What the replay established

- The **descriptor set from the capture is self-contained**.  Placing the
  sample table at `0xa000000`, the vertex renderer state at `0xa002000`, both
  shaders at `0xa003000`, the render target at `0xa004000`, the attribute
  buffer at `0xa008000` and the descriptor block at `0xa009000` works because
  every pointer inside the descriptors is absolute.
- The **tiler heap is GPU-initialised**.  Mesa creates it `PAN_BO_INVISIBLE`
  and writes nothing into it; the driver hands over `size/base/bottom/top`
  with `bottom == base` and a zero polygon list, and the hardware allocates
  the first chunk itself.
- The heap has to be **big enough for a chunk**.  128 KiB fails with
  `JS_STATUS 0x60` (out of memory) on JS1; 4 MiB works.  The capture's
  128 MiB is just the VA reservation.
- Both jobs submit through the same path the clear uses, one on JS1 and one
  on JS0, with `JS_CONFIG 0x87b00`.

The replay is scaffolding, not a design: it exists so the descriptor layout
is validated before `gpufs` starts emitting its own.

## The vendor userspace agrees

The descriptor set was inferred from Mesa's capture.  The vendor Mali
userspace carries its own field-name table for the same structures, and it
matches field for field.  `contrib/gpucap/libmali-fields.txt` has the
details; the short version is the tiler context order

```text
polygon_list, level_mask_and_sample_pattern, frame_buffer_width_height,
reserved_1, heap_descriptor_pointer, tile_weight, reserved_2, private_state
```

which is exactly the `TILER_CONTEXT` the replay writes, and the heap

```text
heap_size, heap_pointer, low_pointer, high_pointer
```

which is our `size / base / bottom / top`.  The vendor calls the two that
move `low_pointer` and `high_pointer`.

The blob is `libmali-bifrost-g52-g24p0-gbm.so` from the Rockchip libmali
mirror, whose chip table maps `bifrost-g52` to `rk3566_rk3568`.  Armbian's
own *vendor* image for this board still ships mainline panfrost and no
`libmali`; Orange Pi's official images carry it but are only distributed
through file-sharing links.

## Our own shaders and descriptors

The `draw` replay now runs with none of Mesa's shader code or shader
descriptors:

```text
echo 'draw 0' > /mnt/g/ctl
gpufs: draw tiler PASS raw 0x2 js 0x0(ok) as 0x0 addr 0x0
gpufs: draw frag  PASS raw 0x1 js 0x0(ok) as 0x0 addr 0x0
gpufs: draw pixel 0xffbf8040 0xffbf8040 (row 1 0xffbf8040, row 63 0xffbf8040)
```

`0xffbf8040` is `(0.25, 0.5, 0.75, 1.0)` written by `gpucc`'s fragment
shader, over a green clear, at every corner of the 64x64 target.  `draw 5`
keeps Mesa's chain as the control and renders its red.

Three shader-ABI facts were needed, none of them register-level:

1. **The blend takes packed fp16.**  Mesa's fragment ends with
   `r0 = 0x00003c00`, `r1 = 0x3c000000` for opaque red -- two fp16 channels
   per register.  An fp32 store feeds the blend halves of two registers of
   garbage and nothing lands.  `nir_imm_vec4_16` plus
   `src_type = nir_type_float16` fixes it.
2. **`no_idvs` must be false for the tiler path.**  With it set, the vertex
   ends in `ST_CVT ... @r3` (a register) instead of
   `ST_CVT.v4 t1, r58, r59, 0x0105e000, @r0` -- the preloaded position
   address plus the compact varying offset.  With it clear, gpucc emits the
   same instruction as Mesa, immediate included.
3. **The tiler wants pixels, not NDC.**  Mesa applies the viewport
   transform in the vertex shader with uniforms; we bake it (`x*32+32`,
   `y*32+32`, `z*0.5+0.5` for a 64x64 target).  Without it the triangle
   collapses to a single pixel.

What is still Mesa's in mode 0 is the *layout* around the shaders: the
attribute buffer and its descriptors, the varying buffer, the two draw
descriptors, the tiler context and the heap.  Those come next.

`draw 6` is the same chain with the render target pointed at the scanout
buffer (`Row Stride` 7680), so the shader output lands on the display:

```text
gpufs: draw target scanout 0x20000000 stride 7680
gpufs: draw tiler PASS  gpufs: draw frag PASS
gpufs: peek 0 n 16: 0xffbf8040 0xffbf8040 0xffbf8040 0xffbf8040
```

The 64x64 patch sits at the top-left.  `draw 7` is the full frame: gpucc
emits a second vertex variant whose baked viewport transform is 960/540
instead of 32/32, and the descriptor patches set the FBD, tiler context,
viewport scissor and fragment tile range to 1920x1080.

```text
gpufs: draw target scanout 0x20000000 stride 7680 full
gpufs: peek 0        : 0xffbf8040 ...
gpufs: peek 2073600  : 0xffbf8040 ...
gpufs: peek 8285696  : 0xffbf8040 ...
```

First pixels, mid-frame and last pixel are all our fragment shader's
colour, so the geometry, tiling and shading cover the whole display.

## The blit

`gpucc` emits the texture side of the descriptor set too: a 64x64 linear
RGBA8 `TEXTURE` pointing at a `SURFACE_WITH_STRIDE`, plus a nearest/clamp
`SAMPLER`.  `draw 8` binds them to the fragment draw and blits a 16 KiB
source surface (four coloured quadrants) across the whole scanout with a
GLSL sampling shader compiled through SPIR-V.

```text
gpufs: draw blit src 0xb000000 tex 0xa004100 samp 0xa004200
gpufs: draw tiler PASS   gpufs: draw frag PASS
peek TL 0xffff0000   peek TR 0xff0000ff
peek BL 0xff00ff00   peek BR 0xffffffff
```

That is the four quadrants of the 64x64 source scaled to 1920x1080.

The blocker was one field: the `TEXTURE` descriptor's `Format` is packed,
not the raw enum,

```text
MALI_PACK_FMT(fmt, swizzle, srgb) = component_order | (format << 12) | (srgb << 20)
```

so Mesa writes `0x2ec00022` for RGBA8 UNORM where `gpufs` was writing
`0x0002ec22`.  The hardware rejected that with `DATA_INVALID_FAULT` (0x58)
even though the geometry, the MMU and the shaders were all correct.  With
the packed value the job completes and the texture samples.

## The layout is packed, not copied

`gpucc` also packs the descriptors around the shaders --
`ATTRIBUTE_BUFFER`, `ATTRIBUTE`, the varying pair, `LOCAL_STORAGE` (TLS) and
`VIEWPORT` -- and packing them with the capture's pointers reproduces the
captured bytes exactly for the attribute buffer, attribute, TLS and
viewport:

```text
attribute buffer  01 80 00 0a 00000000 00000010 00000030
attribute         00 00 c0 2f 00000000              (RGBA32F, packed)
TLS               00000000 0000001f ...
viewport          000080ff 000080ff 0000807f 0000807f 00000000 0000803f 00000000 003f003f
```

The two draw descriptors pack the same way: filling them with the
capture's pointers gives **zero differing bytes** for both the vertex and
the fragment draw (128 bytes each, including the `Position` field the
fragment draw uses for its varying buffer).

So the entire layout around the shaders is now emitted by us and validated
byte for byte against Mesa's: attribute buffer, attribute, varying buffer,
varying, TLS, viewport, and both draw descriptors.  `gpufs` places them at
the captured offsets, which keeps every pointer in them valid, so the draw
now runs on our bytes:

```text
draw 7 (full screen)  tiler PASS  frag PASS
draw 8 (blit)         tiler PASS  frag PASS
peek TL/TR/BL/BR      0xffff0000 0xff0000ff 0xff00ff00 0xffffffff
```

What is still Mesa's in the replay block is only the job structure: the two
job headers and their payloads, the tiler context and the heap descriptor.
Emitting those deletes `drawreplay.h` entirely.

## The captured block is gone

`gpucc` now packs the whole chain and `gpufs` places it at fixed addresses:
the sample position table (all six patterns, 256 bytes each), the
full-screen triangle, the framebuffer descriptor and its render target, the
attribute/varying/TLS/viewport/draw descriptors, the indexed vertex job
with both embedded draws, the fragment job, the tiler context and the heap
descriptor.  `drawreplay.h` is deleted.

One descriptor was missing for a while and cost a day: **the fragment state
is the renderer state `followed by one blend descriptor`** (Mesa allocates
it with `pan_pool_alloc_desc_aggregate(RENDERER_STATE, PAN_DESC_ARRAY(rt_count,
BLEND))`).  With the blend descriptor zeroed, every fragment job still
reports PASS, the tiler still bins geometry, the varying buffer still holds
the right vertex positions -- and nothing is ever written to the render
target.  The fix is to emit the 16-byte `BLEND` descriptor after the RSD:

```text
blend 00000200 f0122122 00000019 000ed000     (RGBA8, f16, opaque replace)
```

`enable` (bit 9) is set, the equation is `src*1 + src*0` for both rgb and
alpha with colour mask 0xf, `internal.mode` is `OPAQUE`, and
`conversion.memory_format` is `0xed000` for RGBA8 linear.  With it:

```text
draw 7  ->  0xffbf8040 at the sampled pixel
draw 8  ->  TL 0xffff0000  TR 0xff0000ff  BL 0xff00ff00  BR 0xffffffff
```

## Blending: a quad over a destination

The same descriptor, with `internal.mode = FIXED_FUNCTION` and the equation
`A + B*C`, expresses source-over.  Mesa's packer
(`pan_blend_to_fixed_function_equation` in `pan_blend.c`) chooses `A = Dest`,
`B = Src - Dest`, `C = Src Alpha`, which is `D + (S - D)*Sa = S*Sa +
D*(1 - Sa)`; `Load Destination` (bit 0) must be set so the tile carries `D`.
Packed with `pan_pack` from `v7.xml`, the 16-byte descriptor is:

```text
blend 00000201 f0503503 0000005a 000ed000
```

Word 0 is load-destination plus enable, word 1 is the RGB and alpha
functions (0x503 each) and colour mask 0xf, word 2 is fixed-function mode,
four components and alpha-one-store, and word 3 keeps the RGBA8/F16
conversion.  `quadtest` draws red at alpha 0x80 over blue and requires the
scanout to read `0x80007f` (two counts of rounding are allowed; the varying
carries alpha as fp16).  `gpufs` writes the destination into the per-draw
render-target clear and into the scanout under the quad, so the tile is the
destination whether the hardware starts from the clear or loads the image,
and the ctl form is

```text
echo quad <x> <y> <w> <h> <colour> [<colour>] blend [<dst>] > /srv/gpu/ctl
```

Verified on the board (run 20, image `c5648d8d`): `quadtest blend
0x80ff0000 over 0xff0000ff at 1800,200 -> 0xbf80007f ... expect 0x80007f
ok` and `HARVEY-ARM64 GPU QUAD PASS`, 0/4096 wrong per quad.  The X byte is
`0xbf`, the blended alpha (destination alpha 0xff, source 0x80), so the
alpha equation is right as well as RGB.  The log is
`util/arm64/testdata/quad-fbd-hw20.log`.

## A textured quad: the fill geometry and the blit sampler

`quadtex` (mode 10) keeps everything the quad already proved -- the two
triangles, the six indexed vertices, the IDVS fp16 varying, the tiler and
fragment jobs -- and replaces the per-vertex colour with a texture
coordinate.  Attribute 1 holds `(u, v, 0, 1)`; the vertex shader passes it
as the same RGBA16F varying the fill used, so the varying table, buffer
stride and descriptors do not change.  The fragment shader samples the
64x64 RGBA8 linear texture the blit already uses, with the same surface,
texture and sampler descriptors (the draw's Textures/Samplers fields at
word 8/10 point at `0xa004100`/`0xa004200`).

The interesting part is that the fragment binary contains **no `TEX`
instruction**.  When the coordinate is a varying, Bifrost folds the fetch
into a message preload: the renderer state's message preload 1 is VAR_TEX
for varying 0 / texture 0 with zero LOD (word 15 `0x8002`), the sampler and
texture counts in word 2 become `0x00010001`, and the shader starts by
collecting the preloaded registers.  The draw's texture and sampler
pointers therefore have to be set even though the shader text does not
mention them.

`quadtest` draws a 128x128 textured quad and samples the four quadrant
centres; the texture is mapped 0..1 across the rect, so it must read back
the blit's TL red, TR blue, BL green and BR white.  A flipped v or a
sampler index off by one swaps them, which is what the check names.

The source rectangle is part of the draw, not the shader: `gpufs` keeps
`quadu0,v0,u1,v1` and maps them across the quad's corners, and the ctl form

```text
echo quadtex <x> <y> <w> <h> [<u0> <v0> <u1> <v1>] > /srv/gpu/ctl
```

takes the source in texels of the 64x64 texture (default `0 0 64 64`).
`quadtest` adds a 10x10 source patch across the red/blue boundary
(texels 27,11..37,21) drawn into the same 128x128 rect: its quarters must be
red, blue, red, blue.  Ignoring the UVs would give red, blue, green, white;
a wrong origin would give red everywhere, so the sample checks the origin
and the scale as well as the sampler.

### The cached-chunk write-back (run 21)

Run 21 (image `aa4579aa…`) passed the blend and both textured quads, then
lost the solid quads that follow: green's post-tiler position buffer held
four of six vertices (the last eight words zero) and blue's varying buffer
was all zero, while every descriptor dump, the tiler context, the heap and
both job statuses were correct.  That is not the draw state: it is the
CPU's own `memset` of those two chunks being written back to DRAM after the
GPU's IDVS had written them.

`drvdma` allocates its chunks **cached** (`alloc … cached`; `drv.h` says to
clean and invalidate around ownership changes).  `gpudraw` zeroes the
position and varying chunks, but only the descriptor pool and the tiler
heap were cleaned before submit; those two were the only CPU-written chunks
left dirty.  The extra source traffic from the two texture draws makes a
late write-back likely enough to see.  Image `fcc8c802…` cleans `var` and
`pos` next to the pool and heap and prints what it cleaned:

```text
gpufs: fbd dma clean pool=0x… heap=0x… var=0x… pos=0x…
```

`test_gpufs_fbd.py` validates that line against the `fbd mem` chunks when
it is present, and `testdata/quad-fbd-hw21-bad.log` is the negative
fixture: the checker must name the truncated position buffer and the zeroed
varying buffer.  The same clean was added for the debug local buffer in
`gpuclr`.

Run 22 (image `fcc8c802…`) passed: all seven quads (blend, the two
textured draws and the four solids), `fbd dma clean` on every draw,
`HARVEY-ARM64 GPU QUAD PASS`, and `test_gpufs_fbd.py` reports `PASS: 7
quad(s), 0 problem(s)`.  The log is `util/arm64/testdata/quad-fbd-hw22.log`.

### DMA ownership audit

`drvdma` chunks are cached, so every CPU write must be cleaned before the
device reads it and every device write invalidated before the CPU reads it.
After the run-21 fix, gpufs has no chunk left out:

| chunk | CPU writes | clean before device | device writes | inval before CPU |
|---|---|---|---|---|
| page tables (`gpufs.c:618-621`) | `mmumap`, `mmuprogram_a64`, `mapgpu` | `mmuclean` `:603`, `:813`; `mapgpu` builds and cleans a fresh table each map, then retires the previous two generations | - | - |
| `job` (`:622`) | `runjob`, the tests | `:725`, `:918`, `:2143`, `:2534`, `:2592`, `:2646`, `:2715`, `:2785`, `:2828`, `:2890` | exception status | `:2718` |
| `data` (`:623`) | sample tables, write-value | `:782`, `:856`, `:870`, `:2081`, `:2144`, `:2890` | write-value | `:785`, `:860`, `:873`, `:2939` |
| draw pool | descriptors, shaders | `:1849` | job status | `:1283` (quad modes) |
| tiler heap | `memset` `:1626` | `:1850` | tiler heap | `:1284` |
| varying / position | `memset` `:1554` | `:1863-1864` | IDVS | `:1878-1879`, `:1905` |
| blit source | texture fill `:1805` | `:1814` | - | - |
| local scratch | `memset` `:2036` | `:2039` | clear job | `:2182` |

rgafs: the command buffer is cleaned in `run()` (`rgafs.c:171`) after each
caller fills it; the surface is cleaned before the test jobs
(`rgafs.c:347`, `:398`), invalidated after every job (`:210`) and before the
surface read (`:510`).  The one missing clean was the allocation-time
`memset` of the surface (`rgafs.c:474`): a `fill` renders into it and a
`blit` reads it, so the zeroing could be written back over the engine's
output, the run-21 hazard.  It is now cleaned there too.

`mapgpu` used to allocate a fresh level-3 table chunk for every call and
never free it, so each mapping leaked a chunk and a process segment: run 22
left the first draw's tables orphaned, and the ninth draw of a run hit
`too many segments in process` (before drvkit's 64 slots,
`drvkit/drv.c:354`).  It now builds a fresh table for each 2 MiB-aligned
VA, installs it in the level-2 entry, and keeps the previous table as a
second generation; the generation before that is freed with
`drvdmafree` (`gpufs.c`, the `Ptab` cache).  A live table is never
rewritten, and at most two chunks are live per VA.  The QEMU ctl test's
`dmatest` runs the draw's six mappings 24 times (more than two quadtests)
and must print `gpufs: dmatest PASS after 24 draws`.  Run 23 passed with
the earlier in-place reuse and with the fresh-table build, so this change
is defensive, not a fix for the run-23 wedge.

### Board run: the textured quad

Image `fcc8c802…` is the one that was staged and passed run 22: the
textured and source-rectangle draws plus the cached-chunk clean.
(`225c9c99…` is the textured-quad-only build and `aa4579aa…` is the
source-rectangle build run 21 showed the regression on; both have the
missing clean.)  The logs differ in the number of textured draws and the
`tex` suffix on the target line, and `test_gpufs_fbd.py` accepts all three
formats.

At the shell:

```text
mkdir /mnt/fb
mount /srv/gpu /mnt/fb
echo quadtest > /mnt/fb/ctl
```

Expected, in order (image `fcc8c802…`):

```text
gpufs: draw quad tex target 0x20000000 pa 0x49400000 stride 7680 rect 900,500 128x128 src 0xb000000 tex 0,0 64x64
gpufs: draw quad tex blend opaque
gpufs: fbd texdesc tex 0x2ec00022 0x3f003f 0x2688 0x0 0xa004000 0x0 0x0 0x0 surf 0xb000000 0x0 0x100 0x4000 samp 0x5ea99901 0x1fff0000 ...
gpufs: fbd texdraw tex=0xa004100 samp=0xa004200
gpufs: fbd fragrsd 0=0xa003200 2=0x10001 3=0x10000 4=0x40102200 blend 0x200 0xf0122122 0x19 0xed000 15=0x8002
gpufs: fbd dma clean pool=0xea2f0000 heap=0xea330000 var=0xeb330000 pos=0xeb331000
gpufs: quadtest tex 900,500 128x128 -> TL 0xff0000 TR 0xff BL 0xff00 BR 0xffffff ok
```

and then the 300,600 source-rectangle draw:

```text
gpufs: draw quad tex target ... rect 300,600 128x128 src 0xb000000 tex 27,11 10x10
gpufs: quadtest tex 300,600 128x128 -> TL 0xff0000 TR 0xff BL 0xff0000 BR 0xff ok
```

Every quad draw (including the four solid ones) prints its `fbd dma clean`
line; its addresses must equal the `fbd mem` pool/heap/var and the position
chunk.  The solid quads must then follow the textures without the run-21
truncation: all four `quadtest <colour> ... ok` and the post-tiler position
and varying lines complete for all six vertices.

The PNG stays the four opaque quads (the texture and blend draws run
before the final black clear), so `fbdump2png.py` still reports 0/4096
wrong.  Decode the serial log with

```text
python3 util/arm64/test_gpufs_fbd.py <log>
```

which must print `PASS` with 7 quads (`fcc8c802…` or `aa4579aa…`) or 5
(`225c9c99…`).
Failure shapes: black or clear-coloured samples mean the VAR_TEX preload
did not fetch (check `fbd texdraw` and the texture words); swapped
quadrants mean a v flip or a sampler index off by one (the checker names
the quadrant); a `draw frag TIMEOUT` means the fragment job never
completed, and the same log's tiler/frag lines say which job.

## Presenting an arbitrary surface

`blit` turns the full-screen textured path into a present operation:

```text
blit                     a 1920x1080 gradient, allocated by gpufs
blit <pa> <width> <height>   a caller-supplied 4K-aligned DMA surface
```

The source is mapped at `SrcVa` (0xb000000), and the texture descriptor is
retargeted at submit time: surface pointer, row and surface stride, and the
`width - 1` / `height - 1` fields.  The fragment shader still samples with
`gl_FragCoord`, so the source is scaled across the panel; a 1920x1080
source is a 1:1 copy.  The source is cleaned before submit, and the job's
`JS_CONFIG` invalidates on completion.

```text
gpufs: ctl blit src 0x0 1920 x 1080
gpufs: draw target scanout 0x20000000 stride 7680 full
gpufs: draw blit src 0xd0011000 1920 x 1080 va 0xb000000
gpufs: draw tiler PASS raw 0x2 js 0x0(ok) as 0x0 addr 0x0
gpufs: draw frag PASS raw 0x1 js 0x0(ok) as 0x0 addr 0x0
peek 0       0xff000000
peek 4147200 0xff007f00
peek 8294384 0xfffeff00
```

That is the display-present half of the GPU stack: the display service can
hand `gpufs` the physical address of its composited surface and let the GPU
write the scanout.

## The off-screen submit surface

The first half of the submit interface: the same tested quad chain, but the
render target is a cached DMA surface instead of the scanout.  `gpufs` mode
11 (`echo surface [<w> <h>] > /srv/gpu/ctl`, default 128x128) allocates the
surface, zeroes and cleans it, draws the textured quad 1:1 (the surface is
the draw rect), invalidates it and reads the four quadrant colours back
from the CPU.  It is the shape a display-service present will take: draw
into memory, then hand the surface on.

Only the render-target base/stride and the framebuffer size change; the
descriptors are otherwise the proven ones:

- `RGB Render Target` (v7.xml:1154): its `Writeback Buffer` is an `RT
  Buffer` (v7.xml:1019) with `Base` at 8:0 and `Row Stride` at 2:0; the
  surface is `SurfVa` and `w*4` bytes per row.  Internal format 1
  (R8G8B8A8), write enable, linear block format and swizzle 0x688 are the
  capture's static RT, unchanged.  `pan_desc.c:pan_emit_rt` packs the same
  `writeback_buffer.base`/`.row_stride`.
- `Framebuffer Parameters` (v7.xml:1046): `Width`/`Height` at 8:0 are the
  surface dimensions minus one; `Bound Min/Max` (9/10) stay the draw rect;
  `Render Target Count` is 1; `pan_desc.c:pan_emit_fbd` packs it.
- `Tiler Context` (v7.xml:1306): word 3 is the surface size and word 2 the
  hierarchy mask from `tilermask()`; the 128x128 quad bins at the 2048
  level exactly as on the scanout.

No new registers are touched: the surface is plain DMA memory and the
engine writes it through the same render-target path the scanout uses.

The log carries `draw surf target <va> pa <pa> stride <w*4> rect … src …`,
`fbd dma clean … surface=<pa>+<len>` before the jobs, `fbd dma inval
surface=<pa>+<len>` before the readback, and `quadtest surf <w>x<h> -> TL …
BR … ok`.  `test_gpufs_fbd.py` checks the surface base/stride/size, the
tile bound, the fragment RSD and preload, the texture pointer, the
clean/invalidate pair against the surface chunk, and the four quadrant
colours (red, blue, green, white).  Its self-test rejects a surface draw
whose render target is the scanout and one without the invalidate.

### Board run 23: the off-screen surface

```text
mkdir /mnt/fb
mount /srv/gpu /mnt/fb
echo quadtest > /mnt/fb/ctl
echo surface 128 128 > /mnt/fb/ctl
```

After the quadtest's `HARVEY-ARM64 GPU QUAD PASS`, the surface run must
show:

```text
gpufs: ctl surface 128x128
gpufs: draw mode 11
gpufs: draw surf target 0xe000000 pa 0x… stride 512 rect 0,0 128x128 src 0xb000000
gpufs: fbd rt 0=0x4000000 1=0x86888299 8=0xe000000 9=0x0 10=0x200 …
gpufs: fbd dma clean … surface=0x…+0x10000
gpufs: draw tiler PASS … / gpufs: draw frag PASS …
gpufs: fbd dma inval surface=0x…+0x10000
gpufs: quadtest surf 128x128 -> TL 0xffff0000 TR 0xff0000ff BL 0xff00ff00 BR 0xffffffff ok
```

`test_gpufs_fbd.py <log>` must then report `PASS` with 8 quads (seven
scanout draws plus the surface draw).  A `WRONG` verdict names the
quadrant; a missing `draw surf target` means the ctl did not reach mode 11;
a `draw: cannot map the surface` is the surface chunk or its page table.

Run 23 passed on image `1aaa9122…`: the quadtest reported all seven quads
and `HARVEY-ARM64 GPU QUAD PASS`, and `surface 128 128` reported
`quadtest surf 128x128 -> TL 0xffff0000 TR 0xff0000ff BL 0xff00ff00
BR 0xffffffff ok`.  The logs are `testdata/quad-fbd-hw23.log` and
`testdata/quad-fbd-hw23-surf.log`.  The bisect image `831269c0…` (the
per-VA level-3 table, no surface mode) also passed the quadtest, so the
run-21/22/23 GPU path is clean.  Two earlier attempts on the same image
wedged after commands were typed immediately at the prompt (no or only the
first quadtest output); a third boot with about ten seconds after the
prompt passed.  That is recorded as an open boot/console-timing risk, not a
reproduced code fault.

## The display handoff and its fence

`echo present > /srv/gpu/ctl` renders the textured quad into a
scanout-sized surface (1920x1080, stride 7680, from `/dev/display/ctl` and
`/dev/display/phys`) and hands that surface to the VOP.  The handoff is the
same Smart0 window with a different framebuffer: `vop2present()` maps the
surface into the VOP's IOMMU at an alternate IOVA (`PresentIova0`
`0x20000000` / `PresentIova1` `0x30000000`, ping-pong, the same mapping
path `fbmap()` uses for `FbIova`) and stages the fields `window()` owns in
one update:

| access | vendor / TRM source | RE finding |
|---|---|---|
| `Smart0Region0Ctrl` `0x1c10`, bit 0 | `rockchip_drm_vop2.h:295` (`RK3568_SMART_REGION0_CTRL` = `0x10` from the Smart0 base); `rockchip_drm_vop2.c:2069` `vop2_win_enable`, `:6932` `vop2_plane_atomic_update` | bit 0 is the window enable, 0 = off, 1 = on.  Never written 0: the address and the enable are staged in the same update and one config done commits both, as the vendor plane update does.  The register is shadowed until that commit and takes effect at the frame sync |
| `Smart0YrgbMst` `0x1c14` | `rockchip_drm_vop2.h:296` (`RK3568_SMART_REGION0_YRGB_MST` = `0x14`); `rockchip_drm_vop2.c:6932` sets `yrgb_mst` in the plane update | 32-bit RGB master address, the VOP-IOMMU IOVA; no enable or flag bits in this word.  Written with the ping-pong IOVA (`PresentIova0`/`PresentIova1`) before the config done |
| `VopCfgDone` `0x000` | `rockchip_drm_vop2.h:199` (`RK3568_REG_CFG_DONE` = `0x000`), `:356` (`RK3568_VOP2_GLB_CFG_DONE_EN` = bit 15); `rockchip_drm_vop2.c:1834`, `:1840`, and the frame-sync wait `:1628` `vop2_wait_for_fs_by_done_bit_status`, bit meaning `:1618` | exactly one write, `0x8001` = global enable (bit 15) | VP0 (bit 0).  The vendor ORs in pending VP done bits; ours is VP0-only.  The write is staged; after it VP0's bit stays set until the frame it applies to is scanned, then clears.  `vop2present` polls that bit (100 ms bound) and only reports success after it clears — the hardware frame-sync acknowledgment |
| VOP IOMMU (not a VOP register) | `sys/src/9/aarch64/rkiommu.h:62-63`; `vop2.c:fbmap` | map the surface PA at the alternate `PresentIova0`/`PresentIova1` slot first; the window is still scanning the other slot, and the previous slot is unmapped only after the frame sync, so a scanout fetch never points at an unmapped page.  The boot framebuffer's `FbIova` (`0x10000000`) mapping is left alone |

The Smart0 block base `0x1c00` is the TRM's VOP2 Smart0 register block
(RK3568 TRM Part 2, VOP2 chapter, register map); the vendor header gives
the offsets from it.  No other timing, format or layer field changes: the
surface has the display's geometry, stride and XRGB8888 format, so the
window descriptor is the proven one.  The VOP reads the surface through its
own IOMMU, not through the GPU's.

The fence has two levels.  The GPU side is already synchronous: `submitat`
waits for the tiler and fragment jobs and `JS_CONFIG` ends each with a cache
clean/invalidate, so the ctl write returning means the pixels are in DRAM.
The display side is the VP0 config-done bit: `vop2present()` writes the one
`VopCfgDone`, polls the bit until it clears (the frame-sync
acknowledgment), and only then unmaps the previous ping-pong IOVA.  gpufs
prints `sync=ok` only when the `fb` write returns success, and reads
`/dev/display/events` (`frame N`) before and after to show the software
sequence advanced:

```text
gpufs: quadtest surf 1920x1080 -> TL 0xffff0000 TR 0xff0000ff BL 0xff00ff00 BR 0xffffffff ok
gpufs: present pa=0x… frame=N->N+1 sync=ok ok
```

`sync=ok` is the hardware acknowledgment that the staged update took effect
at a frame sync; the `frame` counter is a software companion bumped by the
handoff.  Neither is a VBLANK interrupt: a true per-frame fence still needs
the VOP frame interrupt, which is the next slice.

`util/arm64/test_vop_present.py` is the host gate for the order: it reads
`vop2present` and requires no window-disable write, the address and enable
staged before exactly one config done, the VP0 bit polled after it, and the
old IOVA dropped only after the sync; `--self-test` feeds it the old
disable/commit/enable order and requires rejection.

`test_gpufs_fbd.py` checks the presented draw like any surface draw (the
target base/stride/size, the tile bound, the RSD and texture pointers, the
clean/invalidate pair), requires the rect to be the display geometry, the
presented PA to be the surface's, the frame sequence to advance, and the
`ok` verdict.  Its self-test rejects a handoff that leaves the sequence
unchanged.

### Board run 24

```text
mkdir /mnt/fb
mount /srv/gpu /mnt/fb
echo present > /mnt/fb/ctl
```

Expect `gpufs: ctl present`, `draw mode 11`, `draw surf target 0xe000000
pa 0x… stride 7680 rect 0,0 1920x1080 src 0xb000000`, the usual descriptor
lines, `gpufs: quadtest surf 1920x1080 -> … ok`, the kernel's `vop2:
present iova 0x… pa 0x… sync`, and `gpufs: present pa=0x… frame=N->N+1
sync=ok ok`; the monitor should show the four-quadrant texture scaled full
screen.  `fbdump` afterwards reads `/dev/display/data`, which now refers to
the presented surface.

## What is next

1. **A real submit interface.**  `clear`, `blit` and the quad verbs are
   debug verbs.  The display service needs a buffered submission path: a
   shared surface, a job that fills/copies it, a fence to wait on before
   the CPU path touches the same pixels, and a queue rather than one
   synchronous submit.  `JS_CONFIG` already asks for end-of-job cache clean
   and invalidate, so completion means the pixels are in DRAM.
   The shared surface (mode 11) and the display handoff (`present`, with
   the VOP IOMMU remap and the display-sequence fence) are implemented; a
   submit queue and a VBLANK fence (the VOP frame interrupt) remain.
   composited surface from the same DMA pool the GPU can map, blit with the
   GPU, and keep the CPU memdraw path as the fallback when submission fails.
3. ~~**An arbitrary-rect blit.**~~  Done by the textured quad: the quad's
   geometry is the destination rectangle and the per-vertex UVs are the
   source rectangle (`quadtex x y w h [u0 v0 u1 v1]`), so one shader blits
   any source rectangle into any screen rectangle without recompiling.
   What is still missing for the display service is only a call-site
   convenience: passing the rects through a uniform buffer instead of
   writing the attribute buffer.
4. **DVFS and thermal.**  GPU OPPs are in the DTS and the RK809 can set
   `vdd_gpu`; neither is wired to a devfreq/thermal policy.

The board's PD_GPU, clock gates, resets, MMU, job manager and scanout path
are all reachable from a userspace 9P driver, and the GPU now produces
pixels that the VOP2 scans out.
