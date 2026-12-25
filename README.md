
<img width="1774" height="887" alt="minuxos" src="https://github.com/user-attachments/assets/73f1d2cf-6f3e-4758-bcbc-1187f661da44" />



# minux

An educational monolithic hobby kernel for x86 (32-bit), written in C and NASM.

Minux boots via Multiboot and starts a user-space desktop in QEMU. The desktop displays the Gremlin wallpaper by default, a Bibata pointer and windows for MOS and appearance settings. The standalone MOS console remains available with `cargo run -- --mos`.

## Project structure

```
minux/
├── boot.asm        Entry point: Multiboot header (video mode + memory map request), stack setup, call into C
├── isr.asm         CPU exception stubs (0-31) and IRQ stubs (32-47)
├── linker.ld       Memory layout: kernel is loaded at 0x100000 (1 MB), exports kernel_end
├── kernel.c        kernel_main(): hardware init, then hands control to the shell
├── idt.c / idt.h   Interrupt Descriptor Table setup
├── pic.c / pic.h   8259 PIC remapping, EOI, IRQ mask/unmask
├── irq.c / irq.h   IRQ dispatcher and handler registration
├── io.h            inb / outb / inw / outw / inl / outl / io_wait port I/O helpers
├── panic.c / panic.h   Exception handler and kernel panic screen
├── video.c / video.h         Display detection (Multiboot / Bochs VBE) and framebuffer drawing
├── font8x16.h      8x16 bitmap font (256 glyphs, CP437 layout)
├── terminal.c / terminal.h   Text console on top of the framebuffer, VGA text mode as fallback
├── ps2.c / ps2.h   PS/2 controller, mouse packets and shared input queue
├── keyboard.c / keyboard.h   Set 1 keyboard decoding and character input
├── pointer.c / pointer.h     Framebuffer pointer overlay
├── assets/bibata/  Static arrow source, conversion script and license
├── user/desktop/   Ring 3 desktop, drawing and window input
├── user/quill/     Rust no_std text editor and Minux window adapter
├── user/mos/       Shared MOS shell and commands, including fetch
├── user/bars/      Full-screen framebuffer and keyboard demo
├── multiboot.h     Multiboot info and memory map structures
├── pmm.c / pmm.h   Physical memory manager (bitmap of 4 KB pages)
├── paging.c / paging.h   x86 paging: identity map, address spaces, map/unmap
├── kheap.c / kheap.h     Kernel heap: kmalloc / kcalloc / kfree
├── kstring.c / kstring.h   Minimal string functions (no libc in the kernel)
├── src/main.rs     Build & run tool written in Rust (replacement for a Makefile)
├── Cargo.toml      Cargo manifest for the build tool
└── README.md
```

## How the pieces fit together

1. The bootloader (GRUB or QEMU `-kernel`) finds the Multiboot header in `boot.asm` and jumps to `start`.
2. `start` sets up the stack and calls `kernel_main(magic, mbi)`, passing the Multiboot magic (`EAX`) and the Multiboot info pointer (`EBX`).
3. `kernel_main` runs the initialisation sequence:
   - `video_init()` detects the display and `terminal_init()` switches the console to the framebuffer if one was found.
   - `pic_init()` remaps the two 8259 PICs so that IRQ0-15 land on vectors 32-47 instead of colliding with CPU exceptions.
   - `idt_init()` fills the IDT: vectors 0-31 point to exception stubs, vectors 32-47 point to IRQ stubs.
   - `pmm_init()` reads the Multiboot memory map, `paging_init()` enables paging and `kheap_init()` creates the kernel heap (see Memory management below).
   - `ps2_init()` installs a shared IRQ1/IRQ12 handler and enables mouse input if the device acknowledges initialization.
   - `sti` enables hardware interrupts.
4. With a framebuffer, `kernel_main` tries `proc_spawn("desktop")` once. The Multiboot argument `mos`, text mode, a failed launch or desktop exit selects standalone MOS. The idle loop restarts the console if it exits.

