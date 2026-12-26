use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::{self, Command, Stdio};

const PROJECT: &str = "minux";
const BUILD_DIR: &str = "build";
const LINKER_SCRIPT: &str = "linker.ld";
const USER_DIR: &str = "user";
const USER_LINKER: &str = "user/user.ld";
const KERNEL_BIN: &str = "kernel.elf";
const DISK_IMG: &str = "disk.img";
const DISK_SIZE: u64 = 16 * 1024 * 1024;

struct Log {
    color: bool,
}

impl Log {
    fn new() -> Self {
        Log { color: env::var_os("NO_COLOR").is_none() }
    }
    fn paint(&self, code: &str, tag: &str) -> String {
        if self.color { format!("\x1b[{code}m{tag}\x1b[0m") } else { tag.to_string() }
    }
    fn info(&self, m: &str) { println!("{} {m}", self.paint("1;36", "[INFO]   ")); }
    fn cmd(&self, m: &str) { println!("{} {m}", self.paint("2", "[CMD]    ")); }
    fn ok(&self, m: &str) { println!("{} {m}", self.paint("1;32", "[SUCCESS]")); }
    fn error(&self, m: &str) { eprintln!("{} {m}", self.paint("1;31", "[ERROR]  ")); }
}

struct Options {
    run: bool,
    clean: bool,
    debug: bool,
    new_disk: bool,
    mos: bool,
}

fn parse_args() -> Result<Options, String> {
    let mut o = Options { run: true, clean: false, debug: false, new_disk: false, mos: false };
    for arg in env::args().skip(1) {
        match arg.as_str() {
            "--mos" => o.mos = true,
            "--no-run" => o.run = false,
            "--clean" => o.clean = true,
            "--debug" => o.debug = true,
            "--new-disk" => o.new_disk = true,
            "-h" | "--help" => {
                println!(
                    "Usage: cargo run -- [--mos] [--no-run] [--clean] [--debug] [--new-disk]\n\n\
                     \x20 --mos      start the standalone MOS console\n\
                     \x20 --no-run   build only, do not launch QEMU\n\
                     \x20 --clean    remove build/ and rebuild from scratch\n\
                     \x20 --debug    launch QEMU with -s -S (waits for GDB on port 1234)\n\
                     \x20 --new-disk delete and recreate disk.img (erases all files on it)\n\n\
                     Environment variables:\n\
                     \x20 CC         choose the C compiler (gcc / clang)\n\
                     \x20 NO_COLOR   disable colored output"
                );
                process::exit(0);
            }
            other => return Err(format!("unknown argument: {other}")),
        }
    }
    Ok(o)
}

fn tool_exists(tool: &str) -> bool {
    Command::new(tool)
        .arg("--version")
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status()
        .map(|s| s.success())
        .unwrap_or(false)
}

fn find_first(candidates: &[String]) -> Option<String> {
    candidates.iter().find(|t| tool_exists(t)).cloned()
}

fn run_step(log: &Log, mut cmd: Command) -> Result<(), String> {
    let prog = cmd.get_program().to_string_lossy().into_owned();
    let args: Vec<String> = cmd.get_args().map(|a| a.to_string_lossy().into_owned()).collect();
    log.cmd(&format!("{prog} {}", args.join(" ")));

    let status = cmd.status().map_err(|e| format!("failed to run `{prog}`: {e}"))?;
    if status.success() { Ok(()) } else { Err(format!("`{prog}` failed ({status})")) }
}

fn is_stale(output: &Path, inputs: &[PathBuf]) -> bool {
    let out_time = match fs::metadata(output).and_then(|m| m.modified()) {
        Ok(t) => t,
        Err(_) => return true,
    };
    inputs.iter().any(|i| {
        fs::metadata(i).and_then(|m| m.modified()).map(|t| t > out_time).unwrap_or(true)
    })
}

fn files_with_ext(ext: &str) -> Result<Vec<PathBuf>, String> {
    let mut v: Vec<PathBuf> = fs::read_dir(".")
        .map_err(|e| format!("failed to read the project directory: {e}"))?
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.is_file() && p.extension().map_or(false, |x| x == ext))
        .collect();
    v.sort();
    Ok(v)
}

struct Toolchain {
    nasm: String,
    cc: String,
    ld: String,
    objcopy: String,
    qemu: String,
}

