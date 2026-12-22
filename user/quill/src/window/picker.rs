//! A single visible page of FAT entries, independent of the editor's buffer.
use super::{name, Fat, Files, Surface};
use crate::paint::Strip;

#[derive(Clone, Copy, Default)]
#[repr(C)]
struct Entry {
    name: [u8; 13],
    size: u32,
    directory: u8,
}

extern "C" {
    fn fat_readdir(cursor: *mut u32, entry: *mut Entry) -> i32;
    fn sys_uptime_ms() -> u32;
}

const HEADER: usize = 32;
const ROW: usize = 24;
const FOOTER: usize = 42;
const MAX_ROWS: usize = (1080 - HEADER - FOOTER) / ROW;

pub enum Action {
    Stay,
    Cancel,
    Open([u8; 13]),
}

pub struct Picker {
    entries: [Entry; MAX_ROWS],
    count: usize,
    offset: usize,
    selected: usize,
    more: bool,
    last: Option<(usize, u32)>,
    light: bool,
    pub error: &'static str,
}

impl Picker {
    pub fn new(height: usize) -> Self {
        let mut p = Self {
            entries: [Entry::default(); MAX_ROWS],
            offset: 0,
            selected: 0,
            count: 0,
            more: false,
            last: None,
            light: false,
            error: "",
        };
        p.reload(height);
        p
    }

    fn rows(&self, h: usize) -> usize {
        ((h - HEADER - FOOTER) / ROW).min(self.entries.len())
    }

    pub fn reload(&mut self, h: usize) {
        let mut theme = [0; 2];
        self.light = Fat.read("MINUX.THM", &mut theme) == Ok(1) && theme[0] == b'1';
        self.last = None;
        let rows = self.rows(h);
        let index = self.offset + self.selected;
        self.offset = index / rows * rows;
        self.selected = index % rows;
        self.count = 0;
        self.more = false;
        self.error = "";
        let mut cursor = 0;
        let mut skip = self.offset;
        loop {
            let mut e = Entry::default();
            let rc = unsafe { fat_readdir(&mut cursor, &mut e) };
            if rc <= 0 {
                if rc < 0 {
                    self.error = "Ошибка диска";
                    self.count = 0;
                }
                break;
            }
            if e.directory != 0 || !e.name.is_ascii() {
                continue;
            }
            let s = name(&e.name).as_bytes();
            if s.len() <= 4 || !s[s.len() - 4..].eq_ignore_ascii_case(b".txt") {
                continue;
            }
            if skip > 0 {
                skip -= 1;
                continue;
            }
            if self.count == rows {
                self.more = true;
                break;
            }
            self.entries[self.count] = e;
            self.count += 1;
        }
        self.selected = self.selected.min(self.count.saturating_sub(1));
    }

    fn page(&mut self, h: usize, next: bool) {
        if next && self.more {
            self.offset += self.count;
            self.selected = 0;
        } else if !next && self.offset > 0 {
            let step = self.offset.min(self.rows(h));
            self.offset -= step;
            self.selected = step - 1;
        } else {
            return;
        }
        self.reload(h);
    }

    fn open(&self) -> Action {
        if self.count == 0 {
            Action::Stay
        } else {
            Action::Open(self.entries[self.selected].name)
        }
    }

    pub fn key(&mut self, k: u16, h: usize) -> Action {
        self.last = None;
        if self.count > 0 {
            self.error = "";
        }
        match k {
            1 => return Action::Cancel,
            28 | 284 => return self.open(),
            328 if self.selected > 0 => self.selected -= 1,
            336 if self.selected + 1 < self.count => self.selected += 1,
            328 | 329 => self.page(h, false),
            336 | 337 => self.page(h, true),
            _ => (),
        }
        Action::Stay
    }

    pub fn click(&mut self, x: usize, y: usize, w: usize, h: usize) -> Action {
        let last = self.last.take();
        if (h - 36..h - 6).contains(&y) {
            match x {
                8..=41 => self.page(h, false),
                48..=81 => self.page(h, true),
                _ if (w - 204..w - 110).contains(&x) => return Action::Cancel,
                _ if (w - 102..w - 8).contains(&x) => return self.open(),
                _ => (),
            }
        } else if y >= HEADER && y < HEADER + self.count * ROW {
            self.error = "";
            self.selected = (y - HEADER) / ROW;
            let now = unsafe { sys_uptime_ms() };
            if let Some((i, t)) = last {
                if i == self.selected && now.wrapping_sub(t) <= 450 {
                    return self.open();
                }
            }
            self.last = Some((self.selected, now));
        }
        Action::Stay
    }

    pub fn draw(&self, surface: &mut Surface, top: usize, h: usize) {
        let w = surface.width;
        let mut b = Strip { surface, top };
        let (bg, bar, fg, dim, highlight) = if self.light {
            (0xfffefa, 0xf2f1ed, 0x27272a, 0x59595d, 0xcde6fa)
        } else {
            (0x28282b, 0x353538, 0xf3f3f4, 0xc0c0c4, 0x364f68)
        };
        b.rect(0, 0, w, h, bg);
        b.rect(0, 0, w, HEADER, bar);
        b.label(12, 6, "Открыть TXT", fg);
        b.label(w - 132, 6, "Размер, байт", dim);
        for i in 0..self.count {
            let y = HEADER + i * ROW;
            if i == self.selected {
                b.rect(6, y, w - 12, ROW, highlight);
            }
            b.label(14, y + 2, name(&self.entries[i].name), fg);
            b.number(w - 14, y + 2, self.entries[i].size as usize, fg);
        }
        if self.count == 0 && self.error.is_empty() {
            b.label(14, HEADER + 8, "Нет файлов TXT", dim);
        }
        if !self.error.is_empty() {
            b.rect(0, 0, w, HEADER, bar);
            b.label(12, 6, self.error, fg);
        }
        b.rect(0, h - FOOTER, w, FOOTER, bar);
        for (x, text, enabled) in [(8, "<", self.offset > 0), (48, ">", self.more)] {
            if enabled {
                b.rect(x, h - 36, 34, 30, bg);
                b.label(x + 12, h - 31, text, fg);
            }
        }
        b.rect(w - 204, h - 36, 94, 30, bg);
        b.label(w - 187, h - 31, "Отмена", fg);
        b.rect(w - 102, h - 36, 94, 30, highlight);
        b.label(
            w - 90,
            h - 31,
            "Открыть",
            if self.count > 0 { fg } else { dim },
        );
    }
}