Interrupt path: a hardware IRQ enters an `irqN` stub in `isr.asm`, which pushes a register frame and calls `irq_handler()`. The dispatcher calls the registered handler (for example `ps2_irq()`) and sends EOI to the PIC.

CPU exceptions take the same route through `isr_common` and `isr_handler()`, which prints a panic screen with the register dump. Page faults also print CR2.

## Components

### Video and terminal

The display is detected once at boot by `video_init()`, in this order:

1. **Multiboot framebuffer.** The header in `boot.asm` asks the bootloader for a 1920x1080, 32 bpp linear mode. GRUB sets it up and describes the mode it actually chose in the Multiboot info structure; the kernel uses whatever it gets (32, 24, 16 and 15 bpp RGB are supported).
2. **Bochs VBE (BGA).** QEMU's `-kernel` loader ignores the video mode request, so if the Multiboot info has no framebuffer the kernel programs the Bochs VBE registers (ports `0x1CE` / `0x1CF`) itself. It reads the device maximum and picks the first mode that fits from 1920x1080, 1600x900, 1280x720, 1024x768 and 800x600. The framebuffer address is read from PCI BAR0. This works in QEMU (`-vga std`), Bochs and VirtualBox.
3. **VGA text mode** at `0xB8000`, 80x25, if neither of the above is available.

`terminal.c` draws characters with the 8x16 bitmap font in `font8x16.h` and keeps every cell in a shadow buffer, which is used for the software cursor and for scrolling. The size of the text grid depends on the mode: 240x67 cells on 1920x1080 with the default 1x font. The font size is chosen automatically (1x up to 2560x1440, 2x on 4K) and can be forced with `TERM_FONT_SCALE_X2` at the top of `terminal.c` (`2` = 1x, `3` = 1.5x, `4` = 2x, `0` = automatic).

It provides `clear_screen()`, `set_color(fg, bg)`, `print_char`, `print_string`, `print_hex` and `print_dec`. The control characters `\n`, `\r`, `\t` and `\b` are handled, and the screen scrolls when full. `term_cols()` and `term_rows()` return the current grid size, so code such as the editor and the panic screen adapts to any resolution. In VGA text mode the hardware cursor is moved through the ports `0x3D4` and `0x3D5`.

The colours are the 16 standard VGA colours in both modes.

### Interrupts

`idt.c` builds a 256-entry table of 32-bit interrupt gates using the current code segment selector. Gates 0-31 are CPU exceptions, 32-47 are the remapped hardware IRQs. Other vectors are left empty.

`pic.c` programs both 8259 PICs, sends end-of-interrupt (EOI) and manages the IRQ mask registers. The slave PIC is cascaded on IRQ2. After initialisation only IRQ2 is unmasked on the master, so devices must be unmasked explicitly with `pic_unmask()`.

`irq.c` keeps a table of 16 handlers. `irq_install_handler(irq, fn)` registers one, and `irq_handler()` dispatches the interrupt and sends EOI.

`panic.c` handles CPU exceptions. It switches to a red screen and dumps the exception name, error code, EIP, CS, EFLAGS and general registers. For page faults it also decodes the faulting address and access type. Afterwards the CPU is halted.

### Memory management

Memory is set up in three layers, in this order:

