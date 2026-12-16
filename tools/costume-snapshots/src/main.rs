//! costume-snapshots: draws imported costumes beside Aya, one sheet per character.
//!
//! Input: a folder of triangle dumps written by the proportions test
//! (`PE_SNAP=<folder> ctest -R mod-proportions`, with `PE_TEST_DISC` set):
//!   aya_idle.tri, aya_hold.tri, <character>_{rigid,own[,bound,width]}_{idle,hold}.tri
//! each line `t ax ay az bx by bz cx cy cz`, a triangle in world space (y grows down).
//!
//! Output: <character>.png per character: Aya, today's fit (stretched to Aya), the costume's own
//! proportions and, when dumped, those bound across joints and those sized across to Aya, loose and tight; standing (top row)
//! and with Aya's hands together (bottom row). Flat shaded, untextured; one scale per sheet.
//!
//!   costume-snapshots <dumps> <out> [--yaw DEGREES] [--only name,name]

mod font;
mod png;
mod raster;

use std::collections::BTreeSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

use raster::{Canvas, Tri};

const CELL_W: usize = 300;
const CELL_H: usize = 420;
const TOP: usize = 70;
const SUPERSAMPLE: usize = 2;

const BACKGROUND: [u8; 3] = [250, 250, 248];
const RULE: [u8; 3] = [220, 220, 220];
const INK: [u8; 3] = [40, 40, 40];
const FAINT_INK: [u8; 3] = [90, 90, 90];

struct Options {
    dumps: PathBuf,
    out: PathBuf,
    yaw: f64,
    only: Option<Vec<String>>,
}

fn usage() -> String {
    "usage: costume-snapshots <dumps> <out> [--yaw DEGREES] [--only name,name]".to_string()
}

fn parse_args(args: &[String]) -> Result<Options, String> {
    let mut positional = Vec::new();
    let mut yaw = 30.0;
    let mut only = None;
    let mut i = 0;
    while i < args.len() {
        match args[i].as_str() {
            "--yaw" => {
                i += 1;
                yaw = args.get(i).ok_or_else(usage)?.parse().map_err(|_| "--yaw takes a number of degrees".to_string())?;
            }
            "--only" => {
                i += 1;
                let list = args.get(i).ok_or_else(usage)?;
                only = Some(list.split(',').filter(|s| !s.is_empty()).map(str::to_string).collect());
            }
            "-h" | "--help" => return Err(usage()),
            a if a.starts_with("--") => return Err(format!("unknown option {a}\n{}", usage())),
            a => positional.push(PathBuf::from(a)),
        }
        i += 1;
    }
    if positional.len() != 2 {
        return Err(usage());
    }
    let out = positional.pop().unwrap();
    let dumps = positional.pop().unwrap();
    Ok(Options { dumps, out, yaw, only })
}

/// The characters with both fits dumped: `<name>_rigid_idle.tri` present.
fn characters(dir: &Path) -> Result<Vec<String>, String> {
    let mut names = BTreeSet::new();
    let entries = fs::read_dir(dir).map_err(|e| format!("{}: {e}", dir.display()))?;
    for entry in entries.flatten() {
        let file = entry.file_name().to_string_lossy().into_owned();
        if let Some(name) = file.strip_suffix("_rigid_idle.tri") {
            names.insert(name.to_string());
        }
    }
    Ok(names.into_iter().collect())
}

fn load(dir: &Path, stem: &str) -> Result<Vec<Tri>, String> {
    let path = dir.join(format!("{stem}.tri"));
    let text = fs::read_to_string(&path).map_err(|e| format!("{}: {e}", path.display()))?;
    raster::parse_tris(&text).map_err(|e| format!("{}: {e}", path.display()))
}

fn title_case(name: &str) -> String {
    let mut out = String::new();
    for (i, word) in name.split('_').enumerate() {
        if i > 0 {
            out.push(' ');
        }
        let mut chars = word.chars();
        if let Some(c) = chars.next() {
            out.extend(c.to_uppercase());
            out.push_str(chars.as_str());
        }
    }
    out
}

/// The columns a sheet can have, in order: Aya, then each fit whose dumps are there.
const ALL_COLS: [(&str, &str, [u8; 3]); 6] = [
    ("aya", "Aya", [205, 120, 120]),
    ("rigid", "Today: stretched to Aya", [150, 165, 190]),
    ("own", "Own proportions", [140, 190, 150]),
    ("bound", "Own, joints bound", [200, 170, 110]),
    ("width", "Sized, loose (default)", [170, 140, 200]),
    ("tight", "Sized, tight", [120, 170, 190]),
];

