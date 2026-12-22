//! Minux window adapter. C ABI declarations mirror user/lib/ulib.h and fat.h.
use crate::{Direction::*, Editor, Error, Event::*, Files, Surface};
use core::str;
mod picker;
use picker::{Action, Picker};
const WIDTH: usize = 384;
const HEIGHT: usize = 224;
const N: usize = 65536;
static mut EDIT: Editor<N> = Editor::new();
static mut FRAME: [u32; WIDTH * HEIGHT] = [0; WIDTH * HEIGHT];
static mut TMP: [u8; N + 1] = [0; N + 1];

#[repr(C)]
struct Area {
    x: u32,
    y: u32,
    w: u32,
    h: u32,
}
extern "C" {
    fn win_open_resizable(title: *const u8) -> i32;
    fn win_present_tile(pixels: *const u32, bytes: usize, area: *const Area) -> i32;
    fn win_event(event: *mut Raw) -> i32;
    fn win_close() -> i32;
    fn sys_launch_file(out: *mut u8) -> i32;
    fn sys_sleep(ms: u32);
    fn sys_exit(code: i32) -> !;
    fn fat_read(file: *const u8, offset: u32, out: *mut u8, len: usize) -> i32;
    fn fat_write(file: *const u8, data: *const u8, len: usize) -> i32;
}
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    unsafe { sys_exit(2) }
}
fn exit(code: i32) -> ! {
    unsafe {
        win_close();
        sys_exit(code)
    }
}
struct Fat;
fn cname(s: &str) -> Result<[u8; 13], Error> {
    if s.is_empty() || s.len() > 12 || !s.is_ascii() || s.as_bytes().contains(&0) {
        return Err(Error::Io(-6));
    }
    let mut a = [0; 13];
    a[..s.len()].copy_from_slice(s.as_bytes());
    Ok(a)
}
fn name(a: &[u8; 13]) -> &str {
    str::from_utf8(a.split(|b| *b == 0).next().unwrap()).unwrap()
}
impl Files for Fat {
    fn read(&mut self, s: &str, out: &mut [u8]) -> Result<usize, Error> {
        let a = cname(s)?;
        let n = unsafe { fat_read(a.as_ptr(), 0, out.as_mut_ptr(), out.len()) };
        match n {
            -4 => Err(Error::Missing),
            ..=-1 => Err(Error::Io(n)),
            _ if n as usize == out.len() => Err(Error::TooLarge),
            _ => Ok(n as usize),
        }
    }
    fn write(&mut self, s: &str, data: &[u8]) -> Result<(), Error> {
        let a = cname(s)?;
        let n = unsafe { fat_write(a.as_ptr(), data.as_ptr(), data.len()) };
        if n == 0 {
            Ok(())
        } else {
            Err(Error::Io(n))
        }
    }
}
#[repr(C)]
struct Raw {
    kind: u16,
    code: u16,
    value: i32,
    x: i32,
    y: i32,
}
fn letter(k: u16, shift: bool, ru: bool, caps: bool) -> Option<char> {
    let keys = "1234567890-=qwertyuiop[]asdfghjkl;'\u{60}\\zxcvbnm,./ ";
    let upper = "!@#$%^&*()_+QWERTYUIOP{}ASDFGHJKL:\"~|ZXCVBNM<>? ";
    let lower_ru = "1234567890-=йцукенгшщзхъфывапролджэё\\ячсмитьбю. ";
    let upper_ru = "!\"№;%:?*()_+ЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЁ/ЯЧСМИТЬБЮ, ";
    let i = match k {
        2..=13 => k - 2,
        16..=27 => k - 16 + 12,
        30..=41 => k - 30 + 24,
        43..=53 => k - 43 + 36,
        57 => 47,
        _ => return None,
    } as usize;
    let (a, b) = if ru {
        (lower_ru, upper_ru)
    } else {
        (keys, upper)
    };
    let c = a.chars().nth(i)?;
    if shift ^ (caps && (c.is_ascii_alphabetic() || matches!(c, 'а'..='я' | 'ё'))) {
        b.chars().nth(i)
    } else {
        Some(c)
    }
}
fn message(err: Error) -> &'static str {
    match err {
        Error::TooLarge => "Лимит 64 КиБ",
        Error::Utf8 => "Некорректный UTF-8",
        Error::Io(-6) => "Нужно имя FAT 8.3",
        Error::Io(-1) | Error::Io(-2) => "Диск FAT недоступен",
        Error::Io(-7) => "Нет места на диске",
        _ => "Ошибка файла",
    }
}
// Input types from syscall.h. Use Set 1 only, since INPUT_CHAR duplicates keys.
const KEY: u16 = 1;
const BUTTON: u16 = 3;
const POINTER: u16 = 5;
const CLOSE: u16 = 6;
const BLUR: u16 = 7;
const RESIZE: u16 = 8;
const WIN_STALE: i32 = -3;
#[no_mangle]
pub extern "C" fn main() -> i32 {
    let (mut w, mut h) = (WIDTH, HEIGHT);
    let mut launch = [0u8; 13];
    if unsafe { sys_launch_file(launch.as_mut_ptr()) } < 0 || !launch.is_ascii() {
        return 1;
    }
    if unsafe { win_open_resizable(b"Quill\0".as_ptr()) } < 0 {
        return 1;
    }
    // Single task, no re-entry. Keep all large objects off the 16 KiB stack.
    let (ed, tmp, pixels) = unsafe {
        (
            &mut *(&raw mut EDIT),
            &mut *(&raw mut TMP),
            &mut *(&raw mut FRAME),
        )
    };
    ed.resize(w, h);
    let mut file = [0; 13];
    let mut draft = [0; 13];
    let mut picker: Option<Picker> = None;
    let mut saving = false;
    let mut msg = "";
    if launch[0] != 0 {
        match ed.open(&mut Fat, name(&launch), tmp) {
            Ok(()) => file = launch,
            Err(e) => {
                msg = message(e);
            }
        }
    }
    let mut dragging = false;
    let (mut ctrl, mut shift, mut caps, mut ru) = (false, 0u8, false, false);
    let mut quit = false;
    let mut repaint = true;
    loop {
        if repaint {
            // Reuse the initial 336 KiB buffer even when maximized.
            let mut top = 0;
            while top < h {
                let rows = (pixels.len() / w).min(h - top);
                let mut b = Surface {
                    pixels: &mut pixels[..rows * w],
                    width: w,
                    height: rows,
                    stride: w,
                };
                let title = if file[0] == 0 {
                    "Новый"
                } else {
                    name(&file)
                };
                let status = if !msg.is_empty() {
                    msg
                } else if w < 360 {
                    "Ctrl+O Открыть  Ctrl+S Запись"
                } else {
                    "Ctrl+O Открыть   Ctrl+S Сохранить"
                };
                if let Some(p) = &picker {
                    p.draw(&mut b, top, h);
                } else {
                    ed.draw_strip(&mut b, top, h, title, status);
                    // At 1920 px the first strip still holds 44 rows, including the full bar.
                    if top == 0 {
                        if saving {
                            b.rect(0, 0, w, 40, 0x29354a);
                            b.label(8, 10, "Создать 8.3", 0xffffff);
                            b.label(128, 10, name(&draft), 0xff9955);
                            b.rect(129 + 10 * name(&draft).len(), 10, 2, 20, 0xff9955);
                            b.label(w - 60, 10, "Enter", 0xffffff);
                        } else {
                            b.label(w - 60, 10, if ru { "F2 RU" } else { "F2 EN" }, 0xff783b);
                        }
                    }
                }
                let area = Area {
                    x: 0,
                    y: top as u32,
                    w: w as u32,
                    h: rows as u32,
                };
                match unsafe { win_present_tile(b.pixels.as_ptr(), rows * w * 4, &area) } {
                    // win_event prioritizes the latest resize over queued input.
                    WIN_STALE => break,
                    rc if rc < 0 => exit(1),
                    _ => top += rows,
                }
            }
            repaint = false;
        }
        for _ in 0..64 {
            let mut r = Raw {
                kind: 0,
                code: 0,
                value: 0,
                x: 0,
                y: 0,
            };
            let n = unsafe { win_event(&mut r) };
            if n < 0 {
                return 0;
            }
            if n == 0 {
                if !repaint {
                    unsafe { sys_sleep(10) }
                }
                break;
            }
            let k = r.code;
            let down = r.value != 0;
            let (x, y) = (r.x as usize, r.y as usize);
            // Track modifiers even when a dialog consumes the key press.
            if r.kind == KEY {
                match k {
                    29 | 285 => {
                        ctrl = down;
                        continue;
                    }
                    42 | 54 => {
                        let bit = if k == 42 { 1 } else { 2 };
                        if down {
                            shift |= bit
                        } else {
                            shift &= !bit
                        }
                        continue;
                    }
                    _ if !down => continue,
                    58 => {
                        caps = !caps;
                        continue;
                    }
                    _ => (),
                }
            }
            if r.kind == RESIZE {
                (w, h) = (x, y);
                ed.resize(w, h);
                if let Some(p) = &mut picker {
                    p.reload(h);
                }
                repaint = true;
                continue;
            }
            if let Some(p) = &mut picker {
                let action = match r.kind {
                    CLOSE => Action::Cancel,
                    BUTTON if k == 0 && down => p.click(x, y, w, h),
                    KEY => p.key(k, h),
                    BLUR => {
                        ctrl = false;
                        shift = 0;
                        p.reload(h);
                        Action::Stay
                    }
                    _ => continue,
                };
                repaint = true;
                match action {
                    Action::Stay => (),
                    Action::Cancel => picker = None,
                    Action::Open(path) => match ed.open(&mut Fat, name(&path), tmp) {
                        Ok(()) => {
                            file = path;
                            picker = None;
                        }
                        Err(e) => p.error = message(e),
                    },
                }
                continue;
            }
            let ev = match r.kind {
                CLOSE => {
                    if quit || !ed.dirty() {
                        exit(0)
                    }
                    saving = false;
                    quit = true;
                    repaint = true;
                    msg = "Повтор ×: выйти без сохранения";
                    continue;
                }
                BLUR => {
                    shift = 0;
                    ctrl = false;
                    dragging = false;
                    quit = false;
                    msg = "";
                    repaint = true;
                    Up
                }
                POINTER if dragging => {
                    repaint = true;
                    Drag(x, y)
                }
                BUTTON if k == 0 && !saving => {
                    repaint = true;
                    dragging = down;
                    if down {
                        quit = false;
                        msg = "";
                        Down(x, y)
                    } else {
                        Up
                    }
                }
                KEY => {
                    repaint = true;
                    let sh = shift != 0;
                    msg = "";
                    if saving {
                        let i = name(&draft).len();
                        match k {
                            1 => {
                                saving = false;
                            }
                            28 | 284 => {
                                let path = name(&draft);
                                let result = {
                                    // Never silently overwrite an existing file from an untitled document.
                                    match Fat.read(path, tmp) {
                                        Err(Error::Missing) => ed.save(&mut Fat, path),
                                        Ok(_) | Err(Error::TooLarge) => {
                                            msg = "Файл существует. Выберите имя";
                                            continue;
                                        }
                                        Err(e) => Err(e),
                                    }
                                };
                                match result {
                                    Ok(()) => {
                                        file = draft;
                                        msg = "Сохранено";
                                        saving = false;
                                    }
                                    Err(Error::Missing) => msg = "Файл не найден",
                                    Err(e) => msg = message(e),
                                }
                            }
                            14 if i > 0 => draft[i - 1] = 0,
                            _ if i < 12 => {
                                if let Some(c) = letter(k, sh, false, false) {
                                    draft[i] = c.to_ascii_uppercase() as u8
                                }
                            }
                            _ => (),
                        }
                        continue;
                    }
                    if k == 1 {
                        if quit || !ed.dirty() {
                            exit(0)
                        }
                        quit = true;
                        msg = "Повтор Esc: выйти без записи";
                        continue;
                    }
                    quit = false;
                    match k {
                        60 => {
                            ru = !ru;
                            continue;
                        }
                        31 if ctrl && file[0] == 0 => {
                            saving = true;
                            draft = [0; 13];
                            dragging = false;
                            let _ = ed.event(Up);
                            msg = "Введите имя, Enter или Esc";
                            continue;
                        }
                        31 if ctrl => {
                            msg = match ed.save(&mut Fat, name(&file)) {
                                Ok(()) => "Сохранено",
                                Err(e) => message(e),
                            };
                            continue;
                        }
                        24 if ctrl => {
                            if ed.dirty() {
                                msg = "Сначала сохраните файл"
                            } else {
                                picker = Some(Picker::new(h));
                                dragging = false;
                                let _ = ed.event(Up);
                            }
                            continue;
                        }
                        30 if ctrl => SelectAll,
                        46 if ctrl => Copy,
                        45 if ctrl => Cut,
                        47 if ctrl => Paste,
                        328 if ctrl => Scroll(-3),
                        336 if ctrl => Scroll(3),
                        331 => Move(Left, sh),
                        333 => Move(Right, sh),
                        327 => Move(Home, sh),
                        335 => Move(End, sh),
                        328 => Move(Rows(-1), sh),
                        336 => Move(Rows(1), sh),
                        329 => Move(Rows(-ed.page()), sh),
                        337 => Move(Rows(ed.page()), sh),
                        339 => Delete,
                        14 => Backspace,
                        28 | 284 => Text('\n'),
                        15 => Text('\t'),
                        _ if ctrl => continue,
                        _ => {
                            if let Some(c) = letter(k, sh, ru, caps) {
                                Text(c)
                            } else {
                                continue;
                            }
                        }
                    }
                }
                _ => continue,
            };
            if let Err(e) = ed.event(ev) {
                msg = message(e)
            }
        }
    }
}