fn check_tools(log: &Log, need_qemu: bool) -> Result<Toolchain, String> {
    log.info("Checking required tools...");

    let mut cc_candidates: Vec<String> = Vec::new();
    if let Ok(cc) = env::var("CC") {
        if !cc.is_empty() { cc_candidates.push(cc); }
    }
    cc_candidates.extend(["gcc", "clang", "cc"].map(String::from));

    let nasm = find_first(&["nasm".to_string()]);
    let cc = find_first(&cc_candidates);
    let ld = find_first(&["ld".to_string()]);
    let objcopy = find_first(&["objcopy".to_string()]);
    let qemu = find_first(&["qemu-system-x86_64".to_string(), "qemu-system-i386".to_string()]);

    let show = |name: &str, f: &Option<String>| match f {
        Some(p) => log.info(&format!("  found   {name:<10} -> {p}")),
        None => log.error(&format!("  missing {name}")),
    };
    show("nasm", &nasm);
    show("gcc/clang", &cc);
    show("ld", &ld);
    show("objcopy", &objcopy);
    if need_qemu { show("qemu", &qemu); }

    let mut missing = Vec::new();
    if nasm.is_none() { missing.push("nasm"); }
    if cc.is_none() { missing.push("gcc/clang"); }
    if ld.is_none() { missing.push("ld (binutils)"); }
    if objcopy.is_none() { missing.push("objcopy (binutils)"); }
    if need_qemu && qemu.is_none() { missing.push("qemu-system-x86_64"); }
    if !missing.is_empty() {
        return Err(format!(
            "missing tools: {}. Debian/Ubuntu: sudo apt install nasm gcc binutils qemu-system-x86",
            missing.join(", ")
        ));
    }

    Ok(Toolchain {
        nasm: nasm.unwrap(),
        cc: cc.unwrap(),
        ld: ld.unwrap(),
        objcopy: objcopy.unwrap(),
        qemu: qemu.unwrap_or_default(),
    })
}

fn prepare_build_dir(log: &Log, clean: bool) -> Result<PathBuf, String> {
    let dir = PathBuf::from(BUILD_DIR);
    if clean && dir.exists() {
        log.info(&format!("Cleaning `{BUILD_DIR}/`..."));
        fs::remove_dir_all(&dir).map_err(|e| format!("failed to remove {BUILD_DIR}/: {e}"))?;
    }
    fs::create_dir_all(&dir).map_err(|e| format!("failed to create {BUILD_DIR}/: {e}"))?;
    Ok(dir)
}

fn compile_asm_all(log: &Log, tc: &Toolchain, out_dir: &Path) -> Result<Vec<PathBuf>, String> {
    let sources = files_with_ext("asm")?;
    if sources.is_empty() {
        return Err("no .asm files found in the project root".into());
    }

    let mut objects = Vec::new();
    for src in sources {
        let stem = src.file_stem().unwrap().to_string_lossy().into_owned();
        let obj = out_dir.join(format!("{stem}.asm.o"));

        if is_stale(&obj, &[src.clone()]) {
            log.info(&format!("Assembling {} ...", src.display()));
            let mut cmd = Command::new(&tc.nasm);
            cmd.args(["-f", "elf32"]).arg(&src).arg("-o").arg(&obj);
            run_step(log, cmd)?;
        } else {
            log.info(&format!("{stem}.asm.o is up to date, skipping."));
        }
        objects.push(obj);
    }
    Ok(objects)
}

fn compile_c_all(log: &Log, tc: &Toolchain, out_dir: &Path) -> Result<Vec<PathBuf>, String> {
    let sources = files_with_ext("c")?;
    if sources.is_empty() {
        return Err("no .c files found in the project root".into());
    }
    let headers = files_with_ext("h")?;

    let mut objects = Vec::new();
    for src in sources {
        let stem = src.file_stem().unwrap().to_string_lossy().into_owned();
        let obj = out_dir.join(format!("{stem}.o"));

        let mut deps = headers.clone();
        deps.push(src.clone());

        if is_stale(&obj, &deps) {
            log.info(&format!("Compiling {} ...", src.display()));
            let mut cmd = Command::new(&tc.cc);
            cmd.args([
                "-m32", "-ffreestanding", "-fno-stack-protector", "-fno-pic", "-fno-pie",
                "-nostdlib", "-O2", "-Wall", "-Wextra", "-mno-sse", "-mno-mmx", "-c",
            ])
            .arg(&src)
            .arg("-o")
            .arg(&obj);
            run_step(log, cmd)?;
        } else {
            log.info(&format!("{stem}.o is up to date, skipping."));
        }
        objects.push(obj);
    }
    Ok(objects)
}

