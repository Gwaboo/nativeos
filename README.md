# OptiPlex Lab

A dual-boot menu for the Dell OptiPlex 3050. Choose Windows or run a bare-metal desktop after `ExitBootServices`.

[Native website](https://terrafirma2026.github.io/nativeos/) Â· [Native on GitHub](https://github.com/terrafirma2026/nativeos) Â· [Download the tested release](https://github.com/terrafirma2021/nativeos/releases/tag/v20.3) Â· [Previous release without the NVMe probe](https://github.com/terrafirma2021/nativeos/releases/tag/v09)

The [public mirror](https://github.com/terrafirma2026/nativeos) serves the [website](https://terrafirma2026.github.io/nativeos/) from [docs/](docs/) on `main`.

## Hardware discovery and portability

Native collects PCI resources before handoff, then scans PCI segment 0 using the firmware bus list, bus 0 and bridge secondary bus numbers. It caches up to 128 functions. A BAR length of zero means firmware did not supply a verified size. `pci` lists capabilities. `board` reports the active storage interrupt mode.

- Ethernet uses the lowest matching RTL8168H PCI function, checking vendor, device, revision, BAR and XID. Native reads the current MAC from the controller. Native starts a fresh DHCP exchange at boot and whenever the link returns. Other Ethernet chipsets need drivers. An absent or unsupported NIC leaves the desktop and USB running offline.
- NVMe follows the loaded image's device path. GPT identity and geometry still restrict the boot ESP and workspace. Moving a controller does not change write permissions. A different disk needs its own provisioned layout. The first NVMe queue uses MSI-X or MSI when available. Three missed wakes switch subsequent waits to polling. Up to four contiguous workspace reads share one submission doorbell and one DMA lease. Writes and EFI access remain serial.
- [Memory policy](source/native/README.md#memory-policy) verifies the effective write-back type for the Dell page pool and checks Ethernet, NVMe and xHCI register mappings for uncached access. Native uses a private write-combining framebuffer mapping on the supported Intel graphics device.
- The page pool uses conventional memory with write-back capability from the final UEFI map, excluding runtime regions and the first MiB. It supports up to 256 simultaneous allocations on the boot processor. The pool excludes memory reserved at boot. It does not measure installed DIMM capacity.
- The existing CPU frequency controls, three secondary workers, Dell reset method, SSH credentials and disk policy need separate checks on a new PC. Discovery alone does not make another PC compatible.

### USB and board services

Native discovers all xHCI controllers in the PCI inventory during link negotiation, before DHCP. Each accessible controller starts independently. The USB report identifies controllers by PCI address. `usb` lists the interrupt mode, counters, last changed root port, devices and mount names. `irq` includes USB interrupts. `usb start` remains compatible with older clients and is a no-op when the controller is already running.

The controller posts a port status event on connection changes. MSI or MSI-X wakes core 0. Native handles events outside the interrupt handler, allowing 100 ms for a new connection to settle. On unplug it invalidates USB file handles and waits for Disable Slot to finish before recycling the device's pages. An unconfirmed release quarantines those pages until restart. Without an interrupt vector the console loop checks the event ring. Setup and disk transfers use the shared device wait path. A timed-out transfer retires the affected branch.

- Boot keyboard F1 shows the identification banner. Esc clears it. Native accepts a boot mouse or a relative HID mouse with a supported report layout. Buttons 4 and 5 navigate back and forward in Files. See [USB input](source/native/README.md#usb-input) for limits and rate measurements.
- Native reads each xHCI controller's port and slot limits at startup and builds the USB tree as devices connect. It supports up to five external hub tiers with up to 15 downstream ports per hub. The filesystem exposes up to eight USB mounts independently of the device count. A composite receiver can use separate keyboard and mouse interfaces. Arbitrary combinations of device classes and vendor protocols are unsupported. Native uses xHCI DMA for control, interrupt, bulk and supported isochronous audio transfers.
- USB mass storage uses Bulk-Only Transport, LUN 0, 512-byte sectors and 32-bit LBAs. Native selects one data volume on each compatible disk, either directly or on a primary MBR or standard GPT partition. UAS, extended partitions and multiple simultaneous volumes on one device are unsupported. Only attach trusted media. Mount paths are reused after a drive leaves, so check `usb` and `ls /` before copying.
- Settings â†’ Storage marks writable volumes `RW` and protected volumes `RO`. The `usb` report includes write protection or failure reasons. Native checks MODE SENSE, then requires SYNCHRONIZE CACHE or an explicit caching page reporting write-through. A failed transfer or flush blocks further writes on that mount. Close files, finish the SFTP session and run `eject /usb` in SSH. Wait for `Safe to remove`. Reconnect to mount again. Power loss or removal during a write may require a filesystem check.
- NTFS 3.x writes require a clean volume and a successful hibernation and log check. There is no automatic repair. The [NTFS adapter](source/native/filesystem/ntfs) uses an 8 MiB heap for each mounted NTFS disk. The console exposes ordinary files and folders using ASCII paths. It excludes metadata, encrypted files, reparse points and named streams. System, compressed and read-only files are protected from changes.


`sensors` shows average package power and supported temperature readings. The board's fan remains under firmware control. `watchdog` only inspects state. It never arms or reloads the timer. `sata` reads controller status without submitting disk commands. The graphics path uses the existing framebuffer. Native has no Bluetooth or general GPIO driver. `poweroff` requests shutdown using UEFI runtime services. The Dell shutdown path has not been exercised.

Implementation references include [UEFI runtime services](https://uefi.org/specs/UEFI/2.9_A/08_Services_Runtime_Services.html), [PCI resource information](https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html), [xHCI structures](https://codebrowser.dev/linux/linux/drivers/usb/host/xhci.h.html), [PCH thermal registers](https://codebrowser.dev/linux/linux/drivers/thermal/intel/intel_pch_thermal.c.html) and [Intel TCO registers](https://codebrowser.dev/linux/linux/drivers/watchdog/iTCO_wdt.c.html).

### Sound and Wi-Fi

Open **Settings â†’ Sound** to cycle through detected analog and USB outputs and inputs. Release the output slider to play one short ping at the selected volume. Each channel has its own mute button. Press **O** or **I** to select a channel, **Enter** to cycle ports, **M** to toggle mute and **Left** or **Right** to change the level. **Space** previews the output. The input starts muted. Unmuting starts a local peak meter. Leaving Sound stops capture and mutes the input. Audio samples are neither stored on disk nor sent over Ethernet.

USB Audio Class 1 devices appear automatically when a compatible stream is found. A label such as **USB 2.4.1** identifies the second controller, root port 4 and downstream port 1. Output previews and the local microphone meter support 48 kHz, 16-bit mono or stereo PCM at 1 ms intervals. Devices requiring feedback endpoints, other sample rates, or UAC2/UAC3 are unsupported. The USB input level scales the local meter. It does not change the microphone's hardware gain.

The console commands `audio` and `audio test` report the active codec, available ports, completed previews and interrupts. The second also requests a preview. Use `desktop sound` over SSH to open the controls on the Dell.

The two Dell inputs share one jack. Use **Headset mic** with a CTIA headset or **Mic jack** with a microphone-only plug. The detected routes describe the hardware wiring and do not indicate that a plug is present.

**Settings â†’ Network** shows Wi-Fi controller status. `wifi` reports Intel 8265 hardware and interrupt counters. `wifi verify` reads the Intel API 36 image from `/workspace/firmware/iwlwifi-8265-36.ucode`. `wifi init` runs once per boot. It loads the initialization firmware, reads three sections from the NVM cache, calibrates the radio and tests the runtime image before shutting down adapter DMA. The Dell returned INIT ALIVE over the receive ring after 676,972 bytes of service DMA. Its three replies reported NVM version 0x101b, antenna masks 3/3 and 13 and 33 valid channel flags in the 2.4 and 5 GHz bands respectively. The counts describe hardware capabilities. The physical 8265 returned 17 calibration records, INIT_COMPLETE and runtime ALIVE, then acknowledged all 20 runtime setup commands. The initialization test does not request an over-the-air scan or change Ethernet.

Open **Settings â†’ Wi-Fi** and click **Scan** or press **Enter**. The radio listens for beacons on the channels shared by the NVM and current regulatory profiles. Select a row with the mouse, arrow keys or Page Up and Page Down. Use the wheel or scrollbar for longer lists. Selection highlights a result only. Joining currently requires authenticated provisioning from the workstation. Ethernet still carries SSH and SFTP. The list holds up to 32 distinct printable ASCII names with a channel and privacy flag. Hidden names and unsupported characters are omitted.

Over SSH, `desktop wifi` opens the list on the Dell, `wifi scan` requests a fresh scan and `wifi` shows the state and counts. Names stay on the local screen. A scan automatically releases the adapter when it completes. The first two live scans returned 12 and 11 networks across 38 channels.

Native 20.11 can join a WPA2-Personal network with CCMP-128. The SSH command `wifi select <SSID>` tests association and stops when the router requests authentication. The separate `wifi join` exec request takes binary input on the authenticated channel. Never put a password in the command line. Credentials are session-only. To check the link, read `wifi`, ping the wireless lease from the workstation and confirm the wireless ICMP count rises while the wired counter stays unchanged. The wireless path currently supports DHCP, ARP and ICMP echo. A restart or expired lease requires a new join.

## Connect from the X570

Boot **Bare Metal** and wait for **Port 2222** on the Dell. On the Windows workstation with the client key, open [OptiPlex-SSH.cmd](client/OptiPlex-SSH.cmd). The launcher runs OpenSSH with the dedicated client identity and a pinned host key. It also accepts commands piped from PowerShell.

```powershell
@("status", "net", "exit") | .\client\OptiPlex-SSH.cmd
```

| Command | Result |
| --- | --- |
| `status` | Build, initial APIC ID, uptime, framebuffer resolution and current lease |
| `cores` or `core N status` | Current assignments, last load sample and result counters |
| `core N start` or `core N start fir` | Run Xorshift32 or a five-tap filter on core 1, 2 or 3 |
| `core N benchmark` | Start a one-second Xorshift32 job and return immediately |
| `core N stop` | Stop the job after the current block and retain its result |
| `cpu` | Model, available cores, active boot processor, clock limits and measured frequency |
| `freq` or `freq 2400` or `freq max` | Read the current target and measured frequency, request MHz or select the stock maximum |
| `limits` | Live frequency limit reasons and separate latched history |
| `temp` | Boot core and package temperature, headroom to TjMax and current thermal status |
| `irq` or `clocks` | Clock rate, timer interrupts per core, Ethernet interrupt delivery and sleep counters |
| `jitter` | Sample boot processor timing for 100 ms and count SMIs |
| `irq latency` | Measure timer handler to resumed foreground time during CPU halts, in TSC ticks and ns |
| `io test` | Run one second of paired read-only checks on the boot NVMe and mounted `/usb`, with interrupt, ping and presentation counters |
| `desktop` | Active window, wallpaper, input events and renderer status |
| `gpu` | Connected monitors, desktop dimensions, scanout path, frame and flip counters |
| `desktop display` | Open Display settings on the local desktop |
| `net` | Link speed, DHCP, RX/TX counts, errors, ping replies, DMA mode, buffer swaps, cache lines flushed and TX busy checks |
| `board` | Model, controllers, NVMe interrupts, sleeps and timeouts |
| `pci` or `pci bars` | PCI functions, class, revision, interrupt capabilities or assigned resources |
| `simd` | [Per-core instruction checks and FIR timings](source/native/README.md#64-bit-workers-and-simd) from boot |
| `mem copy` | Compare [scalar, SSE2 and Native copies](source/native/README.md#ram-copies) on warm RAM. Five trials per size. |
| `mem latency` | [Core 0 dependent reads](source/native/README.md#dependent-read-latency) across 16 KiB to 32 MiB. Services the desktop and network between timed slices. |
| `mem` or `mem test` | Managed pages, effective cache types and worker reply size. `mem test` also checks allocation and readback. |
| `rtc` | Boot clock sample advanced by elapsed TSC ticks |
| `sensors` | CPU and chipset temperature, sampled package power and SMBIOS inventory |
| `watchdog` | Read-only WDAT and Intel TCO status |
| `sata` | AHCI ports, negotiated link generation and signature |
| `usb` or `usb start` | Show USB interrupts, hot-plug events, devices and mounts |
| `check /usb` through `check /usb8` | Compare the exFAT allocation bitmap with directory and system references without writing |
| `eject /usb` through `eject /usb8` | Flush and unmount one drive |
| `poweroff` | Request firmware shutdown after the SSH connection closes |
| `nvme` | PCI device, namespace, capacity, sector size and boot read count |
| `fs` | Free and usable bytes on both volumes, workspace status and boot file metadata |
| `ls [dir]` | List workspace entries |
| `cat file` | Preview up to 4096 bytes of text |
| `write file text` or `save file text` | Create or replace a text file. Use names without spaces for these commands |
| `reboot` | Restart the Dell via the platform ACPI reset mechanism |
| `identify` | Draw an identification banner on the Dell |
| `clear` | Remove the banner |
| `help` | Show the available commands |
| `exit` | End this SSH session and keep Bare Metal running |

One connection at a time. SSH supports single commands and a prompt without a PTY (`-T`). Close SSH with `exit` before starting SFTP. Commands are limited to the table above. There is no OS shell, port forwarding, raw disk access or executable loader.

## Running jobs

The boot processor (core 0) always runs the console. Use the SSH prompt to run these jobs together. The benchmark finishes by itself. Read the results with `cores`. Continuous jobs run until stopped or reset, even if SSH disconnects.

```text
core 1 start
core 2 start fir
core 3 benchmark
cores
core 1 stop
core 2 stop
```

The [C worker](source/native/core/cpu/worker.c) and its timer handler run in 64-bit mode. Each core selects its own verified filter implementation at boot. Job placement stays under the callerâ€™s control. Each secondary processor owns its own startup page, stack, command slot and result counters. It runs a block of 1024 samples, publishes a snapshot and checks for stop and frequency changes. The reported longest block includes loop and publication overhead between samples. The two built-in workloads use generated data. New workload code requires a rebuild. SSH accepts job names only.

## Interrupts and deadlines

The four processors have separate interrupt tables and one-shot local timers. Native checks delivery during startup. This Dell uses invariant TSC deadlines. QEMU uses calibrated APIC countdown timers. See [Intel SDM volume 3A, local APIC timer](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf#page=410).

After verifying timer delivery, core 0 accepts device interrupts during normal work, including desktop rendering. The [Ethernet driver](source/native/drivers/ethernet/events.h) keeps the Realtek receive and link interrupts enabled when MSI setup succeeds. The [handlers](source/native/core/interrupts/irq.S) count interrupts, flag pending work and acknowledge the local APIC. The timer can interrupt a device handler. Devices share one priority class and cannot interrupt one another. See [Intel SDM volume 3A, APIC priorities](https://cdrdv2-public.intel.com/835754/253668-sdm-vol-3a.pdf#page=422).

The [event engine](source/native/core/engine.h) combines deadlines on core 0. The [dispatcher](source/native/core/dispatch.h) shares a one-shot timer between the active sources. The [core 0 timer API](source/native/README.md#scheduling-a-one-shot) accepts absolute TSC deadlines and relative delays in ticks, nanoseconds, microseconds, milliseconds or seconds. Desktop telemetry uses cancellable foreground callbacks. Timed SSH commands arm their own wake before yielding. Before waiting, Native checks DMA ownership, pending device work and elapsed time. Core 0 keeps its interrupt table installed and leaves interrupts enabled for live UEFI variable calls. Firmware can mask interrupts internally. Foreground work resumes when the call returns.

Run `irq` twice during activity. It reports callback count and last and worst callback lateness in TSC ticks and nanoseconds. This measures time from the requested deadline to foreground dispatch and includes delays caused by other work. The foreground count includes device and worker reply interrupts delivered outside the halt window. It excludes timer interrupts. Several packets may share one interrupt. Packet handling, UI work and storage completions still run in the foreground. The [shared I/O loop](source/native/core/reactor.h) services timers, TCP, independent DMA and local desktop input while a driver waits. The desktop, console and independent USB controllers have separate resumable tasks. Requests for the same device or volume wait for their owner. Without usable MSI the NIC uses timed checks.

Each other core runs one job at a time. The [execution engine](source/native/core/ENGINE.md) gives each CPU an independent queue. Workers signal core 0 when they publish command replies. The one-second benchmark uses a local deadline callback checked at block boundaries. Continuous jobs run without a periodic scheduler interrupt. There is no general-purpose task scheduler or hard real-time guarantee.

## Desktop

Native opens on the desktop. At 1080p Files opens at 558 Ã— 378 pixels. The title bar is 21 pixels high and the taskbar is 25 pixels high. Tap either Windows key to open or close Start. It acts on release so Win+D can show the desktop without opening Start. Ctrl+Esc also toggles Start. Use the arrows and Enter to launch an app or Esc to dismiss the menu. Drag a title bar to move a window and its bottom-right corner to resize it. Double-click the title bar to maximize or restore. The taskbar shows the network address, SSH state, temperature and clock.

| Key | Action |
| --- | --- |
| Windows key / Ctrl+Esc | Toggle Start |
| F2 | Files at Home |
| F3 | Local console. Type `help` for commands |
| F4 | Monitor with one live graph per core |
| F5 | Settings. Tab and Shift+Tab move between System, Display, Network, Storage, Processor, USB, Sound, Wi-Fi, Device Manager and About |
| F6 | Jump to Settings â†’ System. Enter opens Monitor |
| F7 | Notepad |
| F8 | Computer and mounted drives |
| Win+E / Win+I / Win+R | Computer / Settings / local Console |
| Win+Up / Win+Down | Maximize / restore or minimize |
| Alt+Space / Ctrl+W | Window menu / close |
| F11 | Toggle the local keyboard check on the USB page |
| F9 / F10 | Minimize / toggle maximize |
| F12 or Win+D | Hide the current windows or restore them |
| Alt+Tab / Alt+F4 | Switch / close |

Press **Win+I** then **End** to open Settings â†’ About. The text wraps to the window. Use the wheel, arrows, Page Up, Page Down, Home and End to read it. Click **Auto-scroll** or press **Space** to start or pause. Manual scrolling, leaving About or reaching the last line stops automatic movement. Press F6 to return to System.

The scrollbar appears on the right when content exceeds the available rows in About, Files, previews and Console. Click the track to move a page or drag the thumb. The wheel scrolls the window under the pointer without taking focus. Console follows new output and supports Page Up, Page Down, Ctrl+Home and Ctrl+End.

Home opens the existing `/workspace` directory. Native creates missing Desktop, Documents, Downloads, Music, Pictures, Videos and Trash folders there. Computer opens the list of mounted volumes with free space and local access. Network opens network settings. Remote file shares are not implemented. SFTP paths stay the same.

The desktop shows up to 16 entries from `/workspace/Desktop` alongside built-in launchers. Open Home â†’ Desktop to see the full folder. To create a shortcut, right-click a Home item and choose Desktop shortcut. A `.link` contains a path under `/workspace` and opens a file or folder. It never executes a command.

Files and Settings share navigation controls. In Files, double-click or press Enter to open, Backspace to go up, Left or Right for history and Page Up or Page Down to change pages. Ctrl+L edits the path and Ctrl+A selects the contents. Ctrl+R refreshes. Ctrl+N makes a folder, Ctrl+E renames. Delete asks to move Home items to Trash. Use Move to Home in Trash to recover them into the top level of Home. Removal inside Trash or on a writable USB disk is permanent after confirmation. Changes are limited to the workspace and writable USB folders. EFI is list-only in the local Files window. The local console is a built-in command interpreter. Neither app requires a network session.

The standard USB boot keyboard layout uses US English. Both sets of modifiers work. Caps Lock inverts Shift for letters. Num Lock starts on and Shift reverses keypad mode. With Num Lock off the keypad uses arrows, Home, End, Insert, Delete and paging. Arrow keys also select desktop icons. Enter opens the selection. Repeat starts after 400 ms and runs at about 30 presses per second for text and navigation. Lock LEDs depend on keyboard support.

Notepad opens plain ASCII files up to 8 KiB under Home with `.txt`, `.md`, `.c`, `.h`, `.ini` or `.log` extensions. Other files use the existing preview. Use Alt+F, Alt+E, Alt+V or Alt+H to open File, Edit, View or Help. Arrow keys navigate menu headings and entries. Enter activates and Esc dismisses. Ctrl+N starts a document, Ctrl+O opens Files, Ctrl+S saves and Ctrl+Shift+S saves a separate copy. Enter an absolute Home path in Save as. Ctrl+W prompts before closing unsaved work. Notepad edits one document at a time.

Native tracks writes by volume across local and remote file handles. Notepad rechecks its saved bytes after a change and again at save time. If the file changes or disappears, save to a new path. Same-size edits are detected. A pending Files rename or deletion asks for a refresh after any change on its volume. SSH and SFTP clients can still write independently. These checks do not lock files for other programs. A save stages a sibling `.new` file and temporarily renames an existing original to `.prev`. After a failed save or a power interruption, inspect both files before retrying.

Text fields in Files and Console support arrows, Home, End, Shift selection, Ctrl+Left/Right by word, Insert overwrite, Delete, Backspace and Ctrl+A/C/X/V. The clipboard is local text only. Console Tab completes a unique command prefix. F11 shows currently held keys locally and suspends app shortcuts. Press F11 again to finish. Some keys such as Print Screen and Pause have no desktop action. Media keys, vendor Fn layers and non-boot HID reports are outside this driver.

Over SSH, `desktop` reports the visible app, wallpaper, input counters and frame errors. Use `desktop files`, `desktop computer`, `desktop notepad`, `desktop console`, `desktop monitor`, `desktop settings`, `desktop devices`, `desktop about` or `desktop show` to queue a view change. The last command returns to the desktop.

### Device Manager

Open **Settings â†’ Device Manager** or use the button on System. Select a row for its properties. Click the small plus or minus to expand or collapse a branch. Up and Down move through visible rows. Right expands or enters a branch, Left closes it or selects its parent. Enter and Space toggle branches. Tab returns to the settings sections.

Native groups PCI functions by type and nests USB peripherals under their controller and hub. It reads boot inventory and driver records in memory. USB plug and removal events update the tree. PCI changes require a new boot. Detected devices may have no Native driver. In particular, the graphics adapter can be present while the CPU still draws the desktop. The memory group reports firmware-provided modules separately from the free pages in Native's pool.

### Arrange displays

Open **Settings / Display** or use **Display settings** on the desktop context menu. Select a numbered screen, drag it beside another and choose **Make primary**. The taskbar, desktop icons and open windows move to that screen. The map uses physical pixel dimensions. Scale adjusts text, windows and input together. The displayed mode is the active resolution. An EDID frequency, when available, is a monitor-advertised timing.

| Key | Action |
| --- | --- |
| Left / Right | Select a connected monitor |
| Shift + arrow | Dock the selected monitor to an adjacent edge |
| M | Choose the main display |
| V / H | Cycle resolutions / compatible refresh rates. Hold Shift to reverse |
| Enter | Try the pending mode, or make the selected display primary if unchanged |
| K / Esc during a trial | Keep / restore the previous mode |
| R | Detect outputs |
| + or - | Adjust desktop scale by 25 percentage points |
| Esc during drag | Cancel the move |

The pointer follows the map in desktop pixels. A sideways crossing stays on the same row, and moving up or down stays in the same column. Only the shared part of an edge is open. Motion along an exposed edge slides against it, including fast movements across multiple displays.

When the driver offers modes, select a screen, choose a resolution and refresh rate, then press **Apply**. Choose **Keep** within 15 seconds or Native requests the previous mode. On startup Native looks for the same adapter, connector, monitor and exact mode, including the refresh rate. It applies a confirmed mode only if the current driver still offers it. A disconnected cable or failed link may require a reboot.

Native remembers the four most recently edited display configurations, including the main screen, positions and scale. It matches connectors independently of discovery order. After a cable change the driver can reuse positions for the same connector geometry. A physical timing change needs a fresh monitor identity. Identical screens without unique serial numbers may share an identity.

Choose **Settings > Display > Screen saver** or press **B** on the Display page. Cycle through Off (the default), 1, 2, 5, 10, 15, 30 or 60 minutes. When idle, Native paints the active screens black and leaves the monitors powered. Move the mouse, scroll, click or press a key to wake the desktop. The wake gesture is consumed. This feature provides no access lock.

On supported Skylake graphics, the [display driver](source/native/drivers/gpu/README.md) samples live connector signals at the normal status refresh and checks a change again after 100 ms. Empty ports do not appear as monitors. Settings and Device Manager use the same snapshot. A mirror shares its source screen. A connected display with no usable active surface is listed as inactive. Extending the desktop requires independent active framebuffers from firmware. Changing physical timing currently requires a single qualifying Intel 8086:1912 DisplayPort SST link. QEMU Standard VGA supports resolution changes with the emulator's default refresh. Other outputs keep their boot mode. Native cannot light an unused port or split a clone into independent desktops.

### Local power controls

Press either Windows key or click Native and choose **Restart** or **Shut down**. Cancel is selected first. Use Tab or Right, then Enter to confirm, or click the action. Escape cancels. If Notepad has unsaved text, the dialog offers a return to Notepad. Save or discard the changes and try again. The local menu checks for open file handles and cancels on USB flush failure. These checks apply to the desktop prompt. Existing SSH commands retain their original behavior.

The release includes `EFI/OptiPlexLab/Alpine.bgrx`. Put it beside Native.efi for the 1920 Ã— 1080 wallpaper. Each pixel takes four bytes in blue, green, red, unused order. If absent or invalid in length, Native starts with a solid background. Switching to Solid in Display keeps the image in memory for instant switching. Native remembers the background choice and whether the taskbar clock is visible.

### Saved settings

Native stores display preferences, the blanking timeout, the desktop, the last confirmed CPU speed request and audio choices in two alternating files, `/workspace/.native-settings.0` and `/workspace/.native-settings.1`. Audio follows matching hardware, including the USB port path. The microphone always starts muted and streams stay stopped. Wi-Fi credentials, unsaved documents and open windows are outside these settings.

Changes are grouped for 250 ms. A normal restart or shutdown drains pending settings before leaving Native. If that save fails, Native cancels the power action and displays an error. A second request can proceed without those changes. An abrupt power loss can discard the latest changes. Settings shows a warning if the workspace cannot save. Without a writable workspace, changes last for the session. The older `/workspace/.native-display` layout can be imported when no current record is usable. Native leaves that file intact.

## Live display and frequency

The desktop renders before network setup. The taskbar shows link and DHCP progress. Charts, USB input and telemetry continue during link negotiation and retries. Unplugging Ethernet clears the old IP and ends any SSH or SFTP session. Once the cable is back, wait for a fresh address and Port 2222, then reconnect. An interrupted upload can leave a partial file. Verify the destination before using it.

Settings â†’ System uses the same rows and controls as the other settings pages. It lists the computer, Native version, processor, used and free RAM, and uptime. Network shows addressing and SSH/SFTP state. Processor shows active frequency, temperature and speed controls. Monitor shows the four CPU graphs and RAM history. Storage percentages, free space and totals use the filesystem's usable capacity after overhead. A detected USB disk that cannot be mounted appears with its port and status. If more than two external disks are connected, the external rows rotate every six seconds. `usb` reports raw capacity, filesystem type, mount name and usable space over SSH.

RAM and core graphs sample every 200 ms and keep twelve seconds of history. The RAM trace uses a local vertical scale. It counts memory reserved for the Native image, graphics buffers, console stack, processor and device pages, plus active allocations from the post-handoff pool. It excludes hardware address holes and firmware reservations. `mem` gives the allocation breakdown in KiB. The RAM free value counts unallocated pool pages.

Core 0 reports time outside the empty receive wait. The worker graphs report the fraction spent running jobs. The state can change before the next percentage sample. Speed, temperature and storage refresh about once per second.

The [shared C renderer](source/display/README.md) writes horizontal spans for both the boot animation and live graphics. The menu sends prepared changes. Native records drawing instructions, reconstructs changed areas in two small strips and writes only pixels that differ. The renderer reserves 212 KiB plus 8,100 KiB for the optional wallpaper at 1080p. The CPU output backend has no vertical blank synchronization. Active Clock averages the speed of core 0 while awake using the APERF and MPERF deltas between telemetry updates. The same reading is available in `status`. Insufficient samples appear as `--`. The load graph continues to include the time spent asleep. Read `freq` for the configured target.

Native enables Turbo Boost and requests the stock 31Ã— target at startup on this Dell's i5-6500T. It checks the boot device, CPU identity and supported power controls first. It leaves the CPU's Turbo ratio table, PROCHOT, temperature and power limits intact. The Windows startup task runs separately.

Native uses one shared target. Before handoff it reads the four processor IDs through UEFI MP Services and reserves a startup page per secondary processor. After handoff the boot processor runs Ethernet, display, storage and the console. The other three acknowledge each new target and return to their job or wait using MONITOR/MWAIT where available. Other workers halt until a timer or an interprocessor interrupt wakes them. Acknowledgement means each core read back its request. The measured speed is sampled on the boot processor. The chipset can select a lower ratio as more cores become active.

Native uses Intel Speed Shift on this Dell. The package setting remains enabled until reset. Each change programs the same minimum, maximum and desired performance hint on each core. On a system without HWP the legacy SpeedStep request can result in a different actual speed, especially in the Turbo range. See [Intel desktop power management](https://www.mouser.com/datasheet/2/612/desktop_6th_gen_core_family_datasheet_vol_1-915650.pdf#page=66).

Run these commands in the SSH prompt. An accepted target can differ from the measured speed.

```text
freq
freq 2400
freq max
```

Use whole MHz from 800 to 3100 in 100 MHz steps. A request stays in effect across SSH connections. Once all four cores confirm it and the workspace save completes, Native requests the same target on subsequent boots on a matching, supported processor. The command verifies the target on each core and displays the latest desktop clock sample. That sample can predate a new request. It also shows the CPU's Turbo ratios by active core count. A single running Native thread does not guarantee the processor counts only one core as active. See [Intel power management](https://cdrdv2-public.intel.com/850979/253669-087-sdm-vol-3b.pdf#page=6) and [Skylake Turbo limit status](https://www.intel.com/content/dam/develop/external/us/en/documents/335592-sdm-vol-4.pdf#page=289).

## CPU measurements

Run `cpu`, `temp` or `jitter` in the SSH prompt. The `cpu` command reads the latest active clock shown on the desktop. Package power in `sensors` uses the same sampling window, normally about one second. Neither command waits for a new sample. Native reads the timestamp counter (TSC) rate from CPUID when available. Otherwise it [measures the rate during existing boot work](source/native/boot/clock_calibration.h) using the ACPI power management timer or UEFI timestamp protocol. An eligible Intel processor can supply a nominal fallback rate. Telemetry reads are limited to the matched Skylake processor with the relevant CPU features. Unsupported measurements and invalid temperature readings are reported as unavailable.

`jitter` measures how late the boot processor services 100 Âµs deadlines over a 100 ms window. The desktop and network continue running. Each service pass takes at most one observation. The result reports missed periods separately. Earlier releases measured consecutive timestamp reads in a dedicated loop, so their numbers have a different meaning. The median and 99th percentile use exact nearest ranks over up to 1,000 full-width TSC differences. The maximum preserves the full counter difference too. Counts at 1, 10 and 100 microseconds are cumulative. The SMI count covers the whole sample and cannot identify the cause of any individual gap. The observed maximum is specific to that run and provides no timing guarantee.

`limits` schedules up to 100 live samples over 10 ms. The reply reports the number of samples obtained and the elapsed time. Each count reports how many samples had that reason active. External PROCHOT indicates that the platform requested a frequency reduction. The CPU cannot tell us which component requested it. PL1 and PL2 are power limits. VR refers to the voltage regulator. The sticky log can include earlier events and is never cleared by this command. See the [Intel Skylake limit reasons](https://www.intel.com/content/dam/develop/external/us/en/documents/335592-sdm-vol-4.pdf#page=288).

Register references include the [Intel processor manuals](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html), [Linux coretemp](https://github.com/torvalds/linux/blob/master/drivers/hwmon/coretemp.c) and [turbostat](https://github.com/torvalds/linux/blob/master/tools/power/x86/turbostat/turbostat.c).

## SFTP storage and Native updates

Native 20.3 exposes the following mounts to an authenticated client.

| SFTP path | Dell location |
| --- | --- |
| `/workspace` | `L:\workspace` on the dedicated 20 GiB LABDATA partition |
| `/efi` | Root of the 260 MiB EFI system partition |
| `/usb`, `/usb2` through `/usb8` | FAT12/16/32, exFAT and NTFS, writable when the drive and filesystem checks pass |

Open [OptiPlex-SFTP.cmd](client/OptiPlex-SFTP.cmd). The initial directory is `/` and lists all mounted volumes. Use absolute paths or change directory to a mount. SSH file commands accept the same absolute paths. Relative SSH filenames continue to use the workspace.

```text
put demo.bin /workspace/projects/demo.bin
get /workspace/projects/demo.bin copy.bin
ls /efi/EFI/OptiPlexLab
ls /usb
get /usb/example.txt local-copy.txt
put demo.bin /usb/demo.bin
```

To update Native while the Dell is running bare metal, build on the X570 and upload the resulting EFI application to the existing boot path.

```text
put native.efi /efi/EFI/OptiPlexLab/Native.efi
bye
```

Then run `reboot` over SSH. The boot menu already loads that filename. No change to BootOrder is needed for an ordinary Native update. A download of the installed file can verify its contents before rebooting. Both mounts allow direct writes and deletes. The transfer has no signing requirement or automatic rollback. An interrupted overwrite can leave an incomplete boot file, so let the upload finish before rebooting.

On writable mounts, SFTP v3 supports listings, reads, writes, mkdir, rename, remove and rmdir. Renames stay within a mount and require a new destination. NTFS supports file renames only. Finish any open NTFS file before changing another on the same volume. Parent traversal and client drive prefixes are rejected. Use ASCII names with letters, numbers, spaces and `._-+@()`. The server allows one open file and one directory per connection. The desktop has independent handles. Clean read-only workspace files can overlap in two NVMe request groups. Metadata changes are serialized per volume. Large FAT seeks advance up to 128 clusters per step. Directory listings and read-only exFAT checks also yield between batches. Object locks protect active FAT writers. A busy NTFS volume stays with one client until release. FAT32 limits each file to 4 GiB minus one byte. Files are unencrypted on disk. FAT timestamps are fixed. NTFS uses the firmware clock. SFTP supports 64-bit offsets for exFAT and NTFS. Large files may require resuming within the 15-minute session limit.

For a mixed read test, open `desktop monitor` and run `io test` with a USB drive at `/usb`. Each pair submits a read of the NVMe EFI volume header, reads sector zero on USB and verifies both completions. Native checks the EFI signature and compares the USB data with a reference read. The two requests overlap in software. Their hardware completion order can vary. Native returns to the desktop and TCP after each pair. The timer probe stops after 1,000 qualifying wakes. The read workload runs for one second. The command accepts no sector numbers and returns only counters. An outstanding transfer uses its normal timeout if hardware stalls.

The NVMe driver limits block access to the identified boot ESP and pinned LABDATA slice. Other disk partitions are outside these mounts. Standard files under the ESP, including Windows boot files and Console.key, are visible to the authenticated workstation. Preserve them when updating Native.

FAT and exFAT use [FatFs R0.16](https://elm-chan.org/fsw/ff/00index_e.html). NTFS uses a freestanding build of [NTFS-3G](https://github.com/tuxera/ntfs-3g) linked into Native. Keep its source and licenses with builds. The vendored zssh 0.5.0 adds the authenticated SFTP subsystem request. See the [SFTP v3 draft](https://datatracker.ietf.org/doc/html/draft-ietf-secsh-filexfer-02).

## UEFI boot settings over SSH

`boot` and `boot verify` read BootCurrent, BootNext, BootOrder and the descriptions of referenced Boot#### entries. `boot entry 0002` reads one entry. The following commands verify each change by reading back the affected variable. They report that variable alone. Use `boot verify` for the complete live inventory.

| Command | Action |
| --- | --- |
| `boot next 0002` | Select an existing active entry for the next boot |
| `boot clear-next` | Clear that override |
| `boot order 0002 0001 ...` | Replace BootOrder using existing active entries |

Use the identifiers reported by this Dell. BootNext is normally consumed by firmware on reboot. These commands use UEFI runtime variable services after ExitBootServices. They do not edit ACPI tables, Secure Boot keys or the motherboard BIOS image.

## Boot and recovery

- [Menu 10](source/menu) keeps the original 1.6-second reveal, gives the selection two seconds and fades out for 0.4 seconds. It applies the original animation deltas in order and draws its own countdown. The four-second animation target excludes firmware boot and file loading. Bare Metal is the automatic selection. Space pauses, Up or Down changes selection, Enter starts it and Esc returns to firmware.
- The menu loads `Motion.bin` from `\EFI\OptiPlexLab` on the NVMe EFI system partition. The 1280 Ã— 720 animation is centered on the display. The 256-color frames update only changed parts of the framebuffer. An unsupported video mode or unavailable animation starts Windows.
- [Native 20.3](source/native) saves the framebuffer address before leaving UEFI boot services. The boot processor presents the desktop and owns the Realtek RTL8168H DMA rings. The other processors run selected jobs and handle speed requests. It has no Intel graphics modesetting driver.
- F12 â†’ **Windows NVMe** bypasses the menu. The existing Ventoy [recovery app](source/recovery) can also start Windows. Run [Windows-First.cmd](recovery/Windows-First.cmd) as administrator on the original Dell to put Windows first. The preceding Native and menu builds were retained as `N202.bak` and `M09.bak` on the Dell EFI partition.

## Networking and key handling

The C driver handles DHCP, ARP, ICMP and the Ethernet frames for TCP. The Rust [console](source/native/services/console) uses [smoltcp](https://github.com/smoltcp-rs/smoltcp) and [zssh](https://github.com/TomCrypto/zssh) without an OS runtime. The server accepts one Ed25519 client identity for `lab` on TCP 2222. Any reachable client on the local /24 can attempt the SSH handshake. The user and Ed25519 public key authorize access. Two independently authenticated connections can coexist. The first owns commands and file access. A concurrent SSH connection can run `status`, `net`, `irq`, `help` and `exit` while a transfer is running. Native tracks the return address for each live connection. Reconnecting from a different network adapter uses the same SSH key.

- The workstation stores `lab_ed25519` and `known_hosts` under `%LOCALAPPDATA%\OptiPlexLab`. The launcher expects `192.168.1.223`. If DHCP changes, verify the new address on screen and update both the launcher and the pinned host entry.
- On the Dell, `\EFI\OptiPlexLab\Console.key` is a separate 64-byte file containing the Dell's 32-byte Ed25519 host seed followed by the workstation's 32-byte public key. The EFI partition is unencrypted. Protect physical and administrator access to the drive. Never upload the key file. The release excludes keys and does not automatically pair a new machine. Preserve this file on updates.
- Missing credentials, missing stack space or unavailable RDSEED leave SSH disabled. SSH setup has a 20-second deadline. TCP idle timeout is five minutes. The session ends after 15 minutes or on link loss or DHCP refresh. Reconnect if needed.
- Native no longer transmits startup diagnostics. Use the authenticated console for status and counters. This is experimental lab software for the trusted LAN. Keep port 2222 off the public internet. The embedded SSH library uses classical key exchange.

## Hardware verification

| Dell 3050 check | Result |
| --- | --- |
| Menu 08 | 59.9 FPS over 300 frames at 1920 Ã— 1080 output. Framebuffer update mean 7.39 ms, maximum 9.14 ms. Monitor synchronization was not measured. |
| Native 11.1 | Boot processor initial APIC ID 0, framebuffer 1920 Ã— 1080, 1 Gbps, DHCP 192.168.1.223 |
| Native 20.13 | With the Monitor open, three FIR workers and continuous ICMP traffic, the 100 Âµs test missed 0 of 20,000 periods across two runs. The previous engine missed 56 of 10,000. Worst observed lateness in those windows fell from 1,869,829 ns to 37,175 ns. The separate system-wide callback counter reached 128,211 ns. These observations do not establish a latency bound. |
| Native 20.13 I/O | Across 18 one-second runs, the Dell verified 27,934 NVMe and USB read pairs while the desktop presented 106 frames. A 1,048,713-byte SFTP round trip matched SHA-256. Windows verified 73,643 of 73,648 initial echo replies. An independent follow-up capture matched 27,039 of 27,039 requests. The first five timeouts remain unexplained. |
| Native 20.3 | The Dell opened Settings â†’ About at row 1 of 58 with zero frame errors. Host tests exercised reflow, drag, page clicks, keyboard navigation, automatic scrolling and pause. QEMU delivered a USB wheel event to About. Physical mouse testing is pending. The new build used 18,276 KiB on the Dell. |
| Native 20.2 | All four Dell cores ran 64-bit code and verified SSE2, AVX, AVX2 and FMA. All three workers selected AVX2 for FIR. Three simultaneous workers ran for roughly 3 seconds per build. Combined FIR throughput rose from 1.044 billion samples/s on 20.0 to 6.393 billion on 20.2. Independent checksums matched at start, mid-run and stop. The sampled active frequency was 2,800 MHz on both builds. |
| Native 20.2 checks | Worker 1 measured 380 ns (SSE2), 201 ns (AVX2) and 320 ns (FMA) per 1,024-input filter block at boot. Warm 4 KiB copies took 166 ns with SSE2 and 72 ns with AVX. The 64-byte selected path took 4.21 ns versus 3.88 ns for direct SSE2. Each copy figure is the median of five reports. Three timed jobs finished in 1,000 ms with one interrupt each. SFTP matched SHA-256. Native occupied 18,236 KiB of RAM and 969,578 bytes on disk. |
| Native 20.0 | The Dell verified 4,000 ping payloads and a 524,289-byte SFTP round trip. The NIC reported coherent DMA, zero payload flushes and zero overruns. Compared with 19.9, 32-byte ping p99 fell from 395 to 254 Âµs, while the maximum rose from 1.79 to 4.74 ms. Each build had 2,000 samples per size. Warm 4 KiB copies took 187 ns with SSE2 versus 1,334 ns with the scalar loop (median of five reports). Native used 18,176 KiB, down 516 KiB. |
| Native 20.0 timing | Core 0 sampled 600 windows of 100 ms in each condition. With idle workers the largest gap was 13,973 ns and three gaps reached 10 Âµs. With three Xorshift workers the largest gap was 29 ns. No SMIs were counted during the samples. Network service pauses within each window. These measurements provide no bound on future delays. |
| Native 19.9 | On the Dell, 27 latency sweeps completed in 130â€“135 ms each. Nine sweeps with the other cores idle at a sampled 3.1 GHz gave 1.29, 3.88, 11.53 and 65.07 ns per load for 16 KiB, 128 KiB, 2 MiB and 32 MiB respectively. Repeated at 2.8 GHz with idle workers and with three Xorshift workers. The test returned all 32 MiB of scratch memory. |
| Native 19.8 | Dell verified WB pool, WC framebuffer and UC Ethernet, NVMe and xHCI registers. Normal and DMA32 allocation tests passed. Three concurrent worker benchmarks completed. Desktop returned to Home with zero render errors. SFTP round trip matched SHA-256. Native reported 18,676 KiB RAM, up 32 KiB from 19.5. |
| Native 19.5 | Removed both timed RX waits and the destination-based reread. The Dell acquired DHCP at 1 Gbps. The first timed ping run verified 399/400 replies despite the Dell counting all replies. Follow-ups verified 2,000/2,000 randomized payloads and 400/400 repeat probes. Zero bad RX descriptors or overruns. A 524,289-byte SFTP round trip matched SHA-256. |
| Native 19.4 | Dell booted at 1920 Ã— 1080 with 1 Gbps Ethernet. Host tests verified all four edges of the Ethernet icon across six resolutions and link state changes. The 1080p reference comparison changed only the icon. |
| Native 19.3 | The Dell booted with 1 Gbps Ethernet and 18,644 KiB of Native RAM. SSH opened all four apps with zero rendering errors and the 198,113-byte SFTP round trip matched. The keyboard and external exFAT drive enumerated. Six rendered views matched 19.2 with the version label held constant. Button edges and gaps were tested on the host. The VM tested keyboard, mouse, storage and both boot paths using a Windows loader stub. |
| Native 19.2 | Dell booted with the keyboard and USB drive ready, 1 Gbps Ethernet and 18,696 KiB of Native RAM. Monitor and Settings â†’ System reported zero rendering errors. Host checks covered key usages 4â€“103 and eight modifiers. QEMU exercised both Windows keys, Win+D, Shift, Caps Lock, keypad input, cursor movement and file preview. Physical key coverage and LED behavior remain unverified. |
| Native 19.0 and Menu 10 | The Dell booted the Alpine desktop automatically at 1920 Ã— 1080. At four seconds it reported 18,684 KiB total Native RAM and 1 Gbps Ethernet. SSH opened all four windows and returned to Home with zero render errors. The workspace SFTP round trip matched all 198,113 bytes. Physical USB keyboard and exFAT drive enumerated. Mouse, HID shortcuts, offline startup, file preview and the Windows loader test stub were exercised in QEMU. |
| Menu 09 | Both VM boot paths passed. Timer test checks the two 60-frame numerals and all motion deltas. The Dell booted Native automatically. |
| Native 18.1 | Dell booted at 1920 Ã— 1080 with 1 Gbps Ethernet. SSH, SFTP workspace round trip and exFAT reads across 4 GiB passed. The VM checked offline rendering. Host tests exercised 50 simulated DHCP reconnects and changes of client MAC. |
| Native 17.8 | Dell exFAT write tests on 17.7 included SSH, SFTP, binary comparison after eject and reboot, mkdir, rename and cleanup. Added read-only exFAT allocation checks in 17.8. NTFS writes, protected media and flush failure use synthetic images. The VM checks exFAT and NTFS through the xHCI transport, independent of the SSH test harness. |
| Native 17.4 | The Dell mounted a 058f:6387 USB drive read-only as exFAT. SSH reported the correct large file sizes. SFTP read the first sector, across the 4 GiB boundary and the final sector of a 6,482,409,472-byte ISO. |
| Native 17.2 | Dell xHCI MSI active. The keyboard on root port 2 reconnected and registered two local actions. Free page capacity matched the value before unplugging. Hub, mouse and USB storage tests used emulated devices. |
| Native 17.1 | 16 PCI functions. DMA32 and regular page tests passed. EFI readback matched SHA-256 with 1,201 MSI-X wakes and no timeouts. A 16 KiB SFTP workspace write and read matched. xHCI recognized a boot keyboard on port 2. |
| Native 16.1 | Core 0 active frequency reached 3097 MHz during repeated CPU samples at a 3100 MHz target. With long sleeps between short bursts it varied and stayed above zero. The idle timer and network interrupts remained enabled. |
| Native 16.0 | All four timer counters advanced. Three simultaneous one-second benchmarks each ran about 284 million samples. All 50 pings during a separate three-worker load test returned, with a workstation median of 0.282 ms and maximum of 9.094 ms. No fallback waits, RX errors or overruns observed. A 529,929-byte workspace SFTP round trip matched the original SHA-256. |
| Native 15.1 | Parallel Xorshift, FIR and one-second benchmark. Core 3 completed 283,156,480 samples. SSH remained available, three pings returned and no receive errors were reported. The boot core measured 2794 MHz during four-core activity and 3093 MHz after the workers idled. |
| Shared renderer | All 312 menu views matched the prior menu pixel for pixel. The Windows stand-in and Native handoffs passed in QEMU. |
| Native 14.4 frequency | All 24 targets from 800 through 3100 MHz in one SSH session. Four confirmations per target. The boot core measured 798, 1996 and 3093 MHz at 800, 2000 and 3100. A 2100 MHz request remained in effect across reconnects. |
| Native 14.4 maximum | 100 checks at 3093 MHz APERF/time, 37â€“39 Â°C boot core, no live thermal or power limiting observed. CPU ratio table 31Ã— / 30Ã— / 28Ã— / 28Ã— for 1 / 2 / 3 / 4 active cores. |
| Native 14.4 timing | 100 windows of 100 ms using the maximum target. Median 19 ns, p99 21 ns, largest gap 25 ns, zero SMI count changes during these windows. |
| Native 13.1 limits | 100 runs of 100 checks each. APERF/time about 798 MHz, maximum non-turbo ratio 8x. No active or logged external PROCHOT, thermal, or power limit events observed. Adapter identification remains unconfirmed. |
| Native 13 CPU | i5-6500T, 4 cores and 4 threads, APIC 0 running. CPUID reported 800 MHz base and 3100 MHz maximum. The 10 ms active estimate was 800 MHz. [Intel lists a 2500 MHz base](https://www.intel.com/content/www/us/en/products/sku/88183/intel-core-i56500t-processor-6m-cache-up-to-3-10-ghz/specifications.html). The reason for the difference is unresolved. |
| Native 13 temperature | Boot core 27 C, package 29 C before the repeated timing test. TjMax 100 C. |
| Native 13 timing | 100 separate 100 ms samples, 137,037,908 loop intervals, 73 ns median in each window, 80 ns largest gap within this series. No SMI count change in the timed windows. An earlier single run had a 91 ns maximum. |
| Native 12.1 update | Uploaded over SFTP to /efi/EFI/OptiPlexLab/Native.efi while running Native 12, rebooted over SSH, returned as Native 12.1 and matched the uploaded file SHA-256. |
| Native 12.1 boot variables | BootNext write/read-back verified, consumed on reboot. BootOrder rewritten with its existing values and read-back verified. |
| Native 11.1 persistence | SSH reboot returned to Native with fresh uptime. SFTP downloads of two 198,113-byte copies matched the source SHA-256. |
| Native 09 SSH regression baseline | Pinned OpenSSH login, interactive commands, display banner on/off and reconnects succeeded. A keyless login was denied. |
| Native 09 concurrent ICMP baseline | First run verified 1,023/1,024 while the Dell counted 1,024 sent. Second run verified 1,024/1,024 during 18 SSH reconnects. Zero reported RX errors or overruns. |

The isolated Linux test additionally checked a wrong key, wrong user and unknown command. The Windows menu handoff was exercised with a stand-in loader in OVMF.

## Build and test

See the [Native source map](source/native/README.md) for startup order, hardware policy, versioning and test boundaries.

Use x86-64 Linux with GNU-EFI, GCC with freestanding -m32 support, G++ for the offline menu animation encoder, binutils with elf_i386 support, file, AddressSanitizer, UBSan, Rust and Cargo. The tested Rust version was 1.93.1. Set `EFI_PREFIX` when GNU-EFI is installed outside `/usr`. The first native build downloads the locked Rust dependencies.

```sh
bash source/menu/make.sh
bash source/menu/build.sh
bash source/native/build.sh
bash source/native/check.sh
bash source/recovery/build.sh
```

To exercise the freestanding TCP and SSH library with temporary keys in an isolated network namespace, use a Linux environment with TUN, iproute2, OpenSSH, Python 3 and permission to create network namespaces.

```sh
unshare -n bash source/native/services/console/check.sh
```

After building the menu and Native, run the storage test with QEMU x86-64, OVMF, Python 3, gdisk, mtools, dosfstools, exfatprogs and ntfs-3g. It uses synthetic media, a relocated NVMe device, a hot-plugged keyboard, a hub with a mouse and multiple USB disk images. It checks DMA32 pages, NVMe interrupts, ten disconnect and reconnect cycles, IRQ delivery, mouse movement, a USB drive replacement with a file open and a second drive remaining mounted. The VM writes to MBR exFAT and GPT NTFS and checks an adjacent canary partition. The isolated SSH and SFTP test checks FAT16, FAT32, exFAT and NTFS writes and independent readback. It verifies unchanged hashes on protected FAT and dirty NTFS, plus rejection of further writes after a failed flush. The four-CPU VM checks local timers, wake from HLT, a simulated interrupt on the network vector, simultaneous jobs, job completion, stops and acknowledgement of simulated targets without programming physical performance controls. The VM writes and reads a test file on its synthetic ESP after ExitBootServices. The result must match the host CRC32. Set `OVMF_CODE`, `OVMF_VARS` and `QEMU_DATA` to override the standard Linux paths.

```sh
bash source/native/check-storage.sh
NATIVE_VM_CPU=max bash source/native/check-storage.sh
unshare -n bash source/native/services/console/check-dual.sh
```

Builds write into each component's build directory and leave installed files alone. For the tested unsigned EFI binaries, download **OptiPlex-Lab-20.3.zip** from Releases and run `sha256sum -c SHA256SUMS` inside the extracted folder. The generated GitHub source archives omit binaries and animation data.
