use super::*;
pub struct Surface<'a> {
    pub pixels: &'a mut [u32],
    pub width: usize,
    pub height: usize,
    pub stride: usize,
}
const BG: u32 = 0x13161c;
const BAR: u32 = 0x20242d;
const INK: u32 = 0xebeef6;
const DIM: u32 = 0x96a3b8;
const HOT: u32 = 0xff783b;
impl Surface<'_> {
    pub fn rect(&mut self, x: usize, y: usize, w: usize, h: usize, c: u32) {
        if x >= self.width {
            return;
        }
        for j in y..self.height.min(y.saturating_add(h)) {
            let p = j * self.stride + x;
            self.pixels[p..p + w.min(self.width - x)].fill(c)
        }
    }
    pub fn label(&mut self, x: usize, y: usize, s: &str, color: u32) {
        Strip {
            surface: self,
            top: 0,
        }
        .label(x, y, s, color)
    }
    pub fn pointer(&mut self, x: usize, y: usize) {
        for j in 0..17 {
            let w = if j < 12 { 1 + j * 3 / 4 } else { 17 - j };
            self.rect(x, y + j, w + 2, 1, 0);
            if j > 0 {
                self.rect(x + 1, y + j, w, 1, 0xffffff)
            }
        }
    }
}

// Drawing coordinates stay relative to the whole client. Only the pixel
// writes are translated, including glyphs split across adjacent strips.
pub(crate) struct Strip<'a, 'b> {
    pub(crate) surface: &'a mut Surface<'b>,
    pub(crate) top: usize,
}
impl Strip<'_, '_> {
    pub(crate) fn rect(&mut self, x: usize, y: usize, w: usize, h: usize, c: u32) {
        let start = y.max(self.top);
        let end = (y + h).min(self.top + self.surface.height);
        if start < end {
            self.surface.rect(x, start - self.top, w, end - start, c)
        }
    }
    fn glyph(&mut self, x: usize, y: usize, ch: char, fg: u32) {
        let n = ch as usize;
        let id = match n {
            9 | 13 | 32 => return,
            33..=126 | 160..=255 => n - 32,
            1024..=1279 => 224 + n - 1024,
            8192..=8303 => 480 + n - 8192,
            0x2116 => 593,
            _ => 592,
        };
        let mask = &include_bytes!("font.raw")[id * 200..][..200];
        for j in
            self.top.saturating_sub(y)..20.min((self.top + self.surface.height).saturating_sub(y))
        {
            for i in 0..10.min(self.surface.width.saturating_sub(x)) {
                let a = mask[j * 10 + i] as u32;
                if a == 0 {
                    continue;
                }
                let pixel =
                    &mut self.surface.pixels[(j + y - self.top) * self.surface.stride + x + i];
                let mix = |m: u32| (((fg & m) * a + (*pixel & m) * (256 - a)) >> 8) & m;
                *pixel = mix(0xff00ff) | mix(0xff00);
            }
        }
    }
    pub fn label(&mut self, x: usize, y: usize, s: &str, color: u32) {
        for (i, c) in s.chars().take(self.surface.width / W).enumerate() {
            self.glyph(x + i * W, y, c, color)
        }
    }
    pub(crate) fn number(&mut self, mut x: usize, y: usize, mut n: usize, color: u32) {
        loop {
            x = x.saturating_sub(W);
            self.glyph(x, y, (b'0' + (n % 10) as u8) as char, color);
            n /= 10;
            if n == 0 {
                break;
            }
        }
    }
}
impl<const N: usize> Editor<N> {
    pub fn draw(&self, b: &mut Surface, name: &str, status: &str) {
        self.draw_strip(b, 0, b.height, name, status);
    }
    /// Render a full-width strip at pixel offset top in a client of height h.
    pub fn draw_strip(&self, b: &mut Surface, top: usize, h: usize, name: &str, status: &str) {
        let w = b.width;
        assert!(top <= h && b.height <= h - top);
        let bottom = top + b.height;
        assert!(
            b.stride >= w
                && b.stride
                    .checked_mul(b.height)
                    .is_some_and(|n| n <= b.pixels.len())
        );
        let mut b = Strip { surface: b, top };
        b.rect(0, 0, w, h, BG);
        b.rect(0, 0, w, 40, BAR);
        b.rect(0, 0, 5, 40, HOT);
        b.label(18, 10, "</> QUILL", HOT);
        let file_x = if w < 360 { 116 } else { 138 };
        b.label(file_x, 10, name, INK);
        if self.dirty {
            b.label(file_x + 4 + name.chars().count() * W, 10, "*", HOT)
        }
        let (row, col) = self.position();
        let selection = self.selection();
        let mut start = 0;
        for (r, line) in self.text().split('\n').enumerate() {
            if r >= self.top + self.rows {
                break;
            }
            let y = Y + r.saturating_sub(self.top) * H;
            if y >= bottom {
                break;
            }
            if r >= self.top && y + H > top {
                if r == row {
                    b.rect(X - 5, y, w.saturating_sub(X + 9), H, 0x1e232c)
                }
                b.number(54, y, r + 1, if row == r { HOT } else { DIM });
                for (i, (off, ch)) in line
                    .char_indices()
                    .chain(core::iter::once((line.len(), ' ')))
                    .skip(self.left)
                    .take(self.cols)
                    .enumerate()
                {
                    let x = X + i * W;
                    if selection.contains(&(start + off)) {
                        b.rect(x, y, W, H, 0x365985)
                    }
                    b.glyph(x, y, ch, INK);
                    if start + off == self.at {
                        b.rect(x, y + 1, 2, H - 2, HOT)
                    }
                }
            }
            start += line.len() + 1;
        }
        let count = self.last() + 1;
        let track = self.rows * H;
        if count > self.rows {
            let thumb = ((track as u64 * self.rows as u64 / count as u64) as usize).max(10);
            let offset = ((track - thumb) as u64 * self.top.min(count - self.rows) as u64
                / (count - self.rows) as u64) as usize;
            b.rect(w.saturating_sub(9), Y + offset, 4, thumb, DIM)
        }
        let y = h.saturating_sub(32);
        b.rect(0, y, w, 32, BAR);
        b.label(15, y + 6, status, INK);
        if w >= 640 {
            b.label(w - 257, y + 6, "Ln       Col       UTF-8", DIM);
            b.number(w - 177, y + 6, row + 1, INK);
            b.number(w - 77, y + 6, col + 1, INK)
        }
    }
}
