# Translating & Adapting Calls

[← Back to Phone Calls README](../README.md)

Phone Calls supports full UTF-8 translations (accented Latin, Cyrillic, CJK, and any glyphs supported by the active `.pelang` language pack).

> **Important for translators — adapt freely!**
> Jokes, puns, idioms, and cultural references often don't make sense when translated word-for-word. Phone Calls replaces each translated call **as a whole**, so you are completely free to rewrite the conversation, change speaker order (`them:` / `aya:`), or use **fewer or more lines** than the English original.

---

## Where Translation Files Go

Mirror the pack's folder structure inside `pe_calls/lang/<code>/`, where `<code>` is the active language pack's code (for example `fr`, `es`, `de`, `pt-br`, `ru`, `ja`):

```text
pe_calls/
  lang/
    fr/
      pe1/
        pack.txt      # translated [caller] names and [pool] switches
        places.txt    # translated [phone] and [area] place names
        day1.txt      # translated Day 1 calls
        day2.txt      # translated Day 2 calls
```

- **Partial translations work:** Any call you haven't translated yet stays in English automatically.
- **Game rules stay untouched:** Translation files only replace player-visible text (`caller`, dialogue lines, `place`, and pool `switch` / `switch_help`). Conditions, priorities, phones, days, and actions always come from the base call file.
- **Broken translation fallback:** If a translated call has a syntax error or 0 lines, the game logs the issue and falls back to the English call.

---

## Example Translation File (`pe_calls/lang/fr/pe1/day2.txt`)

```ini
# Translate shared character names once:
[caller cathy]
name = Cathy

# Translate a location's display name:
[phone central_park]
place = Central Park et le zoo

# Translate a pool's F1 toggle:
[pool crossover]
switch = Appels crossover
switch_help = Appels inspirés d'autres jeux.

# Translate and freely adapt a call (line count and speaker order do NOT have to match English):
[park_wall]
english = 3f9a21c0
them: 17e commissariat, Cathy à l'appareil.
aya: C'est {name}. Quelqu'un a atteint la grille du parc ?
them: Daniel vient d'appeler par radio. Personne ne peut passer de notre côté.
them: Il a demandé qu'on garde une voiture prête devant l'entrée.
aya: Dis-leur surtout de rester loin du mur.
```

### What `english = <hex8>` Does
`english = 3f9a21c0` is a fingerprint of the English lines when the translation was written:
- If the English text is later updated in a new release, **your translation still plays** without interruption.
- **F1 → Writing calls → Check calls** flags it as `"English changed since translated"` so translators know which calls to review.

---

## Generating & Merging Templates Automatically

Use the included Python helper (`mods/pe_phone/tools/phone_calls_translate.py`) to generate a ready-to-edit translation file with `english = <fp8>` hashes and `# en:` reference lines:

```bash
# Generate a fresh template from an English call file:
python -I mods/pe_phone/tools/phone_calls_translate.py mods/pe_phone/calls/pe1/day2.txt -o pe_calls/lang/fr/pe1/day2.txt

# Later, after English updates, merge your existing translations forward:
python -I mods/pe_phone/tools/phone_calls_translate.py mods/pe_phone/calls/pe1/day2.txt \
    --merge pe_calls/lang/fr/pe1/day2.txt \
    -o pe_calls/lang/fr/pe1/day2.txt
```

When `--merge` runs:
- Your existing translated calls (including adapted line counts and speaker changes!) are preserved verbatim.
- Any call whose English text changed gets a `# NOTE: English changed since translated` comment right above it so you can spot it immediately.

---

## Testing a Translation In-Game

1. Select your language pack under **F1 → Language** and restart the game.
2. Put your translated `.txt` files under `pe_calls/lang/<code>/`.
3. Press **F1 → Writing calls → Reload calls** to load your edits live.
4. Use **Try call** + **Play it now** to preview your localized boxes with the active language pack's font, and **Check calls** to check for any lines that wrap too wide or went stale.
