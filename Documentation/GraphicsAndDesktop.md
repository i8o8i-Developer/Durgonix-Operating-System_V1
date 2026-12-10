# DOS V1 Graphics, Input Events, And User-Space Desktop (Milestone 12)

## Strict Kernel / User-Space Separation

**DOS V1** Follows A Micro-Mechanism Graphics Model:

- **Kernel Responsibilities (Mechanism Only):**
  - Captures Linear Framebuffer Metadata (`width`, `height`, `pitch`, `bpp`, Channel Shifts, Physical Base) From Firmware/Bootloader (`BootInformation`).
  - Exposes `Framebuffer` Hardware Device Registration (`Kernel/Drivers/Graphics/Framebuffer.c`) And Safe User-Space Mapping (`SYS_GFX_MAP`).
  - Normalizes Hardware Keystrokes (`PS/2 Keyboard IRQ1` + `COM1 Serial IRQ4`) And Pointer Packets (`PS/2 Mouse IRQ12`) Into A Unified `DosInputEvent` Queue (`Kernel/Drivers/Input/InputEvent.c`) Exposed Via `SYS_INPUT_POLL`.
  - Contains **Zero** Window Management, Font Tables, Shape Drawing, Or Application Widget Logic Inside Ring `0`.
- **User-Space Responsibilities (All Policy & Rendering):**
  - `Userland/Graphics/`: Basic `32`-BPP Drawing Primitives (`DosGfx.c`: Pixel, Clipped Fill/Outline Rect, Bresenham Line, Circle) And Embedded `8x8` Bitmap ASCII Font (`DosFont8x8.h`).
  - `Userland/Desktop/Desktop.c` (`/System/Desktop.elf`): Window Manager (Multi-Window Z-Order, Titlebars, Focus Switching, Cursor Rendering), Minimal GUI Toolkit (`GuiButton`, `GuiLabel`, `GuiPanel`), And Initial Desktop Utilities (System Monitor, Live Memory/Network/Clock View, Interactive Action Button, And Input Monitor).

## Graphics & Input System Calls (`ABI Version 1`)

| Number | Name | Signature | Behavior |
|---|---|---|---|
| `20` | `SYS_GFX_INFO` | `int64_t sys_gfx_info(DosFramebufferInfo *info)` | Writes Linear Framebuffer Geometry And Pixel Shifts |
| `21` | `SYS_GFX_MAP` | `int64_t sys_gfx_map(DosFramebufferInfo *info)` | Maps Framebuffer Pages RW/NX/USER Into Active Process At `0x0000400000000000` |
| `22` | `SYS_INPUT_POLL` | `int64_t sys_input_poll(DosInputEvent *ev, uint64_t timeout_ms)` | Pops Next Unified Keyboard Or Mouse Event (`1`=Event, `0`=Timeout) |