fn dir_files(dir: &Path, ext: &str) -> Result<Vec<PathBuf>, String> {
    let mut v: Vec<PathBuf> = fs::read_dir(dir)
        .map_err(|e| format!("failed to read {}: {e}", dir.display()))?
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.is_file() && p.extension().map_or(false, |x| x == ext))
        .collect();
    v.sort();
    Ok(v)
}

fn user_program_names() -> Result<Vec<String>, String> {
    let rd = fs::read_dir(USER_DIR).map_err(|e| format!("failed to read {USER_DIR}/: {e}"))?;
    let mut names: Vec<String> = rd
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.is_dir())
        .filter_map(|p| p.file_name().map(|n| n.to_string_lossy().into_owned()))
        .filter(|n| n.as_str() != "lib")
        .collect();
    names.sort();
    Ok(names)
}

// Horizontal gradients: length minus one, first RGB, last RGB.
// Intersect the slopes that keep each intermediate channel within four
// levels of its source. Sharp edges terminate a span automatically.
fn pack_wall(rgb: &[u8]) -> Vec<u8> {
    let mut out = Vec::new();
    for row in rgb.chunks_exact(1920 * 3) {
        let mut x = 0;
        while x < row.len() {
            let mut low = [i32::MIN; 3];
            let mut high = [i32::MAX; 3];
            let mut last = 0;
            for step in 1..256.min((row.len() - x) / 3) {
                let mut valid = true;
                let mut stop = false;
                for c in 0..3 {
                    let delta = row[x + 3 * step + c] as i32 - row[x + c] as i32;
                    let slope = |d: i32| (d << 16) / step as i32;
                    let v = slope(delta);
                    valid &= low[c] <= v && v <= high[c];
                    low[c] = low[c].max(slope(delta - 4));
                    high[c] = high[c].min(slope(delta + 4));
                    stop |= low[c] > high[c];
                }
                if valid { last = step; }
                if stop { break; }
            }
            out.push(last as u8);
            out.extend_from_slice(&row[x..x+3]);
            x += 3 * (last + 1);
            out.extend_from_slice(&row[x-3..x]);
        }
    }
    out
}

