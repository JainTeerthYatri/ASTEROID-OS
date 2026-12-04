# Stage 4C — 2D Compositor Foundation

## Objective
Introduce a small, bounded 2D composition layer above the validated Stage 4A framebuffer API. This stage builds reusable display primitives; it does not implement the final desktop shell or reproduce the approved desktop design yet.

## Architecture rules
- The Stage 4A framebuffer API remains the only display-memory write boundary.
- UI surfaces are caller-owned, immutable source buffers; the compositor allocates no memory.
- Surface pixels use 0xAARRGGBB and are alpha-composited into the destination framebuffer.
- Signed placement coordinates permit partial off-screen surfaces; clipping must be overflow-safe.
- No hardware GPU, mouse, USB, or physical display support is implied.
- Kernel builds remain freestanding C with warnings treated as errors.

## Initial increment
- Bounded surface descriptor with explicit dimensions and stride.
- Opaque and transparent pixel handling plus integer alpha blending.
- Destination clipping for negative and off-screen coordinates.
- Host tests for RGB output, alpha behavior, clipping, and invalid descriptors.

## Remaining sequence
- [ ] Window/layer data model and stable z-order
- [ ] Damage-region tracking and bounded redraw
- [ ] Keyboard focus and pointer-event routing after input capabilities are audited
- [ ] QEMU integration, serial assertions, and full CI/CodeQL review

## Completion policy
Stage 4C is not complete until its full implementation, host tests, QEMU integration, CI, CodeQL, and review pass. A surface-blit primitive alone is only the first increment.
