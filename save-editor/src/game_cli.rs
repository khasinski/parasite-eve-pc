//! The game's headless card commands (`parasite-eve-pc --card ...`), which the editor uses to
//! import and undo. The game holds the one implementation of the import rules: the planner
//! (slots by letter, never overwrite), the lock, the operation journal with undo and crash
//! rollback, and slot history. The editor keeps its own reader only for editing.
//!
//! The editor ships as its own download, so the game is looked for in this order: `--game`,
//! `PE_GAME_EXE`, the editor's folder, the folder above it and any game folder beside it (both
//! downloads unpacked in one place), the macOS app in `/Applications`, then `PATH`.
use std::ffi::{OsStr, OsString};
use std::path::{Path, PathBuf};
use std::process::{Command, Output};

use anyhow::{bail, Context, Result};

/// The game's executable name on this platform.
pub fn exe_name() -> &'static str {
    if cfg!(windows) {
        "parasite-eve-pc.exe"
    } else {
        "parasite-eve-pc"
    }
}

/// Where the game may be, around an editor that lives in `editor_dir`, best first.
pub fn candidates(editor_dir: &Path) -> Vec<PathBuf> {
    let exe = exe_name();
    let app = Path::new("Parasite Eve.app/Contents/MacOS").join(exe);
    let mut dirs = vec![editor_dir.to_path_buf()];
    if let Some(parent) = editor_dir.parent() {
        dirs.push(parent.to_path_buf());
        // Release downloads unpack side by side: Parasite-Eve-<version>-<platform>/ and
        // Parasite-Eve-Save-Editor-<version>-<platform>/.
        let mut games: Vec<PathBuf> = std::fs::read_dir(parent)
            .map(|entries| {
                entries
                    .flatten()
                    .map(|e| e.path())
                    .filter(|p| {
                        p.is_dir()
                            && p.file_name().and_then(OsStr::to_str).is_some_and(|n| {
                                n.starts_with("Parasite-Eve") && !n.contains("Save-Editor")
                            })
                    })
                    .collect()
            })
            .unwrap_or_default();
        games.sort();
        games.reverse(); // the newest version first
        dirs.extend(games);
    }
    let mut out = vec![];
    for dir in dirs {
        out.push(dir.join(exe));
        out.push(dir.join(&app));
    }
    out.push(Path::new("/Applications").join(&app));
    out
}

/// The game to run: `explicit` (from `--game`), else `PE_GAME_EXE`, else the first candidate
/// that exists, else the first `PATH` entry with the game in it.
pub fn find_game(explicit: Option<&Path>) -> Result<PathBuf> {
    if let Some(path) = explicit {
        return Ok(path.to_path_buf());
    }
    if let Some(path) = std::env::var_os("PE_GAME_EXE").filter(|p| !p.is_empty()) {
        return Ok(PathBuf::from(path));
    }
    let editor_dir = std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(Path::to_path_buf));
    let mut search: Vec<PathBuf> = editor_dir.as_deref().map(candidates).unwrap_or_default();
    if let Some(path) = std::env::var_os("PATH") {
        search.extend(std::env::split_paths(&path).map(|d| d.join(exe_name())));
    }
    search.into_iter().find(|p| p.is_file()).with_context(|| {
        format!(
            "The game ({}) wasn't found next to the editor. Pass --game <path to the game>, \
             or set PE_GAME_EXE.",
            exe_name()
        )
    })
}

/// `game --card <args...>`, with its output captured.
pub fn run(game: &Path, args: &[OsString]) -> Result<Output> {
    Command::new(game)
        .arg("--card")
        .args(args)
        .output()
        .with_context(|| format!("Cannot run {}", game.display()))
}

/// The output a front end shows: what the game printed, errors after.
pub fn text(output: &Output) -> String {
    let mut text = String::from_utf8_lossy(&output.stdout).into_owned();
    let err = String::from_utf8_lossy(&output.stderr);
    if !err.trim().is_empty() {
        if !text.is_empty() && !text.ends_with('\n') {
            text.push('\n');
        }
        text.push_str(&err);
    }
    text
}

/// Runs `game --card <args...>`, printing what it prints; fails when the game reports failure.
pub fn forward(game: &Path, args: &[OsString]) -> Result<()> {
    let output = run(game, args)?;
    print!("{}", String::from_utf8_lossy(&output.stdout));
    eprint!("{}", String::from_utf8_lossy(&output.stderr));
    if !output.status.success() {
        bail!("The game's card command failed ({})", output.status);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn candidates_look_beside_the_editor_and_in_game_folders_newest_first() {
        let root = std::env::temp_dir().join(format!("pe-game-cli-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let editor = root.join("Parasite-Eve-Save-Editor-0.16-macos");
        for d in [
            "Parasite-Eve-0.15-macos",
            "Parasite-Eve-0.16-macos",
            "Other",
        ] {
            std::fs::create_dir_all(root.join(d)).unwrap();
        }
        std::fs::create_dir_all(&editor).unwrap();
        let list = candidates(&editor);
        let exe = exe_name();
        assert_eq!(list[0], editor.join(exe));
        assert_eq!(list[2], root.join(exe));
        assert_eq!(list[4], root.join("Parasite-Eve-0.16-macos").join(exe));
        assert_eq!(list[6], root.join("Parasite-Eve-0.15-macos").join(exe));
        assert!(list.iter().all(|p| !p.starts_with(root.join("Other"))));
        assert_eq!(
            list.last().unwrap(),
            &Path::new("/Applications/Parasite Eve.app/Contents/MacOS").join(exe)
        );
        assert_eq!(
            find_game(Some(Path::new("/x/game"))).unwrap(),
            PathBuf::from("/x/game")
        );
        let _ = std::fs::remove_dir_all(&root);
    }

    #[cfg(unix)]
    #[test]
    fn forward_passes_the_arguments_after_card_and_reports_failure() {
        use std::os::unix::fs::PermissionsExt;
        let dir = std::env::temp_dir().join(format!("pe-game-fake-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let game = dir.join("parasite-eve-pc");
        std::fs::write(
            &game,
            "#!/bin/sh\necho \"$@\"\necho oops >&2\n[ \"$2\" = undo ] && exit 1\nexit 0\n",
        )
        .unwrap();
        std::fs::set_permissions(&game, std::fs::Permissions::from_mode(0o755)).unwrap();
        let out = run(
            &game,
            &["import".into(), "a b.mcd".into(), "--dry-run".into()],
        )
        .unwrap();
        assert!(out.status.success());
        assert_eq!(text(&out), "--card import a b.mcd --dry-run\noops\n");
        assert!(forward(&game, &["list".into()]).is_ok());
        assert!(forward(&game, &["undo".into(), "1".into()]).is_err());
        assert!(run(&dir.join("missing"), &[]).is_err());
        let _ = std::fs::remove_dir_all(&dir);
    }
}