fn desktop_assets(log: &Log, tc: &Toolchain, out: &Path) -> Result<PathBuf, String> {
    let object = out.join("desktop_assets.o");
    let images = ["assets/gremlin.webp", "assets/minuxplanet.webp", "assets/neon.webp", "assets/clouds.webp",
                  "assets/Sunset.webp", "assets/Aurora.webp", "assets/Desert.webp",
                  "assets/Waves.webp", "assets/Islands.webp", "assets/Saturn.webp", "assets/Minux.webp"];
    let labels = "assets/desktop-labels.txt";
    let english = "assets/desktop-labels-en.txt";
    let mut deps = vec!["assets/mos.webp".into(), "assets/quill.webp".into(), "assets/trash.webp".into(), "assets/trash1.webp".into(),
                        "assets/clock_widget_mark.webp".into(), "assets/analog_clock_preview.webp".into(),
                        "assets/digital_clock_preview.webp".into(), labels.into(), english.into(), "src/main.rs".into()];
    deps.extend(images.map(PathBuf::from));
    for (app, size) in [("mos",24),("mos",42),("mos",66),("quill",24),("quill",42),("quill",66),
                        ("trash",30),("trash",52),("trash",66),("trash1",30),("trash1",52),("trash1",66)] {
        deps.push(out.join(format!("{app}{size}.rgba")));
    }
    for name in ["widgets_mark42", "widget_analog112", "widget_digital196x86"] {
        deps.push(out.join(format!("{name}.rgba")));
    }
    if is_stale(&object, &deps) {
        let tool = find_first(&["magick".into(), "convert".into()])
            .ok_or("Install ImageMagick with WebP support and fonts-dejavu-core")?;
        // ImageMagick may warn about a missing font and still exit successfully.
        let fonts = Command::new(&tool).args(["-list", "font"]).output()
            .map_err(|e| format!("Cannot list ImageMagick fonts: {e}"))?;
        let list = String::from_utf8_lossy(&fonts.stdout);
        let hint = "Fedora: sudo dnf install dejavu-sans-fonts dejavu-sans-mono-fonts; Debian/Ubuntu: sudo apt install fonts-dejavu-core";
        for font in ["DejaVu-Sans", "DejaVu-Sans-Mono"] {
            if !list.lines().any(|line| line.trim().strip_prefix("Font:").map(str::trim) == Some(font)) {
                return Err(format!("ImageMagick cannot find {font}. {hint}"));
            }
        }
        let mut thumbs = Vec::new();
        let mut walls = Vec::new();
        for image in images {
            for size in ["1920x1080", "160x90"] {
                let mut cmd = Command::new(&tool);
                cmd.arg(image).args(["-filter", "Lanczos", "-resize", &format!("{size}^"),
                    "-gravity", "Center", "-extent", size, "-depth", "8", "rgb:-"]);
                let data = cmd.output().map_err(|e| e.to_string())?;
                let full = size == "1920x1080";
                let pixels = if full { 1920*1080 } else { 160*90 };
                if !data.status.success() || data.stdout.len() != pixels*3 {
                    return Err(format!("Cannot render {image} at {size}"));
                }
                if full {
                    let packed = pack_wall(&data.stdout);
                    walls.extend_from_slice(&(packed.len() as u32).to_le_bytes());
                    walls.extend(packed);
                } else {
                    thumbs.extend(data.stdout);
                }
            }
        }
        fs::write(out.join("walls.bin"), walls).map_err(|e| e.to_string())?;
        fs::write(out.join("thumbs.rgb"), thumbs).map_err(|e| e.to_string())?;

        // Strip the transparent margin before scaling the same artwork for each surface.
        for (app, size) in [("mos",24), ("mos",42), ("mos",66), ("quill",24), ("quill",42), ("quill",66),
                            ("trash",30), ("trash",52), ("trash",66), ("trash1",30), ("trash1",52), ("trash1",66)] {
            let mut icon = Command::new(&tool);
            icon.arg(format!("assets/{app}.webp")).args(["-trim", "+repage", "-filter", "Lanczos", "-resize"])
                .arg(format!("{size}x{size}")).args(["-background", "none", "-gravity", "center", "-extent"])
                .arg(format!("{size}x{size}")).args(["-depth", "8"])
                .arg(format!("rgba:{}/{app}{size}.rgba", out.display()));
            run_step(log, icon)?;
        }

        for (source, name, size) in [("clock_widget_mark.webp", "widgets_mark42", "42x42"),
                                     ("analog_clock_preview.webp", "widget_analog112", "112x112"),
                                     ("digital_clock_preview.webp", "widget_digital196x86", "196x86")] {
            let mut image = Command::new(&tool);
            image.arg(format!("assets/{source}")).args(["-trim", "+repage", "-filter", "Lanczos", "-resize"])
                .arg(format!("{size}^"))
                .args(["-background", "none", "-gravity", "center", "-extent"])
                .arg(size).args(["-depth", "8"])
                .arg(format!("rgba:{}/{name}.rgba", out.display()));
            run_step(log, image)?;
        }

        // Two banks of 320x26 masks in enum label order. Keep the desktop below 24 MiB.
        let text = fs::read_to_string(labels).map_err(|e| e.to_string())?;
        let en = fs::read_to_string(english).map_err(|e| e.to_string())?;
        if text.lines().count() != en.lines().count() {
            return Err("Desktop label counts differ between Russian and English".into());
        }
        let mut cmd = Command::new(&tool);
        cmd.arg("-size").arg(format!("640x{}", text.lines().count() * 2 * 52))
            .args(["xc:black", "-fill", "white", "-font", "DejaVu-Sans", "-pointsize", "32"]);
        for (i, label) in text.lines().chain(en.lines()).enumerate() {
            cmd.arg("-annotate").arg(format!("+0+{}", i * 52 + 38)).arg(label);
        }
        cmd.args(["-resize", "50%", "-depth", "8"]).arg(format!("gray:{}/labels.gray", out.display()));
        run_step(log, cmd)?;
        // The large terminal uses a native 16x32 raster, including the CP437
        // symbols that use the built-in bitmap font at normal size.
        const CP437: &str = concat!(
            " ☺☻♥♦♣♠•◘○◙♂♀♪♫☼►◄↕‼¶§▬↨↑↓→←∟↔▲▼",
            " !\"#$%&'()*+,-./0123456789:;<=>?",
            "@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_",
            "`abcdefghijklmnopqrstuvwxyz{|}~⌂",
            "ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒ",
            "áíóúñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐",
            "└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀",
            "αßΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■ ",
        );
        for (file, large) in [("mono.gray", false), ("mono16.gray", true)] {
            let mut glyphs = Command::new(&tool);
            let (size, points, baseline) = if large {
                ("16x32", "26", "+0+24")
            } else {
                ("32x64", "52", "+0+49")
            };
            glyphs.args(["-size", size, "-fill", "white",
                         "-font", "DejaVu-Sans-Mono", "-pointsize", points]);
            // Render in isolated cells so accents and box drawing never bleed into neighbors.
            for (code, ch) in CP437.chars().enumerate() {
                if !large && !(32..=127).contains(&code) { continue; }
                glyphs.args(["(", "xc:black"]);
                if ch != ' ' && (large || code != 127) {
                    let text = match ch {
                        '%' => "%%".to_owned(),
                        '\\' => r"\\".to_owned(),
                        _ => ch.to_string(),
                    };
                    glyphs.args(["-annotate", baseline]).arg(text);
                }
                glyphs.arg(")");
            }
            glyphs.arg("-append");
            if !large { glyphs.args(["-resize", "25%"]); }
            glyphs.args(["-depth", "8"]).arg(format!("gray:{}/{file}", out.display()));
            run_step(log, glyphs).map_err(|e| format!("{e} rendering DejaVu-Sans-Mono. {hint}"))?;
            let mask = fs::read(out.join(file)).map_err(|e| e.to_string())?;
            let (slots, area, first) = if large { (256, 512, 33) } else { (96, 128, 1) };
            if mask.len() != slots * area || mask.chunks_exact(area).skip(first).take(94).any(|g| g.iter().all(|&v| v == 0)) {
                return Err(format!("Invalid or empty DejaVu-Sans-Mono glyphs in {file}. {hint}"));
            }
        }

        let mut ld = Command::new(&tc.ld);
        ld.current_dir(out).args(["-r", "-b", "binary", "-m", "elf_i386",
                                  "-o", "desktop_assets.o", "walls.bin", "thumbs.rgb", "labels.gray", "mono.gray", "mono16.gray",
                                  "mos24.rgba", "mos42.rgba", "mos66.rgba",
                                  "quill24.rgba", "quill42.rgba", "quill66.rgba",
                                  "trash30.rgba", "trash52.rgba", "trash66.rgba",
                                  "trash130.rgba", "trash152.rgba", "trash166.rgba",
                                  "widgets_mark42.rgba", "widget_analog112.rgba", "widget_digital196x86.rgba"]);
        run_step(log, ld)?;
    }
    Ok(object)
}

