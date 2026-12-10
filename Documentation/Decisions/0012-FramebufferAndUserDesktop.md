# ADR 0012: Linear Framebuffer Mapping, Unified Input Events, And User-Space Desktop

- **Status:** Accepted
- **Milestone:** Milestone 12 — Graphics And Desktop

## Context

Milestone 12 Requires A Framebuffer Interface, Graphics Primitive Layer, Input Event Abstractions, Window Manager, Minimal GUI Toolkit, And Desktop Utilities While Ensuring The Kernel Contains No Unnecessary Application Or Desktop Logic.

## Decision

1. **Map Linear Framebuffer To User Space (`SYS_GFX_MAP`):**
   - Preserve Framebuffer Memory (`MEMORY_REGION_FRAMEBUFFER`) Outside Allocatable PMM Frames And Map Its Pages Into The Calling Desktop Process At `0x0000400000000000` With `VMM_FLAG_USER | VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE`.
   - Because `vmm_destroy_address_space()` Reclaims Only Lower-Half Intermediate Page Tables Without Freeing Leaf Framebuffer Memory, Teardown On Normal Exit Or CPU Fault Leaks Zero Frames.
2. **Unified `DosInputEvent` Stream (`PS/2 Keyboard` + `PS/2 Mouse` + `COM1` Fallback):**
   - Normalize `IRQ1` Keyboard, `IRQ12` Auxiliary Mouse Packets, And `IRQ4` Serial Keys Into `DosInputEvent` (`INPUT_EVENT_KEY`, `INPUT_EVENT_MOUSE_MOVE`, `INPUT_EVENT_MOUSE_BUTTON`) Polled Via `SYS_INPUT_POLL`.
   - Keyboard Navigation (`Tab` Window Focus Switch, Arrow/Cursor Keys, `Space`/`Enter` Widget Activation) Complements Mouse Pointer Control Both In QEMU Display Windows And Headless Automated Tests.
3. **100% User-Space Graphics & Window Manager:**
   - All `32`-BPP Drawing Primitives, `8x8` Font Rendering, Window Compositing, Widget Hit-Testing, And Desktop Utilities Execute In Ring `3` Inside `/System/Desktop.elf`.

## Consequences

- Kernel Code Remains Small And Hardware-Focused.
- Crashing Or Restarting `/System/Desktop.elf` In Ring `3` Cannot Crash The Kernel Or Leak Memory.
