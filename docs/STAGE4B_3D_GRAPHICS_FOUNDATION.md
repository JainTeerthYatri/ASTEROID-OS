# Stage 4B — 3D Graphics Foundation

## Status

- Owner approval: received on 3 December 2026.
- Work branch: `stage4b/3d-graphics-foundation`.
- Parent: `stage4a/display-foundation`.
- Integration target: Stage 4A branch first; this is a stacked change and must not bypass the Stage 4A framebuffer foundation.
- `main` and `management-asteroid-os` remain untouched by Stage 4B.

This document defines the engineering boundary and acceptance criteria. It does not claim that a renderer or GPU driver already exists.

## Product requirement

ASTEROID OS has two owner-approved final visual designs: the cinematic space boot screen and the 3D glassmorphism gaming/AI desktop. They are final product requirements, not suggestions to redesign. The graphics stack must eventually reproduce those compositions while keeping controls and panels functional.

## Stage 4B objective

Establish a small, testable 3D graphics foundation that can run before any desktop shell exists. The first implementation must have a deterministic software reference path so that geometry and rasterization can be validated in QEMU without pretending that a hardware GPU driver is available.

## Architecture boundaries

1. **Framebuffer output:** use the validated Stage 4A framebuffer API as the only initial display-memory boundary. Do not duplicate raw framebuffer writes in the renderer.
2. **Math layer:** freestanding C vector and matrix operations with explicit coordinate conventions, finite/range checks where needed, and no dependency on hosted libc or floating-point SIMD.
3. **Scene/camera layer:** define a minimal camera and vertex representation with documented right-handed/left-handed and clip-space conventions before implementing projection.
4. **Reference renderer:** begin with a bounded CPU implementation. GPU acceleration is a separate future backend and must only be reported as supported after hardware discovery, driver initialization, and rendering tests.
5. **Memory safety:** all dimensions, strides, buffer sizes, and index calculations must be overflow-checked; allocations must have explicit ownership and bounded failure behavior.
6. **Performance:** correctness comes first. Add measurable frame-time/pixel-count instrumentation before optimization. No unsupported FPS promises.

## Planned implementation sequence

- [ ] Define graphics types and coordinate conventions.
- [ ] Implement and unit-test vector and matrix primitives.
- [ ] Implement camera transform and projection with documented clipping rules.
- [ ] Add a bounded software triangle/depth-buffer reference path.
- [ ] Add a small deterministic 3D test scene rendered through the Stage 4A framebuffer.
- [ ] Add serial success/failure markers and CI assertions.
- [ ] Verify normal, malformed-input, and boundary cases in the production QEMU pipeline.
- [ ] Run CodeQL and review the resulting diff before requesting Stage 4B completion.

## Explicit non-goals

- No 2D desktop compositor or traditional desktop UI.
- No claim of Vulkan, OpenGL, Direct3D, or GPU acceleration.
- No vendor-specific GPU driver in this stage.
- No boot or desktop redesign: the two approved visual designs remain unchanged.
- No merge to `main`; promotion remains a separate owner-approved action.

## Completion criteria

Stage 4B is complete only when the math and reference renderer are implemented, deterministic tests pass, QEMU validates the rendering path, CI and CodeQL are green, and the changes are reviewed. A planning document or successful compile alone is not completion.