1. **Physical memory manager** (`pmm.c`). The Multiboot memory map (requested by flag bit 1 in `boot.asm`) is parsed and every usable region is marked free in a bitmap, one bit per 4 KB page. Page 0, the kernel image (up to the `kernel_end` linker symbol), the Multiboot info and the memory map itself are reserved. Only RAM below 3 GB is managed; the top 1 GB of address space is left for the kernel heap and device memory. API: `pmm_alloc()` (returns a physical address, `0` if out of memory), `pmm_free()`, `pmm_free_pages()`, `pmm_total_pages()`.
2. **Paging** (`paging.c`). All RAM is identity-mapped, supervisor-only, with page 0 left unmapped so `NULL` dereferences cause a page fault. The VGA text buffer and the framebuffer (uncached) are mapped explicitly. Paging is enabled with `CR0.PG` and `CR0.WP`. Page tables are allocated from the PMM on demand. If there is no memory map, paging stays off and the kernel runs as before.
   - `paging_map()`, `paging_unmap()`, `paging_phys()` and `paging_map_range()` work on an `addrspace_t`.
   - `paging_space_create()` makes a new address space that shares the kernel mappings; `paging_switch()` loads it into `CR3`; `paging_space_destroy()` frees its pages and tables. A non-kernel space cannot map addresses that belong to the kernel's tables. Running code in ring 3 is not implemented yet (no user GDT or TSS), so only the kernel space is used for now.
3. **Kernel heap** (`kheap.c`). Lives at `0xC0000000` (up to 16 MB) and grows one page at a time from the PMM. Blocks have a small header and are chained in address order; allocation is first-fit with block splitting, and `kfree()` merges neighbouring free blocks. Returned pointers are 16-byte aligned. `kfree()` panics on a double free or a bad pointer. API: `kmalloc(size)`, `kcalloc(size)` (zeroed), `kfree(ptr)`, `kheap_stats()`. The heap is not interrupt-safe, so do not call it from IRQ handlers.

The `mem` command shows total and free RAM and the heap statistics.

### PS/2 keyboard and mouse

Run `cargo run -- --mos` with QEMU's default PS/2 devices to use the standalone console. Move the mouse over MOS to see the static [Bibata Modern Ice left_ptr](assets/bibata/README.md) by Abdulkaiz Khatri (ful1e5). Clicks have no effect in MOS. VGA text mode keeps its hardware text cursor only.

`ps2.c` checks the controller's AUX bit before each read of port `0x60`. It routes keyboard bytes to the Set 1 decoder in `keyboard.c` and assembles three-byte mouse packets separately. A mouse timeout leaves the keyboard usable.

`pointer.c` saves the pixels under the clipped arrow and restores them before moving it or updating overlapping glyphs, fills and scroll regions. The arrow stays out of the terminal cell buffer. Full-screen programs such as `bars` hide it until the console is restored.

Supported: letters, digits, punctuation, Enter, Backspace, Tab, Space, Shift, Caps Lock and Ctrl (Ctrl+letter produces a control code, so Ctrl+C is `0x03`). Extended keys such as arrows have dedicated codes in `keyboard.h`.

MOS reads translated characters through blocking `SYS_GETCHAR`. During a graphics session, IRQ1 sends key presses and releases to the screen owner instead, so demo keystrokes do not reach the shell.

### User graphics and input

See `syscall.h` for the ABI and `user/lib/ulib.h` for wrappers.

- `SYS_VIDEO_MODE` fills a `struct video_mode` with width, height and physical bits per pixel. It and `SYS_VIDEO_PRESENT` return `VIDEO_UNAVAILABLE` in text mode.
- `SYS_VIDEO_PRESENT(pixels, bytes)` takes exactly `width * height * 4` bytes of 4-byte-aligned, tightly packed `uint32_t` pixels in `0x00RRGGBB` format, left to right from the top row. The kernel checks the size and user pages, converts to the display format and respects the hardware pitch. No framebuffer address or mapping is exposed.
- The first successful present claims the screen until exit, kill or a user fault. The kernel then restores the console and cursor. Invalid buffers return `VIDEO_INVALID`, competing presenters get `VIDEO_BUSY`.
- The owner polls `SYS_INPUT_EVENT(&event)` (1 for an event, 0 if empty, negative on error). `INPUT_KEY` carries a Set 1 code (bit 8 for E0) and value 1 for press or 0 for release. Overflow drops the oldest event.
- `INPUT_REL` reports a signed delta for `REL_X` (right positive) or `REL_Y` (down positive). `INPUT_BUTTON` reports `BTN_LEFT`, `BTN_RIGHT` or `BTN_MIDDLE` with value 1 for press and 0 for release.

