# Stage 4C — 2D Compositor Foundation

## Objective
Introduce a small, bounded 2D composition layer above the validated Stage 4A framebuffer API. This stage builds reusable display primitives; it does not implement the final desktop shell or reproduce the approved desktop design yet.

## Architecture rules
- The Stage 4A framebuffer API remains the only display-memory write boundary.
- UI surfaces are caller-owned, immutable source buffers; the compositor allocates no memory.
- Surface pixels use 0xAARRGGBB and are alpha-composited into the destination framebuffer.
- Signed placement coordinates permit partial off-screen surfaces; clipping must be overflow-safe.
- No hardware GPU, USB, or physical display support is implied. A PS/2 auxiliary mouse path is implemented; this does not qualify physical display hardware.
- Kernel builds remain freestanding C with warnings treated as errors.

## Implemented foundation
- Bounded surface descriptors with explicit dimensions and stride; opaque and transparent pixel handling with integer alpha blending.
- Overflow-safe clipping for negative and off-screen layer placement.
- Bounded layer collection with stable back-to-front ordering, visibility, focus, raise/move/remove operations, and damage tracking.
- Keyboard events delivered only to the focused visible layer.
- Pointer hit-testing from the topmost visible layer, layer-relative coordinates, left-button focus/raise behavior, and focus clearing when clicking outside.
- PS/2 auxiliary-port initialization, IRQ12 (PIC slave IRQ4) registration, three-byte packet decoding, sign/overflow handling, screen-bound clamping, and a bounded event queue drained outside the ISR.
- Host tests cover surface composition, layer behavior, keyboard delivery, pointer routing, mouse packet decoding, and queued mouse-to-compositor callback delivery.
- Production QEMU boot self-test asserts compositor pointer routing. QEMU logs confirm `PS2_MOUSE_INIT_OK` and `COMPOSITOR_POINTER_ROUTING_OK` across fresh boot, persistent reboot, and no-disk boot.

## Scope boundary
This is a compositor and input foundation, not a live graphical desktop. The kernel does not yet instantiate a desktop session or owner-approved window manager/dock. Physical mouse movement into a running application has therefore not been demonstrated.

## Completion policy
Stage 4C foundation is complete after its host tests, production kernel build, QEMU boot/reboot/no-disk checks, Boot Pipeline, CodeQL, and source review pass. The live desktop session remains a later Stage 5 deliverable.
