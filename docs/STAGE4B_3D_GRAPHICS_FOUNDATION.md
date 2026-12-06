# Stage 4B — 3D Graphics Foundation

## Status

- Owner approval: received on 3 December 2026.
- Development and integration branch: `management-asteroid-os`.
- Stage 4A framebuffer foundation: integrated and QEMU pipeline passed.
- Stage 4B implementation and integration: **complete on `management-asteroid-os`**. The bounded CPU reference renderer, deterministic scene, host tests, production QEMU assertions, and CodeQL analysis have passed.
- Final review correction: the test scene now applies the virtual viewport's 320:200 aspect ratio to horizontal projection, avoiding a stretched perspective image.

This document is a specification and progress record, not evidence that a complete renderer or GPU driver exists.

## Product requirement

ASTEROID OS has two owner-approved final visual designs: the cinematic space boot screen and the 3D glassmorphism gaming/AI desktop. They are final product requirements, not suggestions to redesign. The graphics stack must eventually reproduce those compositions while keeping controls and panels functional. No visual substitutions or redesigns are authorized.

## Stage 4B objective

Establish a small, testable 3D graphics foundation that can run before any desktop shell exists. The first implementation must have a deterministic software reference path so that geometry and rasterization can be validated in QEMU without pretending that a hardware GPU driver is available.

## Architecture boundaries

1. **Framebuffer output:** use the validated Stage 4A framebuffer API as the only initial display-memory boundary. Do not duplicate raw framebuffer writes in the renderer.
2. **Math layer:** freestanding C vector and matrix operations with explicit coordinate conventions, finite/range checks where needed, and no dependency on hosted libc or floating-point SIMD.
3. **Scene/camera layer:** right-handed world (+X right, +Y up, +Z toward viewer), row-major matrices, column vectors, a camera looking along its `forward` basis, and view space looking down -Z. Camera basis vectors must be orthonormal.
4. **Projection/clipping:** perspective projection maps to homogeneous clip coordinates; the clip volume is `-w <= x,y,z <= w`. Triangle polygons are clipped against all six planes with bounded storage and checked fixed-point intersections.
5. **Reference renderer:** begin with a bounded CPU implementation. GPU acceleration is a separate future backend and must only be reported as supported after hardware discovery, driver initialization, and rendering tests.
6. **Memory safety:** all dimensions, strides, buffer sizes, and index calculations must be overflow-checked; allocations must have explicit ownership and bounded failure behavior.
7. **Performance:** correctness comes first. Add measurable frame-time/pixel-count instrumentation before optimization. No unsupported FPS promises.

## Implemented and tested in source

- [x] Q16.16 fixed-point types, vector operations, matrix multiply, and homogeneous vector transform.
- [x] Camera view matrix construction with orthonormal-basis validation.
- [x] Right-handed perspective projection with caller-supplied horizontal/vertical scales and positive near/far planes.
- [x] Homogeneous clip-point classification, including invalid/non-positive `w`.
- [x] Sutherland-Hodgman triangle clipping against all six homogeneous planes.
- [x] Bounded polygon buffers, checked intersection arithmetic, and output atomicity on failure.
- [x] Bounded integer-edge software triangle rasterizer with winding normalization, viewport clipping, constant RGB output, and caller-owned Q16.16 depth buffer.
- [x] Host tests for camera/projection/clipping and rasterizer coverage, winding, depth ordering, degenerate input, and invalid targets.
- [x] Freestanding kernel build includes the shared math, clipping, and rasterizer implementations.

## Remaining implementation sequence

- [x] Add a small deterministic 3D test scene rendered through the Stage 4A framebuffer.
- [x] Add serial success/failure markers and QEMU rendering assertions.
- [x] Verify production boot, persistent reboot, and no-disk boot in QEMU; the scene-render marker is present in each production log.
- [x] Run graphics host tests, the full Boot Pipeline, and CodeQL; all passed on the reviewed commit.
- [x] Review implementation, integration points, buffer bounds, framebuffer writes, and release documentation.

## Explicit non-goals

- No 2D desktop compositor or traditional desktop UI.
- No claim of Vulkan, OpenGL, Direct3D, or GPU acceleration.
- No vendor-specific GPU driver in this stage.
- No boot or desktop redesign: the two approved visual designs remain unchanged.
- No GPU acceleration or physical-hardware compatibility claim; this milestone validates the software reference path in QEMU.

## Completion criteria

Stage 4B is complete only when the math and reference renderer are implemented, deterministic tests pass, QEMU validates the rendering path, CI and CodeQL are green, and the changes are reviewed. A planning document or successful compile alone is not completion.
