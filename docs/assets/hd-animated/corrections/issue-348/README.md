# Police car in Central Park (#348)

The car in M058 and M374 kept the original's low-resolution cut-out. Steps of snowy street stuck to
its edge and covered the legs of anyone standing behind it. The car now has a smooth outline of its
own, and the removed street is drawn behind the room.

With `PE_HD_DISC` set to the Disc 1 `.bin`:

```
python3 ../issue-395/build_pack.py PACK_0.5.2 STEP1
cd ../../../hd-widescreen/foreground
python3 hd_matte.py --geometry-key efee8d9c81b626df --native-gap 1130,528,1188,576 M058 0 STEP1 CUT1 0
python3 hd_matte.py --geometry-key 58c2ad6bbf54487a --native-gap 1130,528,1188,576 M374 0 CUT1 CUT2 0
cd -
python3 build_pack.py STEP1 CUT2 PACK_0.5.3
```

Checked in the game (headless GPU, 4x internal resolution): Aya at five spots around the car in M374,
the arrival scene there, and Daniel's scene in M058. The white blocks on her legs are gone and no
holes show around the car. Published as 0.5.3 on 2026-12-22.

`hd_matte.py` also needs `docs/assets/widescreen/catalog.json`, which is not in Git.
