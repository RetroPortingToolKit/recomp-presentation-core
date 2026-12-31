# recomp-presentation-core

Current licensing and the grant for existing owner contributions are documented in [LICENSE-SCOPE.md](LICENSE-SCOPE.md).

Shared host-presentation provider. The implementation includes Retro-Launcher's GL image pipeline:
uploads and reuse, same-context GPU copies, exact pixel-pair reconstruction,
aspect/integer/DPI geometry, sharp-bilinear prescaling, mipmap reuse and explicit
snapshot observers. The rational host pacing header comes from Genesis; its
clocks never advance guest simulation.

The aspect.hpp header separates the display shape of the original picture
from the width exposed by a wider camera. Use expanded_aspect(target, base,
reference) for projection and visibility. Fit the physical target at presentation.
A target narrower than the base adds no columns. Fit the base with borders
in that case and for scenes that cannot expand.

`layout.hpp` provides exact reduced-aspect, rounded adaptive fit and integer fit
with proportional downscale, inverse pointer mapping and sharp prescale selection.
These retain the GBA adapter's existing geometry policies as explicit functions.
`two_screens.hpp` places the two screens of one console, of any two sizes: stacked
or side by side with an optional gap, one inset in a corner of the other, or in separate windows.
It gives the rectangles to draw, in order and with the inset's opacity, and maps a
pointer back to the touch screen, or to the nearest place on it for a finger that has
slid off. An inset blocks touch on the screen beneath it.
The host owns its windows and draws.

`interpolation.hpp` plans pictures between the finished ones of a source that is slower than
the host's display: which are made, how far they lie between two finished ones, and when each is due.
It has no thread, no device and no clock of its own, and never holds the source up. A picture between
two others is due 8 ms after the later one is finished, or more if the host says that it needs more. Each one that is
missing is counted under one name: left out by the host, a gap of the source, or never planned. Headers that
nobody includes cost nothing: no other part of the library uses it. `interpolation_glsl.hpp` has the
passes that make such a picture out of two finished ones, as Vulkan GLSL for a host that draws them.
Both follow the GameCube engine's scanout interpolation, by the same author; `PROVENANCE.json` names it.

`capture.h` provides SMS/Game Gear's nearest ARGB capture fit, including crop
stride, opaque alpha and centered black bars.

The dependency-free `png.h` encoder retains its deterministic legacy ARGB-to-RGB
output. `rp_png_write_rgba` and `rp_png_write_rgba_sink` accept borrowed RGBA8
pixels with a byte stride and preserve alpha in a color-type6 PNG. The host
keeps geometry, cropping and capture timing; no presenter or frame pacer is
required to use either encoder.

The optional `sdl2.h`/`src/sdl2.c` backend borrows an existing SDL2 renderer and
owns upload texture reuse, bounded allocation halving, a cached sharp target and
an even copy that gives every source pixel the same area at any size ratio.
Compile that C source into an existing SDL2 host and use the public include
directory; the base library acquires no SDL dependency. The host retains windows,
renderer/context lifetime, pixel production/color grading, UI, clear/present and
pacing. Resident game textures stay borrowed. Destroy the backend before its
renderer. Filtering may be explicit or inherit the existing SDL quality hint.
The GBA and SMS/Game Gear adapters call this same backend. Its software-surface
fixture compares real pixels across three upload formats, cropped and sharp
copies, filtering and resize lifetime without creating a desktop window.

`Presenter` owns one session. The frontend supplies its existing window/context
open/close/current, GL procedure resolver, draw and swap callbacks. This keeps
recomp-ui and the frontend in control of windows and menus. There is no SDL or
ImGui dependency and the library creates no extra player window. GL procedures
are resolved per session rather than cached across unrelated contexts. The GL
host supplies ordinary pixel-transfer state: no bound pack/unpack buffers, zero
row lengths and row/pixel skips. The image pipeline changes texture bindings and
alignment; hosts isolate that state at their existing presentation boundary.

Hosts without compatible GL delivery can supply the portable CPU RGBA callback
under the same interface. That path supports snapshots and exact pixel pairs;
optional sharp-bilinear filtering uses ordinary bilinear presentation there.
The GPU path never reads pixels back during steady prepare/present. Snapshot is
an explicit observer and requires framebuffer support on the GL backend; an
empty result with zero dimensions reports unavailable capture.

Prepared CPU pixels are borrowed until upload/close. Textures remain owned by
their session and may only be used in its current host context. Calls on one
session must be serialized and callbacks must outlive it. On context loss, the
host owner must reclaim the context during teardown. Same-context GPU copies
never transfer process-local texture names across a transport.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --timeout 0
```

Use `add_subdirectory` and link `retro-runtime::presentation`. The implementation
requires C++17. `retro_presentation/pacing.h` is also usable from C; the host frame
API is `retro_presentation/presentation.hpp`. This source package is intended for
the existing Retro-Runtime/recomp-ui host boundary. Guest GPU commands, game
shaders, device timing and simulation scheduling remain engine-owned.

`retro_presentation/frame_motion.h` makes pictures between a title's own from the
finished ones, for hosts whose title runs slower than the display. It holds the
timing and cut rules (C99) and the shader steps as text for GLSL and HLSL; the host
owns images, passes and presentation. A host that cannot run it shows the title's
pictures unchanged. Its tests replay recorded cadences, run the steps on known
motion in OpenGL and compile them as HLSL shader model 4 and 5.

The tests cover geometry, frame ownership, independent sessions, reset/reopen,
capture, portable fallback, rational pacing and invalid rates. The Windows test
creates an unseen, nonactivating WGL window and checks real upload, framebuffer
copy, cached sharp-bilinear textures, minification and pixel-pair readback. A
readback counter also verifies that steady presentation has no readback calls.
These checks do not establish gameplay acceptance, production window integration,
external-memory portability or a measured runtime improvement.

The image pipeline retains its MIT notice (`LICENSE`). Matthew Stanley's pacing,
layout, capture and SDL2 backend contributions are also offered under MIT; see
`LICENSE-SCOPE.md`. The historical Genesis notice remains in `LICENSES/Genesis.txt`
for provenance. Exact original donor identities are recorded in `PROVENANCE.json`.

## Used by

Public repositories that pin this core as a submodule today:

- [psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp) — Sony PlayStation
- [gbarecomp](https://github.com/mstan/gbarecomp) — Game Boy Advance
- [segagenesisrecomp](https://github.com/mstan/segagenesisrecomp) — Sega Genesis / Mega Drive
- [smsggrecomp](https://github.com/mstan/smsggrecomp) — Sega Master System / Game Gear

---

<p align="center">
  <sub><b>R.A.I.D. — Retro AI Development</b> · a Discord for AI-assisted retro reverse-engineering, decomp &amp; recomp</sub>
</p>

<p align="center">
  <a href="https://discord.gg/Ad9BwSzctP"><img src=".github/raid-discord.png" alt="Join the Retro AI Development (R.A.I.D.) Discord" width="200"></a>
</p>
