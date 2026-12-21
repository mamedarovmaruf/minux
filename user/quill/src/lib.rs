#![no_std]
mod paint;
use core::{ops::Range, str};
pub use paint::Surface;

#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub enum Error {
    TooLarge,
    Utf8,
    Missing,
    Io(i32),
}
pub trait Files {
    /// Return the complete file or TooLarge. Never return a truncated prefix.
    fn read(&mut self, name: &str, out: &mut [u8]) -> Result<usize, Error>;
    fn write(&mut self, name: &str, data: &[u8]) -> Result<(), Error>;
}
#[derive(Clone, Copy)]
pub enum Event {
    Text(char),
    Backspace,
    Delete,
    SelectAll,
    Copy,
    Cut,
    Paste,
    Move(Direction, bool),
    Down(usize, usize),
    Drag(usize, usize),
    Up,
    Scroll(i32),
}
#[derive(Clone, Copy)]
pub enum Direction {
    Left,
    Right,
    Home,
    End,
    Rows(i32),
}
pub struct Editor<const N: usize> {
    data: [u8; N],
    clip: [u8; N],
    len: usize,
    clen: usize,
    at: usize,
    anchor: usize,
    top: usize,
    left: usize,
    rows: usize,
    cols: usize,
    drag: bool,
    scrolling: bool,
    width: usize,
    dirty: bool,
}
const X: usize = 66;
const Y: usize = 50;
const W: usize = 10;
const H: usize = 21;
fn shift(n: usize, d: i32) -> usize {
    n.saturating_add_signed(d as isize)
}

