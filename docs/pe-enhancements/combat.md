# PE Enhancements combat reference

[PE Enhancements player guide](README.md)

## Combat presets

Open **F1 → PE Enhancements → Combat → Combat preset**. This applies a group of settings across the combat modules enabled in **Manage mods**.

| Preset | What it sets |
| --- | --- |
| **Original** | Uses native weapon-effect and Parasite Energy rules. Turns off the melee changes, weapon DPS display, and item-menu Combine shortcut. |
| **Enhanced** | Applies Rebalanced weapon and Parasite Energy rules, turns on the DPS display and Combine shortcut, and enables the melee changes with the hit spark off if Melee Combat is loaded. |
| **Custom** | Keeps the individual settings. The preset also shows Custom when enabled modules differ from both presets. |

Applying **Original** or **Enhanced** sets battle frequency to Normal and enables random battles for the current game.

## Melee Combat

The experimental **Melee Combat** module is available in builds configured with `-DPE_MODS=ON -DPE_MELEE_PROTOTYPE=ON`. Enable **Melee Combat** in **F1 → Manage mods**, restart, then open **F1 → PE Enhancements → Combat → Melee**. These options apply to Club 1 through Club 5.

| Setting | Effect |
| --- | --- |
| **Flank follow-up** | Land a nonlethal single-target hit from the side, then press Cross within 0.8 seconds when **FOLLOW UP** appears. The backhand deals one quarter of the first hit's damage, with a minimum of 1, and can finish the target. The attack gets one Steal roll. |
| **Rear hit bonus** | Rear hits gain 25% damage, rounded down. With **Flank follow-up** also enabled, an eligible rear hit can trigger a backhand based on the boosted hit. |
| **Faster windup** | Shortens the time before a club's first swing. |
| **Body-based club reach** | Checks reach against the enemy's body as well as its aim point, which helps when Aya stands beside a long target. |
| **Cancel out-of-reach follow-ups** | Shows **OUT OF REACH** and cancels the backhand if the target is predicted to move beyond club range. |
| **Backhand hit spark** | Adds a blue-white spark on a successful backhand. Off by default. |

The other five switches start on when the module is first enabled. Club 1's **+8 attack** comes from **Combat → Mod effects → Progression gun bonuses** and is available independently of Melee Combat. The optional [EX high-DEF weapon parity](#ex-mode-balance) setting also applies to clubs.

## Enemy tactics and EX combat

Open **F1 → PE Enhancements → Combat**. Each of these features has its own **Enabled** switch and starts off.

### Better AI

Load **PE Enhancements: Better AI** in Manage mods, then open **Combat → Better AI**. It mainly affects groups: compatible regular enemies can spread out, take turns attacking, reposition, or check their range before attacking. Lone enemies change little. Parrots land somewhere new after each swoop. Attack speed and damage stay as in the original game, and so do the pauses between attacks. The **Windup marker** is on by default and shows a yellow exclamation mark above an enemy during a recognized windup.

| Intensity | What changes |
| --- | --- |
| **Balanced** (default) | Enemies coordinate in more readable waves. |
| **Aggressive** | Enemies move into wider pincers and apply pressure faster. |
| **Relentless** | EX-tuned behavior applies the most pressure. |

### Mitochondrial Mutation

Load **PE Enhancements: Mitochondrial Mutation** in Manage mods, then open **Combat → Mitochondrial Mutation**. The mod gives regular enemies traits such as a timed rupture or a link between two enemies.

- **Playthrough** defaults to **EX Only**. Choose **Normal Only** or **Both** to use mutations in a normal playthrough.
- **Scope** defaults to **EX Mode Auto**. You can also use the curated **Pilot (Day 2)**, emphasize the Chrysler Building with **EX + Chrysler Focus**, or choose **All Regular Fights**. **EX Intensity** controls the EX difficulty curve. **Relentless** increases mutation density and introduces Apex packs earlier than **Standard**.
- **Active Casts** lets eligible enemies in EX and Chrysler encounters channel abilities such as Mitochondrial Lance and Resonant Guard. **Sound Cues** defaults to **Impact Only**. **All Cues** adds a windup sound, and **Off** mutes mutation sounds.
- **Indicators** show trait emblems, fuse bars, links, and Apex badges. Check the target preview in battle or the **Mutations** category in the Bestiary to look up traits and casts. **Bonus BP** awards extra Bonus Points for defeating mutated enemies, up to a per-battle cap.

