# Phone Calls — Writer's Guide

**Home** · [Writing Calls](docs/writing-calls.md) · [Locations & Callers](docs/locations-and-callers.md) · [Conditions, Actions & Items](docs/conditions-actions-items.md) · [Pools & Packs](docs/pools-and-packs.md) · [Other Games & Mods](docs/other-games-and-mods.md) · [Translating](docs/translating-calls.md)

---

Write your own phone calls for Parasite Eve (and imported games!) using plain `.txt` files. **No programming experience is needed** — if you can edit a text file in Notepad, you can write calls, create multi-part stories, add F1 on/off switches, reward Aya with Junk, or translate calls into another language.

---

## Pick a Guide

| Guide | Best for... |
|---|---|
| **[Writing Calls](docs/writing-calls.md)** | Step-by-step, copy-paste examples for every kind of call + full settings cheat sheet. |
| **[Locations, Phones & Callers](docs/locations-and-callers.md)** | Looking up phone names (`central_park`, `hospital`), areas, days, discs, and caller names. |
| **[Conditions, Actions & Items](docs/conditions-actions-items.md)** | Making calls react to Aya's HP, ammo, BP, bag items, EX Game, or mods — and giving rewards. |
| **[Pools, Packs & Testing](docs/pools-and-packs.md)** | Organizing bigger packs, tuning random call chances, setting limits, and adding F1 switches. |
| **[Other Games & Mods](docs/other-games-and-mods.md)** | Writing calls for Resident Evil 2 typewriters, Metal Gear Solid Codec, or reacting to other mods. |
| **[Translating Calls](docs/translating-calls.md)** | Translating and adapting calls into other languages (with full freedom to rewrite jokes & pacing). |

---

## 60-Second Quickstart: Your First Call

### Step 1 — Open your `pe_calls` folder
Launch the game, press **F1**, open **Writing calls**, and select **Open calls folder**.

### Step 2 — Create a text file
Inside `pe_calls/`, create a new file called **`my_first_call.txt`** and paste this:

```ini
format = 2

[mine/park_hello]
caller = Daniel
kind = story
tone = serious
day = 2
phones = central_park
priority = 20
once = yes
them: Dollis. You make it into the park okay?
aya: I'm inside, Daniel. {name} out.
them: Keep your head down.
```

> [!TIP]
> `{name}` is automatically replaced with whatever name the player gave Aya!

### Step 3 — Test it right in the game (no restart needed!)
1. Press **F1 → Writing calls → Reload calls**. A message will tell you your calls loaded.
2. Scroll to **Try call**, pick **`mine/park_hello`**, and press **Play it now**.
3. Close the F1 menu — your call will play immediately!
4. Run **Check calls** to double-check that every line fits cleanly inside the dialogue box.

---

## How the Game Chooses Which Call to Play

When Aya saves at a phone, the game looks at every call that fits the current **location**, **day/disc**, **tone**, and **conditions**, then picks in this order:

1. **Gameplay calls** (`kind = gameplay`) — *Highest priority first.* These ignore the player's Serious/Funny filter, and if the player hangs up early with Circle, the call comes back next time.
2. **Story calls** (`kind = story`) — *Highest priority first.* Great for one-time story moments at a specific phone or day.
3. **Random chatter** (`kind = chatter`) — *Picked at random* based on `weight` and pool shares. The game avoids repeating the last 5 calls so conversations stay fresh.

---

## What Ships Out of the Box

With all default mods turned on, the game starts with **4 editable packs (68 calls)** inside `pe_calls/`:

| Folder | Added by | Browse on GitHub / What's inside |
|---|---|---|
| `pe_calls/pe1/` | Phone Calls | **[Browse `calls/pe1/`](calls/pe1/)** — 57 Parasite Eve calls ([`day1.txt`](calls/pe1/day1.txt), [`day2.txt`](calls/pe1/day2.txt), [`day3.txt`](calls/pe1/day3.txt), [`day4.txt`](calls/pe1/day4.txt), [`day5.txt`](calls/pe1/day5.txt), [`day6.txt`](calls/pe1/day6.txt), [`chatter.txt`](calls/pe1/chatter.txt), [`crossover.txt`](calls/pe1/crossover.txt), [`places.txt`](calls/pe1/places.txt), [`pack.txt`](calls/pe1/pack.txt)). |
| `pe_calls/shops/` | Shops mod | 6 armory & supply calls (Warner check-in, Disc 2 reward, EX Game bonus, low-ammo/low-HP/high-BP calls). |
| `pe_calls/wardrobe/` | Wardrobe mod | 3 fun calls reacting when Aya wears a custom outfit. |
| `pe_calls/collection/` | Bestiary mod | 2 research calls from Maeda and the Crime Lab once Aya studies 3+ creatures. |

---

## Troubleshooting Quick Fixes

| What happened? | Why & how to fix it |
|---|---|
| **My call didn't show up in Try call** | Open **`pe_mods.log`** (next to `pe_mods.ini`). It tells you the exact file and line number of any mistake. Most common fixes: make sure `format = 2` is at the top, every call has `caller = ...` and at least one `them:` or `aya:` line, and `[defaults]` is the **very first** section in the file. |
| **Error: "only letters, digits, spaces..."** | English calls only allow the characters in the PS1 font — avoid quotation marks (`"`) and semicolons (`;`). Use single quotes (`'`) instead. |
| **My call loads, but never plays at the phone** | Press **F1 → Writing calls → Check calls** and **Write report** (opens `pe_calls/report.txt`). Check that your `day`, `disc`, `phones`, `tone`, and `needs` match where you are saving. A typo in `needs` or an inactive mod's `does` action keeps a call quiet on purpose. |
| **I want to test a `once = yes` call again** | Use **F1 → Writing calls → Try call → Play it now** (ignores `once`), or press **F1 → Phone Calls → Forget heard calls**. |
| **I broke a built-in `pe1/` call while editing** | Don't worry! The game automatically falls back to the original call until you fix your edit (and never overwrites your file). |