### Partial presentation

The desktop keeps a cursor-free scene. The first `SYS_VIDEO_PRESENT` claims the screen. Only that owner can call `SYS_VIDEO_RECT` with the same full-size, tightly packed XRGB buffer and byte count. EDX packs x and y, ESI packs width and height (first value in the high 16 bits). The kernel checks the bounds and all source rows before copying through the physical pitch. Motion alone sends the clipped old and new Bibata rectangles. Scene changes recompose clipped regions in layer order, including shadows.

### Desktop and MOS window

Click MOS on the left or in the bottom dock. Drag a title bar to move a window. The folder in the top bar always opens Files. Each open window adds a task button that raises and focuses it. Close a window with ×. The gear opens five accent colours for the current session. The power menu asks for confirmation before reboot or shutdown. Escape dismisses the menu or confirmation.

Drag an entry from **Файлы → Приложения** to an empty desktop cell or the
dock. Each application can have one shortcut and one pin. Right-click a
shortcut or pin and confirm **Убрать ярлык** or **Открепить** to remove it.
The app stays in the catalog. Existing MSC1 layouts are imported on startup
and converted to stable application keys (MSC2) on the next change.

Click a desktop shortcut to launch it. Drag it at least six pixels and
drop on a free grid cell to move it, or onto the dock to pin it once.
The desktop copy stays in place when pinned. Occupied cells, windows and
the top bar reject drops. The guest stores shortcut positions and pins
in `MINUX.LAY`, independently of the theme and wallpaper. If saving fails,
the layout still works for the current session.

Use − to minimize a window and its task button to resume it. The square toggles between the saved bounds and the workspace between the top panel and dock. This leaves QEMU display settings alone. The shared MOS and Mino grid stays at 88 × 25 and scales to 2× when it fits.

Click the folder on the desktop or dock to open, raise or restore the same **Файлы** window. The list uses the FAT root directory and shows sizes in bytes. Use the bottom arrows for additional pages. Right-click a regular file to rename, copy or delete it. Refocusing the window or choosing Файлы refreshes the list. Double-click an entry in **Приложения** to open Settings, return to Files or start a registered window application. Double-click a .TXT file to open it in a separate Quill process.

Run `mino note.txt` inside MOS. Ctrl+S saves and Ctrl+X or × requests exit. The terminal task follows the active editor and returns to MOS on exit. The shortcut, dock and title bar use RGBA sizes built from `assets/mos.webp`.

### Desktop widgets

The **Виджеты / Widgets** application is a built-in manager in the desktop
compositor. It exposes analog and digital clock registrations, add/remove and
style controls, and a short interaction guide. Widget instances render in a
layer above the wallpaper and below application windows and panels. The layer
uses the existing damage-rectangle compositor, so clock ticks and pointer
movement only repaint the affected widget rectangles.

Widget state is stored independently in the versioned `MINUX.WID` FAT16 file.
Each record contains a type, instance ID, enabled state, style, position and
size. Missing files start with no installed widgets. Invalid, old or oversized
files are ignored and preserved so the desktop remains usable. Six active
instances are supported in this initial registry. Widgets use the elapsed
Minux uptime as their clock source because the current syscall surface does
not expose a wall-clock RTC.

- `user/desktop` owns the display through `SYS_VIDEO_PRESENT` and polls `SYS_INPUT_EVENT`. It composites the selected [Bibata Modern](assets/bibata/README.md) sprite last. The desktop accepts displays at least 800 × 600 with up to 1920 × 1080 pixels in total.
- `SYS_TTY_OPEN` starts the existing `mos` process. The display owner forwards translated `INPUT_CHAR` events through `SYS_TTY_INPUT` only while MOS has focus. `SYS_TTY_READ` returns the changed 88 × 25 text grid and cursor. The same terminal code handles scrolling and the same MOS binary executes commands in both modes. One MOS window is supported. Use standalone MOS for full-screen programs such as `bars`.
- Reboot uses `SYS_REBOOT`. `SYS_POWEROFF` requests ACPI shutdown on QEMU's default i440FX/PIIX4 machine. Unsupported hardware gets an error. The MOS `halt` command still stops the CPU.