### EX Mode Balance

Open **Combat → EX Mode Balance** with **PE Enhancements: rebalance** loaded. These options apply to eligible regular EX and Chrysler encounters. Each sub-option can be turned off independently.

- **EX Liberate scaling** increases Liberate's damage by 60% and gives it 40% DEF pierce.
- **EX high-DEF weapon parity** gives launchers 35% DEF bypass and shotguns and melee 30% against enemies with at least 80 DEF.
- **EX Chrysler rewards** raises the eligible Junk payout cap from 12 to 18 and advances rare-drop pity by one extra step. This option uses the [Battle rewards](economy.md#battle-rewards) module.

## Weapon and armor effects

Open **F1 → PE Enhancements → Combat → Mod effects**. **Rebalanced** is the default preset.
Choose **Vanilla** for the original values or change individual settings to use **Custom**.

| Setting | Vanilla | Rebalanced |
| --- | --- | --- |
| Heat/Frost against neutral, weak, or resistant enemies | 100%, 150%, 20% | 115%, 150%, 80% |
| Heat+Frost best of two | Off | On, uses the better match when both effects are equipped |
| RoF 7 and RoF 10 per shot | 18% and 13% | 20% and 15% |
| Installed RoF 5, 7, and 10 | Native firing speed and per-shot damage | Fast volleys and 200% damage per full volley |
| Weapon progression bonuses | Off | G3A3 gains 45 attack, M203 4 gains 15, Club 1 gains 8, and selected other guns gain 5–25 |
| Attack All crowd cap | Off | Each target can lose at most 75% of maximum HP in one Attack All turn against a crowd |
| Acid and Tranquilizer chance against resistant or ordinary targets | 0% and 50% | 20% and 60% |
| Acid poison damage | 100% per tick | 125% per tick |
| Critical bonus | +20 points | +40 points |
| Quickdraw bonus | Native speed-stat chance | Adds 15 points to the speed-stat chance |
| Damage taken with Attack Down or Slow Active Time armor | 100% for either | 75% with Attack Down or 85% with Slow Active Time |

The installed RoF options apply to effects added to a gun. A gun's built-in Rate of Fire uses
the per-shot rules.

**Combat → Weapon power (DPS)** estimates sustained firearm damage in item help. It accounts for firing and reload cycles, Aya's turn speed, and the active weapon balance rules. See [Equipment upgrades](economy.md#equipment-upgrades) for ways to change a weapon's stats and effects.

## Combat styles

Choose **F1 → PE Enhancements → Combat styles → Style** outside battle. **Off** is the default
and is called **Vanilla** in the New Game prompt. The choice applies from the next encounter.

| Style | Benefit and tradeoff |
| --- | --- |
| **Quickstep** | A weapon action that first crosses an enemy's half-health threshold or kills an enemy while others remain returns 20% of the AT bar once and starts a three-second movement boost. Aya takes 20% more damage during the rush. |
| **Bulwark** | Guard below a full AT bar and hit back to recover some HP. Aya takes 15% more damage if she remains exposed at full AT. Bulwark falls back to Off while half-bar actions are enabled. |
| **Striker** | Close-range gun hits deal 25% more damage. Damage falls with distance, reaching 25% below normal at maximum range. |
| **Channeler** | Each finished weapon action that damages a living enemy grants one charge. One charge halves the next support power's PE cost. Two make it free and strengthen Heal 1–3 by 25%. At full charge, the first incoming attack warns you and a second can break one charge. |

Wardrobe outfits are cosmetic. Your combat style is set independently under **Style**.

### Reading the style cues

- **Quickstep** can trigger once per weapon action, even if the action hits several targets.
- **Bulwark** guards only while Aya can move freely and has less than full AT. While guarded,
  damage taken is 75% of normal. The next weapon action can spend stored damage on a counter and
  recover some of the lost HP. The blue bar shows guard, the pulsing red bar shows exposure,
  and the orange marker shows a stored counter.
- **Striker** records distance to each target when the gun action begins. The falloff is gradual
  between the close-range zone and the edge of the gun's range.
- **Channeler** spends its stored charges on the next support PE power. A multi-hit enemy attack
  counts as one attack for backlash while the hits are close together. Once Aya commits to a
  discounted spell, damage can no longer change that cast's price.
