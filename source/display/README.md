# Shared display pipeline

The ISO menu, installed menu, Dell lab launcher, Linux installer and NativeOS desktop compile the same C drawing code. Each environment owns its canvas. The UEFI, Linux and native adapters supply a framebuffer and input events.

```text
UEFI chooser ───┐
                ├─ setup panel ──┐
Linux installer ┘                │
                                 ├─ canvas → changed layers → raster strips → display_span
NativeOS desktop ────────────────┘
```

[chooser.h](chooser.h) handles UEFI keys, selection, countdown and animation. The ISO defaults to Live after eight seconds. Installed and lab menus default to NativeOS after two. Space pauses the countdown. The animation uses firmware timer events and redraws changed layers. The menu no longer loads an animation file or spins between frames.

[panel.h](panel.h) provides the common header, rows and selection highlight. The [installer adapter](../native/media/partition/display.c) binds the Linux framebuffer and restores the text console if graphics are unavailable. The installed desktop takes over the firmware framebuffer directly after the UEFI handoff. Linux remains on the installation media.

## Drawing a live view

At 1920 × 1080 the desktop uses a 2560 × 1440 grid. One unit maps to 0.75 physical pixels. Files opens at 558 × 378 pixels with a 21-pixel title bar. The taskbar anchors each end to the corresponding edge. Pointer hit testing uses the inverse of the same transform. Charts use nested viewports. The font includes hinted glyphs at 11, 12, 13 and 14 pixels so text stays sharp at compact sizes.

The boot processor owns the renderer. Take a snapshot of changing values before drawing. Keep hardware I/O and time reads outside the rasterizer. Drawing a strip twice with the same state must produce the same pixels.

1. For UEFI, bind the firmware framebuffer with `screen_open` and reserve `canvas_bytes()` for `canvas_init`. Only desktop canvas memory must survive the exit from boot services.
2. Optionally bind a read-only wallpaper using `canvas_background`. Pass one tightly packed pixel per visible coordinate in display byte order. The caller owns and validates the image. Call again when replacing the image, even at the same address. A null base gives a black background.
3. Call `begin_frame()` and describe the entire visible scene. It starts with an empty layer. Record shapes and labels in logical 1600 × 900 coordinates. The cursor uses physical pixels.
4. Use `begin_layer()` for each independently changing group. Preserve group order and keep empty groups when hiding a control. Record the cursor last. Unchanged groups are compared as commands and do not cause pixel work.
5. Call `present_frame(0, raster_span)` and check the result. Use a nonzero first argument for a forced full repaint after external changes to the framebuffer. An overflow returns zero and preserves the last successful scene.

```c
begin_frame();
box(0, 0, 1600, 900, 0x09111c);
label(80, 100, 500, 32, 0xeff5fc, "System");
begin_layer();
label(80, 180, 600, 28, 0x56deb3, link_status);
int ok = present_frame(0, raster_span);
```

The compositor reconstructs the old and new appearance of each changed region from commands and the optional wallpaper. It clips rectangles to the screen and skips spans already covered by earlier rectangles. The CPU backend compares strips in RAM. It never needs to read back from the hardware framebuffer. Each scene allows 64 layers, with a default of 6,144 operations and a desktop limit of 12,288. The [plot limits](canvas.h) reserve five traces for four visible CPU charts and RAM. Each trace interpolates 61 readings into 361 positions. Each glyph consumes one operation. Keep large static images in the base layer.

## Memory at 1920 × 1080

| Desktop allocation | Single scanout page | With page flipping |
| --- | ---: | ---: |
| Canvas | 396 KiB | 396 KiB |
| Extra scene | 0 | 196 KiB |
| Total without wallpaper | 396 KiB | 592 KiB |
| Total with the 8,100 KiB wallpaper | 8,496 KiB | 8,692 KiB |

The 404,464-byte desktop canvas takes 99 pages of 4 KiB. It contains two command lists, plot samples, damage rectangles and 2,048 bytes of strip storage. When [page flipping](../native/drivers/gpu/driver.h) is available, a third 200,160-byte scene takes 49 more pages. The totals exclude application state, stacks, decoding, EFI code, hardware scanout buffers and temporary menu storage.

## Backend boundary

- `frame.h` defines the surface, color mapping and blending.
- `gop.h` validates the UEFI surface before use.
- `canvas.h` records and compares layers.
- `raster.h` samples glyphs, boxes, charts and the cursor.
- `strips.h` clips and merges coverage during composition.
- `span.h` owns writes and the completion fence. It uses aligned 64-byte stores for fully changed blocks and scalar writes for partial blocks.

A future accelerator can consume span submissions here. It must copy or consume scratch pixels before their reuse, preserve draw order and implement completion. Accelerating rasterization itself would also require a command consumer. The current display drivers handle scanout. The CPU still renders the scene.

## Verification

From the repository root run `bash source/native/check.sh` for host tests. Build the lab launcher with `bash source/menu/build.sh` before running `bash source/native/check-storage.sh` for the instrumented VM. See the project guide for dependencies. Native opens on the desktop. The host fixture runs the same controls against simulated hardware and checks idle writes, restoration, overlapping windows, input, removable storage changes and command overflow. The VM exercises the post-handoff USB path and file preview. The [Secure Boot test](../native/media/check-boot.py) also compares screenshots of the installer before and after confirmation.

To render PNG previews with sample readings, install libpng development headers and run the following from source/native after building. Supply the release wallpaper or omit the two arguments for a black base.

```sh
mkdir -p build/desktop
gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -I. -Ibuild -DPREVIEW tests/ui/desktop_test.c -lpng -o build/desktop/preview
build/desktop/preview --wallpaper ../../EFI/OptiPlexLab/Alpine.bgrx
```
