//! Transfer commands.
use super::*;

pub(super) fn cmd_import_psyz(
    source: &PathBuf,
    target_dir: &PathBuf,
    game: Option<&std::path::Path>,
) -> Result<()> {
    // Into the game's own card: the game imports it, so it is journaled and can be undone.
    if let Some(card) = game_card_of(target_dir) {
        let game = crate::game_cli::find_game(game).context(
            "This folder is the game's memory card; the game does that import (so it can be undone)",
        )?;
        let args: Vec<std::ffi::OsString> = vec![
            "import".into(),
            source.into(),
            "--to".into(),
            (card + 1).to_string().into(),
        ];
        return crate::game_cli::forward(&game, &args);
    }
    let mut container = MemoryCardContainer::open(source)?;
    let written = container.export_to_psyz_dir(target_dir)?;
    println!(
        "Imported {} Parasite Eve save slot(s) from {} into PsyZ directory {}:",
        written.len(),
        source.display(),
        target_dir.display()
    );
    for p in written {
        println!("  -> {}", p.display());
    }
    Ok(())
}

/// Which of the game's current cards (0 or 1) `dir` is, if any.
fn game_card_of(dir: &std::path::Path) -> Option<usize> {
    let dir = fs::canonicalize(dir).ok()?;
    let cards = crate::card_location::current_cards()?;
    cards
        .iter()
        .position(|c| fs::canonicalize(c).ok().as_deref() == Some(dir.as_path()))
}

pub(super) fn cmd_export_card(source: &PathBuf, target_file: &PathBuf) -> Result<()> {
    let mut container = MemoryCardContainer::open(source)?;
    let count = container.active_slot_indices().len();
    container.export_to_ps1_card_image(target_file)?;
    println!(
        "Exported {} Parasite Eve save slot(s) from {} to PS1 memory card image {}.",
        count,
        source.display(),
        target_file.display()
    );
    Ok(())
}

pub(super) fn cmd_export_json(
    source: &PathBuf,
    output: &PathBuf,
    slot: Option<usize>,
) -> Result<()> {
    let container = MemoryCardContainer::open(source)?;
    let idx = resolve_slot_index(&container, slot)?;
    let save = container.slots[idx].as_ref().unwrap();
    let json = serde_json::to_string_pretty(save)?;
    fs::write(output, json)
        .with_context(|| format!("Failed to write JSON to {}", output.display()))?;
    println!(
        "Exported Slot {} ({}) to {}",
        idx + 1,
        save.filename,
        output.display()
    );
    Ok(())
}

pub(super) fn cmd_import_json(
    input: &PathBuf,
    target: &PathBuf,
    slot: Option<usize>,
) -> Result<()> {
    let json_str = fs::read_to_string(input)
        .with_context(|| format!("Failed to read JSON file {}", input.display()))?;
    let mut imported: PeSaveSlot = serde_json::from_str(&json_str)
        .with_context(|| format!("Failed to parse PeSaveSlot JSON from {}", input.display()))?;

    let mut container = MemoryCardContainer::open(target)?;
    let target_idx = if let Some(s) = slot {
        if !(1..=15).contains(&s) {
            bail!("Slot must be 1..=15");
        }
        s - 1
    } else {
        imported.slot_index.min(14)
    };
    imported.slot_index = target_idx;
    let _ = imported.to_bytes();
    container.slots[target_idx] = Some(imported);
    container.save()?;
    println!(
        "Imported JSON save into Slot {} of {}",
        target_idx + 1,
        target.display()
    );
    Ok(())
}
