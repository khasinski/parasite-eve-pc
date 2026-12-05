# Translating & Adapting Calls

[Home](../README.md) · [Writing Calls](writing-calls.md) · [Locations & Callers](locations-and-callers.md) · [Conditions, Actions & Items](conditions-actions-items.md) · [Pools & Packs](pools-and-packs.md) · [Other Games & Mods](other-games-and-mods.md) · **Translating**

---

You can translate any call pack into your own language using plain `.txt` files — including accented letters (`é`, `ñ`, `ü`), Cyrillic, and CJK (when an active `.pelang` language pack supports those characters).

> [!IMPORTANT]
> **Adapt freely — don't force word-for-word translations!**
> Jokes, puns, slang, and cultural references often lose their meaning when translated literally. Phone Calls replaces each translated call **as a whole**, so you are completely free to:
> - Rewrite jokes or references so they feel natural in your language.
> - Use **fewer or more lines** than the English original (for example, turning 2 English lines into 3 localized lines, or combining 3 lines into 1).
> - Change the speaker order (`them:` / `aya:`) when the conversation flows better that way.

---

## Step 1 — Where to Put Your Translation Files

Put your files inside **`pe_calls/lang/<code>/`**, using the same folder structure as the original pack (where `<code>` matches your active language pack, such as `fr`, `es`, `de`, `pt-br`, `ru`, or `ja`):

```text
pe_calls/
  lang/
    fr/
      pe1/
        pack.txt      # translated character names & F1 switches
        places.txt    # translated phone & area names
        day1.txt      # translated Day 1 calls
        day2.txt      # translated Day 2 calls
```

- **Translate at your own pace:** Any call you haven't translated yet automatically stays in English.
- **No need to copy game settings:** Things like `day`, `phones`, `priority`, `needs`, and `does` stay in the English file — your translation file only needs the text the player reads!
- **Safe fallback:** If a translated call has a typo or no lines, the game logs it and safely plays the English version until you fix it.

---

## Step 2 — Example Translation (`pe_calls/lang/fr/pe1/day2.txt`)

Notice how `[park_wall]` below freely adapts the pacing into an extra `them:` line — the game handles it seamlessly!

```ini
# Translate a shared character name once:
[caller cathy]
name = Cathy

# Translate a location's display name:
[phone central_park]
place = Central Park et le zoo

# Translate a pool's F1 toggle:
[pool crossover]
switch = Appels crossover
switch_help = Appels inspirés d'autres jeux.

# Translate and adapt a call freely (different line count & speaker order are totally fine!):
[park_wall]
english = 3f9a21c0
them: 17e commissariat, Cathy à l'appareil.
aya: C'est {name}. Quelqu'un a atteint la grille du parc ?
them: Daniel vient d'appeler par radio. Personne ne peut passer de notre côté.
them: Il a demandé qu'on garde une voiture prête devant l'entrée.
aya: Dis-leur surtout de rester loin du mur.
```

> [!NOTE]
> **What is `english = 3f9a21c0`?**
> It's an optional short code representing the English text at the time you translated it. If the English call is updated in a future release, **your translation still plays** — and **Check calls** simply leaves a friendly reminder (*"English changed since translated"*) so you know which calls to review.

---

## Step 3 — Test Your Translation In-Game

1. Pick your language pack under **F1 → Language** and restart the game.
2. Put your translated `.txt` files inside `pe_calls/lang/<code>/`.
3. Press **F1 → Writing calls → Reload calls** to load your changes live.
4. Use **Try call** + **Play it now** to see how your lines look in the game's font, and run **Check calls** to catch any lines that wrap too wide.

---

<details>
<summary><strong>Optional: Auto-Generate & Merge Translation Templates (Python Helper)</strong></summary>

If you're translating a whole file (like [`mods/pe_phone/calls/pe1/day2.txt`](../calls/pe1/day2.txt)), the included helper script creates a ready-to-edit template with `# en:` reference lines and `english =` codes:

```bash
# Create a fresh template:
python -I mods/pe_phone/tools/phone_calls_translate.py mods/pe_phone/calls/pe1/day2.txt -o pe_calls/lang/fr/pe1/day2.txt

# Carry your existing translations forward after an English update:
python -I mods/pe_phone/tools/phone_calls_translate.py mods/pe_phone/calls/pe1/day2.txt \
    --merge pe_calls/lang/fr/pe1/day2.txt \
    -o pe_calls/lang/fr/pe1/day2.txt
```

When `--merge` runs, all of your existing adapted translations (including custom line counts and speaker order) are kept intact, and any call whose English text changed gets a `# NOTE: English changed since translated` comment right above it.

</details>

---

[← Back to Phone Calls Home](../README.md)