### Quill

Click the Quill icon to create a blank document. Ctrl+S asks for an unused
FAT 8.3 filename on first save. Save edits before Ctrl+O. The picker lists TXT names and byte sizes.
Use the page buttons, arrow keys or PgUp/PgDn to navigate. Double-click
a row, press Enter or click **Открыть**. Esc or **Отмена** returns to the
unchanged document. Files passes the
selected root entry through `sys_spawn_file`, which copies the name into
the new task before it runs. `sys_launch_file` reads that task's own copy.
Ordinary `sys_spawn` leaves the name empty.

Click to position the caret, drag to select, and use Ctrl+A/X/C/V for
selection and local clipboard commands. F2 toggles EN/RU. Use PgUp/PgDn,
Ctrl+Up/Down or the right scrollbar. The current input API has no wheel
event. Esc or × asks for a second press before discarding changes.
Documents must be valid UTF-8 up to 64 KiB. Unsupported glyphs appear
as squares. Each window has its own buffer, even for the same path.

### Registering an application

The build discovers programs in `user/<id>/`. Register the directory name
once in [programs.h](programs.h). A `WINDOW(example, "Example", GENERIC)`
entry links the executable into the kernel program table and adds it to
Files → Applications. Use a short ASCII title and an existing icon (QUILL)
or GENERIC. Use `PROGRAM(id)` for non-window programs. Listing applications
does not start any processes or inspect guest file extensions.

### Process windows (32-bit x86)

Run `spawn windemo` twice in desktop MOS, refocusing MOS between launches.
Click each client and type to compare its text and click count. Esc closes
the window, Ctrl+Q exits the process directly. Both free the window. Numbered
dock buttons raise or restore individual instances. Drag a frame edge or
corner to resize. The middle title button toggles between the work area
and the previous bounds. The demo displays the client size in pixels.
Quill also supports resizing and maximizing.

Each surface starts at 336 KiB. The kernel adds or releases physical
pages as the client area changes. Failed growth preserves the previous
geometry and pixels. The desktop reads clipped pixels during composition and
keeps no per-client pixel cache. The existing scheduler limit is 16 tasks,
including idle and the desktop. With sufficient memory and no other tasks,
this permits 14 clients, or 13 with MOS running. Files runs in the desktop.
A full task table returns `SPAWN_NO_TASK` from `sys_spawn`. If the window
allocation fails, `win_open` returns `WIN_NO_MEMORY` and the desktop shows
an error. Close an instance and retry.

For a new client, follow [windemo](user/windemo/main.c)
and the [user API](user/lib/ulib.h). Only the desktop presents to the screen
and polls raw input. The kernel selects the caller's window by PID.

1. Call `win_open("Quill")` (1–23 printable ASCII characters). This keeps a
   fixed 384×224 area. Use `win_open_resizable("Window demo")` to opt
   into resizing with the same initial size and a 320×192 minimum.
   Both allow one window per process and require the desktop.
2. Keep a full aligned array of `width * height` 32-bit pixels
   (top-down, packed `0x00RRGGBB`). Pass its full byte size to
   `win_present(pixels, sizeof pixels, &rect)`. Start with the full area,
   then submit nonempty local rectangles within bounds. Only changed
   rows within the rectangle are copied. Alternatively, pass just the
   tightly packed rectangle to `win_present_tile(pixels, rect.w*rect.h*4, &rect)`
   as in windemo.
