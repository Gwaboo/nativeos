# Shared display pipeline

The boot menu and Native are separate EFI programs. They compile the same C headers and use the same CPU output path. The boot program loads prepared animation records. Native records live graphics after the firmware handoff. Neither program hands a pointer to its drawing state to the other.

```text
Menu.efi                                      Native.efi
Motion.bin + countdown                        Dashboard or desktop scene
       |                                                |
       |                                      Record text, boxes, plots and cursor
       |                                                |
       |                                      Compare layer instructions
       |                                                |
       |                                      Clip old and new bounds
       |                                                |
       |                                      Reconstruct two 256-pixel strips
       |                                                |
       +-------------------> display_span <-------------+
                             compare when old pixels exist
                             stream full changed blocks
                             write individual differences
                                       |
                                display_finish
                                       |
                               GOP framebuffer
```

## Drawing a live view

At 1920 × 1080 the desktop uses a 2560 × 1440 grid. One unit maps to 0.75 physical pixels. Files opens at 558 × 378 pixels with a 21-pixel title bar. The taskbar anchors each end to the corresponding edge. Pointer hit testing uses the inverse of the same transform. Panel content and charts use nested viewports. The font includes hinted glyphs at 11, 12, 13 and 14 pixels so text stays sharp at compact sizes.

The boot processor owns the renderer. Take a snapshot of changing values before drawing. Keep hardware I/O and time reads outside the rasterizer. Drawing a strip twice with the same state must produce the same pixels.

1. Bind the firmware framebuffer once with `screen_open` and reserve `canvas_bytes()` for `canvas_init`. The memory must remain available after exiting boot services.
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

The compositor reconstructs the old and new appearance of each changed region from commands and the optional wallpaper. It clips rectangles to the screen and skips spans already covered by earlier rectangles. The CPU backend compares strips in RAM. It never needs to read back from the hardware framebuffer. The current implementation allows 64 layers, 5,120 operations and ten plots of up to 425 samples per recorded scene. Each glyph consumes one operation. Keep large static images in the base layer.

## Prepared animation

The menu submits its changed 16-pixel tiles and countdown rows using `display_span` with a null previous span. The asset already encodes which tiles need updating. The menu retains the two-second selection period, keyboard handling and pacing. It does not allocate a Native canvas. Firmware console messages and the independent recovery application continue to use UEFI text services.

## Memory at 1920 × 1080

| Allocation | Previous dashboard | Shared renderer | With optional wallpaper |
| --- | ---: | ---: | ---: |
| Page allocation for renderer | 16,212 KiB | 180 KiB | 180 KiB |
| Optional 32-bit wallpaper | 0 | 0 | 8,100 KiB |
| Total | 16,212 KiB | 180 KiB | 8,1180 KiB |

The 180,336-byte canvas includes both command lists, chart samples, damage rectangles and 2,048 bytes of strip storage. Forty-five 4 KiB pages cover this canvas. These figures exclude application state, stack, image decoding, EFI code, the firmware-provided framebuffer and the separate menu animation asset. The hardware display surface already exists. Its pitch may include padding.

## Backend boundary

- `frame.h` defines the surface, color mapping and blending.
- `gop.h` validates the UEFI surface before use.
- `canvas.h` records and compares layers.
- `raster.h` samples glyphs, boxes, charts and the cursor.
- `strips.h` clips and merges coverage during composition.
- `span.h` owns writes and the completion fence. It uses aligned 64-byte stores for fully changed blocks and scalar writes for partial blocks.

A future accelerator can consume span submissions here. It must copy or consume scratch pixels before their reuse, preserve draw order and implement completion. Accelerating rasterization itself would also require a command consumer. The current implementation has no GPU driver or vertical blank synchronization.

## Verification

From the repository root run `bash source/native/check.sh` for host tests and `bash source/native/check-storage.sh` for the instrumented VM. See the project guide for dependencies. Native opens on the desktop. The host fixture runs the same controls against simulated hardware and checks idle writes, restoration, overlapping windows, input, removable storage changes and command overflow. The VM exercises the post-handoff USB path and file preview.

To render PNG previews with sample readings, install libpng development headers and run the following from source/native after building. Supply the release wallpaper or omit the two arguments for a black base.

```sh
mkdir -p build/desktop
gcc -O2 -Wall -Wextra -Werror -I. -Ibuild -DPREVIEW tests/desktop_test.c -lpng -o build/desktop/preview
build/desktop/preview --wallpaper ../../EFI/OptiPlexLab/Alpine.bgrx
```