impl<const N: usize> Editor<N> {
    pub const fn new() -> Self {
        Self {
            data: [0; N],
            clip: [0; N],
            len: 0,
            clen: 0,
            at: 0,
            anchor: 0,
            top: 0,
            left: 0,
            rows: 1,
            cols: 1,
            drag: false,
            scrolling: false,
            width: 0,
            dirty: false,
        }
    }
    pub fn resize(&mut self, w: usize, h: usize) {
        self.width = w;
        self.cols = (w.saturating_sub(X + 16) / W).max(1);
        self.rows = (h.saturating_sub(Y + 38) / H).max(1);
        // Fill newly available space when enlarging near EOF or after horizontal scrolling.
        self.top = self.top.min((self.last() + 1).saturating_sub(self.rows));
        self.left = self
            .left
            .min((self.position().1 + 1).saturating_sub(self.cols));
        self.reveal()
    }
    pub fn page(&self) -> i32 {
        self.rows as i32
    }
    pub fn dirty(&self) -> bool {
        self.dirty
    }
    pub fn text(&self) -> &str {
        str::from_utf8(&self.data[..self.len]).unwrap()
    }
    pub fn load(&mut self, s: &str) -> Result<(), Error> {
        if s.len() > N {
            return Err(Error::TooLarge);
        }
        self.data[..s.len()].copy_from_slice(s.as_bytes());
        self.len = s.len();
        self.at = 0;
        self.anchor = 0;
        self.left = 0;
        self.top = 0;
        self.drag = false;
        self.scrolling = false;
        self.dirty = false;
        Ok(())
    }
    pub fn open(&mut self, f: &mut impl Files, name: &str, tmp: &mut [u8]) -> Result<(), Error> {
        let n = f.read(name, tmp)?;
        self.load(str::from_utf8(tmp.get(..n).ok_or(Error::TooLarge)?).map_err(|_| Error::Utf8)?)
    }
    pub fn save(&mut self, f: &mut impl Files, name: &str) -> Result<(), Error> {
        f.write(name, &self.data[..self.len])?;
        self.dirty = false;
        Ok(())
    }
    pub fn selection(&self) -> Range<usize> {
        self.at.min(self.anchor)..self.at.max(self.anchor)
    }
    pub fn position(&self) -> (usize, usize) {
        let s = &self.text()[..self.at];
        (
            s.bytes().filter(|&b| b == 10).count(),
            s.rsplit('\n').next().unwrap().chars().count(),
        )
    }
    fn last(&self) -> usize {
        self.data[..self.len].iter().filter(|&&b| b == 10).count()
    }
    fn index(&self, row: usize, col: usize) -> usize {
        let mut start = 0;
        for (i, s) in self.text().split('\n').enumerate() {
            if i == row {
                return start + s.char_indices().nth(col).map_or(s.len(), |x| x.0);
            }
            start += s.len() + 1;
        }
        self.len
    }
    fn reveal(&mut self) {
        let (r, c) = self.position();
        self.top = self.top.clamp((r + 1).saturating_sub(self.rows), r);
        self.left = self.left.clamp((c + 1).saturating_sub(self.cols), c);
    }
    fn adjacent(&self, right: bool) -> usize {
        let s = self.text();
        if right {
            self.at + s[self.at..].chars().next().map_or(0, char::len_utf8)
        } else {
            self.at - s[..self.at].chars().next_back().map_or(0, char::len_utf8)
        }
    }
    fn replace(&mut self, typed: Option<&str>) -> Result<(), Error> {
        let r = self.selection();
        let bytes = typed.map_or(&self.clip[..self.clen], str::as_bytes);
        if bytes.len() > N - (self.len - r.len()) {
            return Err(Error::TooLarge);
        }
        if !r.is_empty() || !bytes.is_empty() {
            let end = r.start + bytes.len();
            self.data.copy_within(r.end..self.len, end);
            self.data[r.start..end].copy_from_slice(bytes);
            self.len = self.len - r.len() + bytes.len();
            self.at = end;
            self.anchor = end;
            self.dirty = true;
        }
        Ok(())
    }
    pub fn event(&mut self, e: Event) -> Result<(), Error> {
        use Direction::*;
        use Event::*;
        match e {
            Scroll(d) => {
                self.top = shift(self.top, d).min((self.last() + 1).saturating_sub(self.rows));
                return Ok(());
            }
            Down(x, y) | Drag(x, y) => {
                let down = matches!(e, Down(..));
                if down {
                    self.drag = y >= Y && y < Y + self.rows * H;
                    self.scrolling = self.drag && self.width >= 16 && x >= self.width - 14;
                }
                if self.scrolling {
                    let span = self.rows * H - 1;
                    let max = (self.last() + 1).saturating_sub(self.rows);
                    self.top =
                        (y.saturating_sub(Y).min(span) as u64 * max as u64 / span as u64) as usize;
                    return Ok(());
                }
                if !self.drag {
                    return Ok(());
                }
                let row = if y < Y {
                    self.top.saturating_sub(1)
                } else {
                    self.top + ((y - Y) / H).min(self.rows)
                };
                let col = if x < X {
                    self.left.saturating_sub(1)
                } else {
                    self.left + ((x - X + W / 2) / W).min(self.cols)
                };
                self.at = self.index(row, col);
                if down {
                    self.anchor = self.at
                }
            }
            Up => {
                self.drag = false;
                self.scrolling = false;
                return Ok(());
            }
            SelectAll => {
                self.anchor = 0;
                self.at = self.len
            }
            Copy | Cut => {
                let r = self.selection();
                if r.is_empty() {
                    return Ok(());
                }
                self.clen = r.len();
                self.clip[..self.clen].copy_from_slice(&self.data[r]);
                if matches!(e, Cut) {
                    self.replace(Some(""))?
                }
            }
            Paste => {
                if self.clen != 0 {
                    self.replace(None)?
                }
            }
            Text(c) => self.replace(Some(c.encode_utf8(&mut [0; 4])))?,
            Backspace | Delete => {
                if self.at == self.anchor {
                    self.anchor = self.adjacent(matches!(e, Delete))
                }
                self.replace(Some(""))?
            }
            Move(dir, extend) => {
                let (r, c) = self.position();
                self.at = match dir {
                    Left | Right => self.adjacent(matches!(dir, Right)),
                    Home => self.index(r, 0),
                    End => self.index(r, usize::MAX),
                    Rows(d) => self.index(shift(r, d).min(self.last()), c),
                };
                if !extend {
                    self.anchor = self.at
                }
            }
        }
        self.reveal();
        Ok(())
    }
}

#[cfg(feature = "minux")]
mod window;