/// One character's sheet: a column for Aya and each fit dumped (rigid, own, bound, width, tight) by two rows
/// (idle, hold).
fn sheet(dir: &Path, name: &str, yaw: f64) -> Result<Canvas, String> {
    const ROWS: [(&str, &str); 2] = [("idle", "standing"), ("hold", "hands together")];
    let cols: Vec<(&str, &str, [u8; 3])> = ALL_COLS
        .iter()
        .copied()
        .filter(|(col, _, _)| *col == "aya" || dir.join(format!("{name}_{col}_idle.tri")).exists())
        .collect();
    let n = cols.len();

    let mut meshes = Vec::new();
    for (row, _) in ROWS {
        for &(col, _, _) in &cols {
            let stem = if col == "aya" { format!("aya_{row}") } else { format!("{name}_{col}_{row}") };
            meshes.push(load(dir, &stem)?);
        }
    }
    let (lo, hi) = raster::y_range(meshes.iter().flatten()).ok_or_else(|| format!("{name}: the dumps are empty"))?;
    let s = SUPERSAMPLE;
    let scale = ((CELL_H - 60) * s) as f64 / (hi - lo).max(1.0);

    let mut canvas = Canvas::new(CELL_W * n * s, (TOP + CELL_H * 2) * s, BACKGROUND);
    for (ri, _) in ROWS.iter().enumerate() {
        for (ci, (_, _, colour)) in cols.iter().enumerate() {
            let ox = ((ci * CELL_W) as f64 + CELL_W as f64 / 2.0) * s as f64;
            let oy = ((TOP + ri * CELL_H + 30) * s) as f64 - lo * scale;
            canvas.draw_mesh(&meshes[ri * n + ci], yaw.to_radians(), ox, oy, scale, *colour);
        }
    }
    let mut canvas = canvas.downsample(s);

    font::text(&mut canvas, 12, 16, &format!("{} as an imported costume on Aya (untextured)", title_case(name)), 2, INK);
    for (ri, (_, row_label)) in ROWS.iter().enumerate() {
        let y = TOP + ri * CELL_H;
        canvas.hline(0, CELL_W * n, y, RULE);
        for (ci, (_, col_label, _)) in cols.iter().enumerate() {
            let label = if ci == 0 { format!("{col_label}, {row_label}") } else { col_label.to_string() };
            font::text(&mut canvas, ci * CELL_W + 10, y + 8, &label, 2, FAINT_INK);
        }
    }
    for ci in 1..n {
        canvas.vline(ci * CELL_W, TOP, TOP + CELL_H * 2, RULE);
    }
    Ok(canvas)
}

fn run(opts: &Options) -> Result<Vec<PathBuf>, String> {
    let mut names = characters(&opts.dumps)?;
    if let Some(only) = &opts.only {
        for want in only {
            if !names.contains(want) {
                return Err(format!("no dumps for {want} in {}", opts.dumps.display()));
            }
        }
        names.retain(|n| only.contains(n));
    }
    if names.is_empty() {
        return Err(format!("no <name>_rigid_idle.tri in {}: run mod-proportions with PE_SNAP set first", opts.dumps.display()));
    }
    fs::create_dir_all(&opts.out).map_err(|e| format!("{}: {e}", opts.out.display()))?;
    let mut written = Vec::new();
    for name in names {
        let canvas = sheet(&opts.dumps, &name, opts.yaw)?;
        let path = opts.out.join(format!("{name}.png"));
        fs::write(&path, png::encode(canvas.width, canvas.height, &canvas.rgb)).map_err(|e| format!("{}: {e}", path.display()))?;
        written.push(path);
    }
    Ok(written)
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let opts = match parse_args(&args) {
        Ok(o) => o,
        Err(e) => {
            eprintln!("{e}");
            return ExitCode::from(2);
        }
    };
    match run(&opts) {
        Ok(paths) => {
            for p in paths {
                println!("{}", p.display());
            }
            ExitCode::SUCCESS
        }
        Err(e) => {
            eprintln!("costume-snapshots: {e}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn args() {
        let a: Vec<String> = ["in", "out", "--yaw", "45", "--only", "daniel,ben"].iter().map(|s| s.to_string()).collect();
        let o = parse_args(&a).unwrap();
        assert_eq!(o.dumps, PathBuf::from("in"));
        assert_eq!(o.out, PathBuf::from("out"));
        assert_eq!(o.yaw, 45.0);
        assert_eq!(o.only.unwrap(), vec!["daniel", "ben"]);
        assert!(parse_args(&["one".to_string()]).is_err());
        assert!(parse_args(&["a".into(), "b".into(), "--bogus".into()]).is_err());
    }

    #[test]
    fn names() {
        assert_eq!(title_case("daniel"), "Daniel");
        assert_eq!(title_case("opera_king"), "Opera King");
    }

    #[test]
    fn a_whole_sheet() {
        let dir = std::env::temp_dir().join(format!("costume-snapshots-test-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let tri = "t -10 -100 0 10 -100 0 0 0 0\nt -10 -100 5 10 -100 5 0 0 5\n";
        for stem in ["aya_idle", "aya_hold", "x_rigid_idle", "x_rigid_hold", "x_own_idle", "x_own_hold"] {
            fs::write(dir.join(format!("{stem}.tri")), tri).unwrap();
        }
        let out = dir.join("out");
        let written = run(&Options { dumps: dir.clone(), out: out.clone(), yaw: 0.0, only: None }).unwrap();
        assert_eq!(written, vec![out.join("x.png")]);
        let bytes = fs::read(out.join("x.png")).unwrap();
        assert_eq!(&bytes[..8], b"\x89PNG\r\n\x1a\n");
        assert_eq!(u32::from_be_bytes(bytes[16..20].try_into().unwrap()) as usize, CELL_W * 3);
        assert!(run(&Options { dumps: dir.clone(), out: out.clone(), yaw: 0.0, only: Some(vec!["nobody".into()]) }).is_err());
        for stem in ["x_bound_idle", "x_bound_hold"] {
            fs::write(dir.join(format!("{stem}.tri")), tri).unwrap();
        }
        run(&Options { dumps: dir.clone(), out: out.clone(), yaw: 0.0, only: None }).unwrap();
        let bytes = fs::read(out.join("x.png")).unwrap();
        assert_eq!(u32::from_be_bytes(bytes[16..20].try_into().unwrap()) as usize, CELL_W * 4);
        fs::remove_dir_all(&dir).unwrap();
    }
}