3. Poll `win_event(&event)`: 1 for an event, 0 to sleep and retry,
   negative when closed or invalid. Focused clients receive INPUT_KEY
   and INPUT_CHAR, plus INPUT_POINTER and INPUT_BUTTON inside the content
   area with local x/y. Consecutive moves coalesce. A full 63-event
   queue drops the oldest event. Reset held keys and drags on INPUT_BLUR.
   INPUT_RESIZE takes priority and coalesces to the latest client width
   in `event.x` and height in `event.y`. Recompute the layout and repaint
   the whole client area. If either present call returns `WIN_STALE`,
   stop that paint and poll for the pending resize.
   The title-bar × sends INPUT_CLOSE. Clients can prompt before closing.
4. Call `win_close()` when done. Open, present and close return 0 on
   success and a negative value on failure. Process teardown also removes
   the window on exit, kill or a user-mode fault.

### MOS shell

`user/mos/mos.c` implements a line-based shell. The prompt is `mos> `. Input is collected into a 127-character line buffer. Backspace removes the last character from the line and the screen. Ctrl+C discards the current line.

The line is split on spaces and tabs into at most 16 arguments. The first argument is matched against the command table, and an unknown name prints an error.

Selected built-in commands:

| Command  | Description                              |
|----------|------------------------------------------|
| `help`   | list all commands                        |
| `clear`  | clear the screen                         |
| `echo`   | print the arguments                      |
| `mos`    | show the shell banner and version        |
| `fetch`  | show the panic gremlin and guest system information |
| `bars`   | run the full-screen colour bars demo |
| `mem`    | show total/free RAM, kernel heap usage and kernel end address |
| `video`  | show the current video mode and text grid size |
| `reboot` | restart the machine through the keyboard controller (`0xFE` on port `0x64`) |
| `halt`   | stop the CPU with `cli; hlt`             |

To add a command, write a `cmd_*` function in `user/mos/mos.c` with the signature `void f(int argc, char **argv)` and add one entry to the `commands[]` array.

### Support library

The kernel is built with `-nostdlib`, so there is no C library. `kstring.c` provides `kstrlen` and `kstrcmp`. Other functions are added there as needed.

## Requirements

Linux or WSL2 is required. The build uses 32-bit ELF output, which is not available on macOS or native Windows without a cross-compiler.

```bash
sudo apt install nasm gcc binutils qemu-system-x86 imagemagick fonts-dejavu-core
```