fn trash_assets(log: &Log, tc: &Toolchain, out: &Path) -> Result<PathBuf, String> {
    let object = out.join("trash_assets.o");
    let deps = [PathBuf::from("assets/trash.webp"), PathBuf::from("assets/trash1.webp"),
                PathBuf::from("src/main.rs"), out.join("trash_empty96.rgba"), out.join("trash_filled96.rgba")];
    if is_stale(&object, &deps) {
        let tool = find_first(&["magick".into(), "convert".into()])
            .ok_or("Install ImageMagick with WebP support")?;
        for (source, name) in [("trash.webp", "trash_empty96"), ("trash1.webp", "trash_filled96")] {
            let mut icon = Command::new(&tool);
            icon.arg(format!("assets/{source}")).args(["-trim", "+repage", "-filter", "Lanczos", "-resize", "96x96",
                "-background", "none", "-gravity", "center", "-extent", "96x96", "-depth", "8"])
                .arg(format!("rgba:{}/{name}.rgba", out.display()));
            run_step(log, icon)?;
        }
        let mut ld = Command::new(&tc.ld);
        ld.current_dir(out).args(["-r", "-b", "binary", "-m", "elf_i386", "-o", "trash_assets.o",
                                  "trash_empty96.rgba", "trash_filled96.rgba"]);
        run_step(log, ld)?;
    }
    Ok(object)
}

