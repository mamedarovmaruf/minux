use quill::{Direction::*, Editor, Error, Event::*, Files, Surface};
struct Mock(Vec<u8>, bool);
impl Files for Mock {
    fn read(&mut self, path: &str, out: &mut [u8]) -> Result<usize, Error> {
        assert_eq!(path, "A.TXT");
        let n = self.0.len();
        if n > out.len() {
            return Err(Error::TooLarge);
        }
        out[..n].copy_from_slice(&self.0);
        Ok(n)
    }
    fn write(&mut self, path: &str, s: &[u8]) -> Result<(), Error> {
        assert_eq!(path, "A.TXT");
        if self.1 {
            return Err(Error::Io(-7));
        }
        self.0 = s.to_vec();
        Ok(())
    }
}
#[test]
fn unicode_edit() {
    let mut e = Editor::<64>::new();
    e.load("Я🙂\n你").unwrap();
    for a in [
        Move(Right, false),
        Delete,
        Text('ё'),
        Move(End, false),
        Delete,
    ] {
        e.event(a).unwrap()
    }
    assert_eq!(e.text(), "Яё你");
    e.event(Backspace).unwrap();
    assert_eq!(e.text(), "Я你")
}
#[test]
fn drag_clipboard() {
    let mut e = Editor::<64>::new();
    e.resize(640, 400);
    e.load("Жук\n日!").unwrap();
    for a in [Down(76, 51), Drag(76, 72), Up, Cut] {
        e.event(a).unwrap()
    }
    assert_eq!(e.text(), "Ж!");
    e.event(Paste).unwrap();
    assert_eq!(e.text(), "Жук\n日!");
    for a in [SelectAll, Copy, Move(End, false), Paste] {
        e.event(a).unwrap()
    }
    assert_eq!(e.text(), "Жук\n日!Жук\n日!")
}
#[test]
fn full_is_atomic() {
    let mut e = Editor::<4>::new();
    e.load("фыв").unwrap_err();
    e.load("abcd").unwrap();
    e.event(Move(Right, true)).unwrap();
    assert_eq!(e.event(Text('ы')), Err(Error::TooLarge));
    assert_eq!(e.selection(), 0..1);
    assert!(!e.dirty());
    assert_eq!(e.text(), "abcd")
}
#[test]
fn scroll_click() {
    let mut e = Editor::<64>::new();
    e.resize(200, 130);
    e.load("0\n1\n2\n3").unwrap();
    e.event(Scroll(90)).unwrap();
    e.event(Down(66, 51)).unwrap();
    assert_eq!(e.position(), (2, 0));
    e.event(Move(Rows(-2), true)).unwrap();
    assert_eq!(e.selection(), 0..4)
}
#[test]
fn safe_io() {
    let mut e = Editor::<8>::new();
    let mut f = Mock(vec![255], true);
    e.load("ok").unwrap();
    assert_eq!(e.open(&mut f, "A.TXT", &mut [0; 9]), Err(Error::Utf8));
    assert_eq!(e.text(), "ok");
    e.event(Text('✓')).unwrap();
    assert!(e.save(&mut f, "A.TXT").is_err());
    assert!(e.dirty());
    f.1 = false;
    e.save(&mut f, "A.TXT").unwrap();
    assert!(!e.dirty());
    e.load("").unwrap();
    e.open(&mut f, "A.TXT", &mut [0; 9]).unwrap();
    assert_eq!(e.text(), "✓ok");
    f.0 = vec![65; 9];
    assert_eq!(e.open(&mut f, "A.TXT", &mut [0; 9]), Err(Error::TooLarge));
    assert_eq!(e.text(), "✓ok")
}
#[test]
fn stride_and_clipping() {
    let mut e = Editor::<64>::new();
    e.load("test Я\n").unwrap();
    for w in [1, 65, 180, 640] {
        let mut pixels = vec![0xfeed; (w + 5) * 200];
        e.resize(w, 200);
        e.draw(
            &mut Surface {
                pixels: &mut pixels,
                width: w,
                height: 200,
                stride: w + 5,
            },
            "A",
            "ok",
        );
        for row in pixels.chunks(w + 5) {
            assert_eq!(&row[w..], &[0xfeed; 5]);
            assert_ne!(row[0], 0xfeed)
        }
    }
}
#[test]
fn scroll_bar_does_not_select() {
    let mut e = Editor::<64>::new();
    e.resize(200, 130);
    e.load("0\n1\n2\n3").unwrap();
    for a in [Down(194, 50), Drag(194, 140), Up] {
        e.event(a).unwrap()
    }
    assert_eq!(e.position(), (0, 0));
    assert!(e.selection().is_empty());
    e.event(Down(66, 51)).unwrap();
    assert_eq!(e.position(), (2, 0));
}

#[test]
fn resize_preserves_document_and_selection() {
    let mut e = Editor::<4096>::new();
    e.load(&"Журнал 012345678901234567890123456789\n".repeat(40))
        .unwrap();
    e.resize(384, 224);
    for ev in [
        Move(Rows(25), false),
        Move(End, false),
        Text('!'),
        Move(Left, true),
        Move(Left, true),
    ] {
        e.event(ev).unwrap();
    }
    let before = (e.text().to_owned(), e.position(), e.selection());
    for (w, h) in [(320, 192), (1904, 900), (500, 350), (320, 192), (384, 224)] {
        e.resize(w, h);
        assert!(e.dirty());
        assert_eq!(e.text(), before.0);
        assert_eq!(e.position(), before.1);
        assert_eq!(e.selection(), before.2);
        assert_eq!(e.page() as usize, (h - 88) / 21);
    }
}

#[test]
fn strips_match_whole_frame_across_glyphs_and_scrollbar() {
    let mut e = Editor::<4096>::new();
    e.load(&"Тест abcdefghijklmnopqrstuvwxyz\n".repeat(50))
        .unwrap();
    e.event(Move(Rows(3), true)).unwrap();
    for (w, h, rows) in [(320, 192, 17), (643, 375, 67), (1904, 900, 45)] {
        e.resize(w, h);
        let mut whole = vec![0; w * h];
        e.draw(
            &mut Surface {
                pixels: &mut whole,
                width: w,
                height: h,
                stride: w,
            },
            "NAME.TXT",
            "Ctrl+S",
        );
        let mut parts = vec![1; w * h];
        for (i, pixels) in parts.chunks_mut(w * rows).enumerate() {
            let height = pixels.len() / w;
            e.draw_strip(
                &mut Surface {
                    pixels,
                    width: w,
                    height,
                    stride: w,
                },
                i * rows,
                h,
                "NAME.TXT",
                "Ctrl+S",
            );
        }
        assert!(whole == parts);
    }
}