Install Rust through [rustup](https://rustup.rs/) and add the pinned
toolchain and Rust sources for the freestanding Quill target.

```bash
rustup toolchain install 1.85.0 --profile minimal --component rust-src
cargo test --manifest-path user/quill/Cargo.toml
CC=gcc cargo run -- --clean --no-run
```

The build tool enables RUSTC_BOOTSTRAP only in the Quill build subprocess
for Cargo's unstable build-std. It compiles core, compiler_builtins and the
editor for i386-none, links the Rust archive with the regular user CRT,
ulib and user/user.ld, and packs build/quill.bin as MEUX. The first build
needs access to the Cargo registry. The included DejaVu Sans Mono glyph
mask can be regenerated with Pillow and user/quill/font.py from user/quill.

On Fedora, install both desktop fonts before building:

```bash
sudo dnf install dejavu-sans-fonts dejavu-sans-mono-fonts
```

In **Настройки → Оформление**, choose Светлая or Тёмная (default). Select Bibata Modern Ice (default) or Modern Classic in the same window. The desktop saves the theme in `MINUX.THM` and the cursor in `MINUX.CUR` independently of the wallpaper.

### Wallpapers and the FAT16 gallery

Click a built-in preview in **Настройки → Обои** (**Settings → Wallpapers**) to
switch immediately. **Загрузить обои** (**Load wallpaper**) lists PNG files in the
FAT16 root, five per page. Select a thumbnail to preview it and click **Применить**
(**Apply**) to save. **Отмена** (**Cancel**), Esc or closing Settings discards the
preview. Images are scaled uniformly and cropped around the center to fill the
screen. Transparent pixels are composited over black.

Use a FAT 8.3 name such as `BEACON.PNG`. Maximum dimensions are 1920 × 1080,
with a 32 MiB input limit and subject to available disk space. Grayscale, indexed,
RGB, grayscale with alpha, RGBA and Adam7 interlacing are supported. BMP files
are no longer listed. Renaming a BMP to PNG does not convert it.

On Fedora install mtools. **Shut down QEMU** before accessing the disk from the
host. From the repository root, copy an existing PNG directly to an unused copy
of a formatted Minux disk. The image is a FAT volume without a partition table.

```sh
sudo dnf install mtools
cp disk.img "$HOME/minux-wallpaper-test.img"
mcopy -i "$HOME/minux-wallpaper-test.img" "$HOME/Pictures/photo.png" ::BEACON.PNG
mdir -i "$HOME/minux-wallpaper-test.img" ::
CC=gcc cargo run -- --clean --no-run
GDK_BACKEND=x11 qemu-system-x86_64 -kernel build/kernel.elf -vga std \
  -drive file="$HOME/minux-wallpaper-test.img",format=raw,if=ide
```

For normal use, back up `disk.img`, copy the PNG there with mcopy and run
`GDK_BACKEND=x11 CC=gcc cargo run -- --clean`. Avoid `--new-disk` as it erases
the guest filesystem.

`MINUX.WAL` stores a single ID for built-ins (0–9 or A for Minux) or a record such as
`P4:BEACON.PNG` for a custom wallpaper. Keep the PNG on disk. If it is missing
or invalid at boot, Minux restores the saved built-in (number 4 in this example).
Legacy records such as `B4:BEACON.BMP` also restore that built-in without
modifying the BMP or rewriting the record. A new selection replaces the record.
A failed PNG import or settings write leaves the current wallpaper intact.

The desktop decodes PNGs in user space with the scanline decoder from
[Pngle](https://github.com/kikuchan/pngle/tree/b1c68193f1d3f8642b3e0e095d457a828038e6fb)
and the streaming inflater from
[miniz](https://github.com/richgel999/miniz/tree/347653fb1b4dec254f71cebe3b6ca40fdaeab458).
Both are adapted for freestanding C with their MIT notices in the source.
The decoder uses fixed storage, reads up to 32 KiB at a time and stages RGB
pixels in the existing scene buffer. Only the current page of previews is cached.
ImageMagick is still used at build time for the built-in wallpapers, thumbnails
and fonts.

The desktop draws antialiased icons, thin rounded borders, soft shadows and translucent panels without live blur. Standalone MOS keeps the original console font.

## Build and run

```bash
cargo run                 # boot the desktop in QEMU
cargo run -- --mos        # skip the desktop and start standalone MOS
cargo run -- --no-run     # build only -> build/kernel.elf
cargo run -- --clean      # remove build/ and rebuild everything
cargo run -- --debug      # QEMU waits for GDB on localhost:1234
cargo run -- --help       # show all options
```

QEMU is started with `-vga std`, which provides the Bochs VBE registers used to switch to 1920x1080.

The build tool compiles every `.asm` and `.c` file in the project root and links them with `linker.ld`. New source files are picked up automatically. Changing a `.h` file rebuilds all `.c` files. The tool also checks that `nasm`, `gcc` or `clang`, `ld` and `qemu-system-x86_64` are installed and prints the apt command if something is missing. Set `CC=clang` to use clang, and `NO_COLOR=1` to disable coloured output.

### QEMU/GTK pointer capture on Wayland

If the host pointer hits the screen edge before the white Minux pointer reaches the top panel, try this per-launch workaround with XWayland available:

```bash
GDK_BACKEND=x11 cargo run
```

The project owner verified that this allowed the pointer to reach and click the settings gear on their Linux system. The launcher leaves the default backend unchanged.

### Try it in MOS

Run `cargo run -- --mos`, or start the built kernel with the existing IDE disk:

```bash
qemu-system-x86_64 -kernel build/kernel.elf -drive file=disk.img,format=raw,if=ide -vga std -append mos
```

1. Type `help`, then `fetch`. The logo comes from `gremlin.h`. Details move below it when space is tight. RAM is used/total from the page allocator. CPU brand comes from guest CPUID and disk size from `SYS_DISK_SECTORS` (ATA, 512-byte sectors, zero if absent).
2. Type `bars`. Press a key to rotate the colours, then Esc to return. The demo reserves up to 1920 × 1080 pixels in its user image.
3. Type `echo ok` to check shell input. To test VGA text fallback, boot with `-vga cirrus` instead of `-vga std`.

### Desktop checks in QEMU 10.0.13

- Compared main (`9b76dc1`) and partial presentation at 1920 × 1080 with standard VGA. Temporary instrumentation counted bytes copied to the framebuffer for ten horizontal 40-pixel steps 120 ms apart over plain wallpaper. Each step went from 8,294,400 bytes to two 32 × 32 rectangles (8,192 bytes total). Both runs made zero presentations in one idle second.
- Tested the four corners, hover, overlapping tasks, dragging and closing. Restoring from the dock and toggling maximize preserved the partially typed MOS command, the unsaved Mino buffer and the settings window. Saved a new `zz7.txt` in a temporary disk snapshot and reopened it in the same boot. All 35 QEMU screen captures matched a temporary build forced to redraw the full scene on each change.
- Clean build and headless QEMU launches through `cargo run` and `cargo run -- --mos`. Compared unobstructed areas of the 1920 × 1080 desktop with the filtered wallpaper. Mouse tests used injected QEMU input. Physical pointer capture was not tested here.
- Moved the Bibata pointer, opened MOS from the desktop and ran `help`, `fetch` and `echo ok`. Verified the accent change, task switching, keyboard focus and task removal on close.
- In separate runs, confirmed reboot (QMP `guest-reset` followed by a fresh desktop) and shutdown (QMP `guest-shutdown`, QEMU exit code 0).
- Booted with `-vga cirrus` for pure VGA text and separately with `-m 16` for insufficient desktop memory. Both automatically started MOS and accepted `echo ok`.

## Debugging

Run `cargo run -- --debug` in one terminal, then in another:

```bash
gdb build/kernel.elf -ex 'target remote :1234'
```

## Roadmap

- [x] Interrupt descriptor table (32 CPU exceptions and 16 IRQs)
- [x] Exception handler with panic screen
- [x] PIC remapping and IRQ dispatch
- [x] PS/2 keyboard driver (scancode set 1, Shift, Caps Lock, Ctrl)
- [x] MOS shell with line editing and built-in commands
- [x] Framebuffer console with automatic resolution detection (Multiboot / Bochs VBE)
- [x] Own GDT
- [x] Timer (IRQ0) and `uptime` command
- [ ] Command history and arrow keys (decode `0xE0` sequences)
- [ ] Function keys and extended keys
- [x] Physical memory manager (Multiboot memory map, 4 KB page bitmap)
- [x] Paging (identity map, per-space page directories)
- [x] Kernel heap (`kmalloc` / `kfree`)
- [x] User mode (ring 3, TSS) with per-process address spaces
- [x] Process scheduling

## Screenshots

<img width="1920" height="1080" alt="Снимок экрана от 2026-12-20 21-50-44" src="https://github.com/user-attachments/assets/28f22075-de3c-4867-8cd2-70b719e1c0de" />
<img width="724" height="401" alt="panic" src="https://github.com/user-attachments/assets/c0836839-9761-471d-a732-5fb64a93553e" />


## License

GPL-3.0

`font8x16.h` is generated from GNU Unifont (SIL OFL 1.1).