fn build_user_program(log: &Log, tc: &Toolchain, out_dir: &Path, name: &str) -> Result<PathBuf, String> {
    let prog_dir = Path::new(USER_DIR).join(name);
    let lib_dir = Path::new(USER_DIR).join("lib");

    let mut sources = dir_files(&prog_dir, "c")?;
    sources.extend(dir_files(&lib_dir, "c")?);
    sources.push(PathBuf::from("kstring.c"));

    let mut headers = files_with_ext("h")?;
    headers.extend(dir_files(&prog_dir, "h")?);
    headers.extend(dir_files(&lib_dir, "h")?);

    let mut objects: Vec<PathBuf> = Vec::new();
    for src in &sources {
        let stem = src.file_stem().unwrap().to_string_lossy().into_owned();
        let obj = out_dir.join(format!("u_{name}_{stem}.o"));

        let mut deps = headers.clone();
        deps.push(src.clone());

        if is_stale(&obj, &deps) {
            log.info(&format!("Compiling {} ...", src.display()));
            let mut cmd = Command::new(&tc.cc);
            cmd.args([
                "-m32", "-ffreestanding", "-fno-stack-protector", "-fno-pic", "-fno-pie",
                "-nostdlib", "-O2", "-Wall", "-Wextra", "-mno-sse", "-mno-mmx",
                "-fno-tree-loop-distribute-patterns", "-fno-asynchronous-unwind-tables",
                "-I.", "-Iuser/lib", "-c",
            ])
            .arg(src)
            .arg("-o")
            .arg(&obj);
            run_step(log, cmd)?;
        } else {
            log.info(&format!("u_{name}_{stem}.o is up to date, skipping."));
        }
        objects.push(obj);
    }

    if name == "quill" {
        // Keep Cargo output under build/ so --clean also rebuilds core and Quill.
        let target = out_dir.canonicalize().map_err(|e| e.to_string())?.join("rust");
        let mut cargo = Command::new("rustup");
        cargo.current_dir(&prog_dir).env("RUSTC_BOOTSTRAP","1")
            .args(["run", "1.85.0", "cargo", "rustc", "--release", "--lib", "--crate-type", "staticlib", "--locked",
                   "--features", "minux", "--target", "i386.json", "-Zbuild-std=core,compiler_builtins",
                   "-Zbuild-std-features=compiler-builtins-mem", "--target-dir"]).arg(&target);
        run_step(log,cargo)?;
        objects.push(target.join("i386/release/libquill.a"));
    }
    if name == "desktop" {
        objects.push(desktop_assets(log, tc, out_dir)?);
    }
    if name == "trash" {
        objects.push(trash_assets(log, tc, out_dir)?);
    }
    let elf = out_dir.join(format!("{name}.elf"));
    let mut deps = objects.clone();
    deps.push(PathBuf::from(USER_LINKER));
    if is_stale(&elf, &deps) {
        log.info(&format!("Linking user program {name} ..."));
        let mut cmd = Command::new(&tc.ld);
        cmd.args(["-m", "elf_i386", "-T", USER_LINKER, "-o"])
            .arg(&elf)
            .args(&objects);
        run_step(log, cmd)?;
    }

    let bin = out_dir.join(format!("{name}.bin"));
    if is_stale(&bin, &[elf.clone()]) {
        let mut cmd = Command::new(&tc.objcopy);
        cmd.args(["-O", "binary"]).arg(&elf).arg(&bin);
        run_step(log, cmd)?;
    }

    let blob = out_dir.join(format!("{name}.bin.o"));
    if is_stale(&blob, &[bin.clone()]) {
        // Run inside build/ so the symbol names do not contain the path.
        let mut cmd = Command::new(&tc.ld);
        cmd.current_dir(out_dir)
            .args(["-r", "-b", "binary", "-m", "elf_i386", "-o"])
            .arg(format!("{name}.bin.o"))
            .arg(format!("{name}.bin"));
        run_step(log, cmd)?;
    }
    Ok(blob)
}

