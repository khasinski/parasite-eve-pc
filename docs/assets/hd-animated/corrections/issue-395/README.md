# M228 museum wall in front of the T-rex (#395, #364)

The HD picture of the wall ledge (atlas `1104bb7689152989`) had T-rex teeth and bone painted on
22 of its tiles. The original has only the wall there; the T-rex is in the pieces behind it.

`build_pack.py PACK_0.5.2 OUTPUT` builds pack 0.5.3. It redraws those tiles from the original
picture, smoothed, and removes black specks from two wall tiles of `d0e4c3a88e5794ef`. Every
other file stays byte identical.

Checked in the game (headless GPU, 4x internal resolution, M228): the second jaw on the ledge is
gone. The redrawn part of the ledge is softer than the HD wall beside it, and a few small dark
specks remain in the alcove. A new anchor for the room would give a sharper wall.

This is step 1 of pack 0.5.3; `../issue-348` adds step 2. Published as 0.5.3 on 2026-12-22.
