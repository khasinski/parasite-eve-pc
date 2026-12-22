# costume-snapshots

Draws imported costumes beside Aya, one PNG sheet per character: Aya, today's fit (stretched to
Aya), the costume keeping its own proportions, then (when dumped) bound across joints and sized
across to Aya's, standing and with Aya's hands together. Flat
shaded and untextured; one scale per sheet. No dependencies.

1. Dump the posed models with the proportions test (needs the PE disc):

   ```bash
   PE_SNAP=/tmp/snap PE_TEST_DISC="/path/Parasite Eve (USA) (Disc 1).cue" ./build/mods/test-mod-proportions
   ```

   It writes `aya_{idle,hold}.tri` and `<character>_{rigid,own,bound,width,tight}_{idle,hold}.tri`, one triangle per
   line (`t ax ay az bx by bz cx cy cz`, world space, y down).

2. Draw them:

   ```bash
   cargo run --release --manifest-path tools/costume-snapshots/Cargo.toml -- /tmp/snap build/snapshots
   ```

   Options: `--yaw DEGREES` (view turned about the vertical, default 30), `--only daniel,ben`.

`cargo test` covers the PNG writer, the renderer, the font and a whole sheet from small dumps.