fn build_user_all(log: &Log, tc: &Toolchain, out_dir: &Path) -> Result<Vec<PathBuf>, String> {
    let names = user_program_names()?;
    if names.is_empty() {
        return Err(format!("no user programs found in {USER_DIR}/"));
    }
    let mut blobs = Vec::new();
    for name in names {
        blobs.push(build_user_program(log, tc, out_dir, &name)?);
    }
    Ok(blobs)
}

fn link(log: &Log, tc: &Toolchain, out_dir: &Path, objects: &[PathBuf]) -> Result<PathBuf, String> {
    let out = out_dir.join(KERNEL_BIN);
    let mut deps = objects.to_vec();
    deps.push(PathBuf::from(LINKER_SCRIPT));
    if !is_stale(&out, &deps) {
        log.info(&format!("{KERNEL_BIN} is up to date, skipping link."));
        return Ok(out);
    }
    log.info("Linking kernel...");
    let mut cmd = Command::new(&tc.ld);
    cmd.args(["-m", "elf_i386", "-z", "noexecstack", "-T", LINKER_SCRIPT, "-o"])
        .arg(&out)
        .args(objects);
    run_step(log, cmd)?;
    Ok(out)
}

fn prepare_disk(log: &Log, reset: bool) -> Result<PathBuf, String> {
    let path = PathBuf::from(DISK_IMG);
    if reset && path.exists() {
        log.info(&format!("Removing {DISK_IMG}..."));
        fs::remove_file(&path).map_err(|e| format!("failed to remove {DISK_IMG}: {e}"))?;
    }
    if !path.exists() {
        log.info(&format!("Creating blank {DISK_IMG} (16 MiB), run `format yes` in MOS to set it up"));
        let file = fs::File::create(&path).map_err(|e| format!("failed to create {DISK_IMG}: {e}"))?;
        file.set_len(DISK_SIZE).map_err(|e| format!("failed to size {DISK_IMG}: {e}"))?;
    }
    Ok(path)
}

fn run_qemu(log: &Log, tc: &Toolchain, kernel: &Path, disk: &Path, opts: &Options) -> Result<(), String> {
    let mut cmd = Command::new(&tc.qemu);
    cmd.arg("-kernel").arg(kernel);
    cmd.arg("-drive").arg(format!("file={},format=raw,if=ide", disk.display()));
    cmd.args(["-vga", "std"]);
    if opts.mos { cmd.args(["-append", "mos"]); }
    if opts.debug {
        log.info("Debug mode: QEMU is waiting for GDB on localhost:1234");
        log.info("In another terminal: gdb build/kernel.elf -ex 'target remote :1234'");
        cmd.args(["-s", "-S"]);
    } else {
        log.info("Launching QEMU (close the window or press Ctrl+C to exit)...");
    }
    run_step(log, cmd)
}

fn build_and_run(log: &Log, opts: &Options) -> Result<(), String> {
    log.info(&format!("=== {PROJECT}: build & run ==="));

    if !Path::new(LINKER_SCRIPT).is_file() || !Path::new(USER_LINKER).is_file() {
        return Err(format!("`{LINKER_SCRIPT}` not found. Run `cargo run` from the {PROJECT} project root."));
    }

    let tc = check_tools(log, opts.run)?;
    let out_dir = prepare_build_dir(log, opts.clean)?;

    let mut objects = compile_asm_all(log, &tc, &out_dir)?;
    objects.extend(compile_c_all(log, &tc, &out_dir)?);
    objects.extend(build_user_all(log, &tc, &out_dir)?);
    let kernel = link(log, &tc, &out_dir, &objects)?;

    log.ok(&format!("Build complete! -> {}", kernel.display()));

    if opts.run {
        let disk = prepare_disk(log, opts.new_disk)?;
        run_qemu(log, &tc, &kernel, &disk, opts)?;
    }
    Ok(())
}

fn main() {
    let log = Log::new();
    let opts = match parse_args() {
        Ok(o) => o,
        Err(e) => {
            log.error(&e);
            process::exit(2);
        }
    };
    if let Err(e) = build_and_run(&log, &opts) {
        log.error(&e);
        log.error("Build failed.");
        process::exit(1);
    }
}
