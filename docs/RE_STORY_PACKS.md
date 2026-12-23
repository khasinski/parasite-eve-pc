# Story packs for Resident Evil (design)

**Status, 2026-12-22: R0 (the list), R1 (one person, message and voice), R2 (notes), R3 (everybody, and recordings) and R4 (the menu, the check and the guide) are built. Notes were checked as pictures, on all 25 of RE2's, not yet in the running game. Barry has been seen in Kendo's place in the running game, without a window or sound; the subtitles and the silenced voices haven't been tried with both.**

A story pack is a folder of text files (and optional sound recordings) that changes who is in a Resident Evil
game and what they say, write and do. It is one system for RE1, RE2 and RE3.

Decided by the project owner (2026-12-22):

- It is built step by step. **Step 1 replaces** what a game already has. **Step 2 adds** new people, notes and scenes.
- Characters may cross over between RE1, RE2 and RE3.

RE-Play itself still plays RE2 only (T2-6 and T2-7 are not planned). So the system is designed for three games and
built and tested on RE2. RE1 and RE3 already work as places to take characters from.

## What the player gets

```ini
format = 1
game = re2

[person kendo]
look = re1:barry

[voice both/1/3]
play = off
subtitle = Barry: Sorry. I took you for one of them.

[text 1-01/19]
say = Gun cases. Barry has already been through them.

[note memoto_leon]
title = Barry's Memo
page = To whoever reads this,
line =
line = The gun shop is still standing, and so am I.
page = Don't wait for me.
```

- `person`: everyone in the game with this name wears the look. The scripts, moves and life stay the original's.
- `voice`: a player's name or `both`, then the line's two numbers. `play = off` silences it; the scene keeps its time.
  `play = barry_01.wav` plays a recording instead. The file lies in the pack's own folder: a WAV of any rate, one side
  or two, at most two minutes. The scene waits for it as it did for the original. Some scenes go on to the next line at
  a set time and would cut a long one off, so stay near the original's length (`re-story-list --lengths` gives it).
  A recording that can't be played leaves the original.
- `text`: the room, then the message's number. At most 199 characters. A question keeps its own answers.
- `note`: the name from the list, or the item's number. `title` (at most 47 characters) is its name everywhere the game
  shows it. `page` starts a page and `line` goes on under it; an empty one leaves a gap. A page holds 12 lines and
  600 characters, and the letters shrink until it all fits. The cover stays the original's. New pages replace all of the
  old ones and can be read from the start, also in the hint files, whose own pages come with the story. With only a
  `title`, the pages stay the original's.
- A line starting with `;` or `#` is a comment.

**Using a pack.** Put its folder in `re_story`, beside `import` in the game's settings folder, then choose
**F1 > Play imported games > Your story packs > Read story packs again**. That page also turns one pack off, checks them
and writes the list of names. **Story packs**, on the page above it, turns them all off. How to write one, step by step:
**[RE_STORY_GUIDE.md](RE_STORY_GUIDE.md)**. A whole example is in
[re_story_example/barry_at_kendos](re_story_example/barry_at_kendos/pack.txt).

## Rules

1. **The disc is never changed.** A pack sits between what was read from the disc and what is shown.
2. **Anything missing or wrong falls back to the original**, with the file and line in the log.
3. **A swap changes the look, not the role.** A replaced person keeps the original's number, so scripts, life, routines
   and collision stay the same.
4. **Packs name other games' characters; they never contain their files.** If that game isn't imported, the original shows.
5. **Step 1 writes nothing to the save.** A pack can be turned off at any time.
6. **Pack order decides a conflict**: folders are read by name and the later one wins. The log names both.
7. **Shared code names no game.** Each game lists its people, rooms and notes in its own file, beside its game pack (T0-22).

## Where it connects

Four questions, each asked in one place. With no answer the original is used.

| Question | Asked where today's code reads | Notes |
|---|---|---|
| What does this message say? | `pe_re_message` (`pe_re_rules.c`); three callers, all in `pe_re_session.c` | At most 199 characters now (`PeReSession.said`). A question keeps its own answers: scripts read the answer's number |
| Which model is this person? | `load_field_meshes` (`hosts/pe1/pe_re_stage.c`), which builds `<game>:enemy/emNN` | The moves are loaded separately (`load_field_moves`) and stay the original's. They need the same number of bones |
| Which voice plays? | `script_audio` (`pe_re_music.c`), which builds `<game>:voice/<player>/<stage>/<track>` | Scripts wait for the voice to end (`Wsleep`), so a muted line must still take its time |
| What is on this note, and what is it called? | `build_document_frame` (`pe_re_menu.c`), through `PeReMenuHostInfo.note`; the name in `pe_re_item_name` (`pe_re_rules.c`), through `pe_re_item_renamer` | The host draws the page (`draw_words`, `pe_re_ui_draw.c`) |

The packs' rules and the answers are one module of the portable core (`pe_re_story.h`), which names no game and reads no
files. The host hands it the packs' text (`hosts/pe1/pe_re_story_files.c`, which also keeps the menu's page: `turned_off.txt`,
`check.txt` and the lists) and draws the subtitle (`ReHost.caption_show`).

## What is harder than it looks

- **Spoken lines have no text on the US discs.** Checked: 474 of RE2's 585 spoken lines come with a message number for
  a subtitle, and those messages are blank on the US discs. A pack gives the *voice* its subtitle instead, shown while the
  voice plays, so all 585 can have one and the scene's timing doesn't change. A message box would wait for a button.
- **Notes are pictures.** Each page is an image with the text drawn in it. A changed note has its pages drawn from
  text. RE1's pages aren't sorted into notes yet; RE2's and RE3's are.
- **Crossovers.** RE1's and RE2's people have the same 15 bones in the same order, so an RE1 person can play an RE2
  person's moves as they are. Only the height of the hips needs correcting, so the feet stay on the floor. RE3's people
  share them too: 19 of RE2's 20 people can take the look of all 24 of RE1's, 45 of RE2's and 12 of RE3's. The twentieth, the
  Mayor's daughter, is one piece that never moves. Something held is part of the hand: Kendo's shotgun goes when Kendo does.
  Seen in the running game: Wesker as the chief, Rebecca as Annette, and RE3's Carlos, Jill and Nikolai as Marvin, Ada and Ben.
  Nobody has been seen in Sherry's place yet.
- **Texture memory.** A person from another game may use more of it than the original. The swap must be refused, not
  half drawn, when a room has no space.
- **The save is nearly full.** RE-Play's section uses 2,046 of 2,048 bytes. Step 2 needs a section of its own, inside
  the 8 KB all mods share.

## Step 1: replace

**R0's list** (`pe_re_story_list`): **Write the lists of names** writes it in the game, and `re-story-list <import store> <re1|re2|re3> [--lengths]` prints it. It has every room's people, messages and voices,
the notes and the looks, written as a pack names them. The list holds the game's own text, so it stays on your computer. RE1's and
RE3's voices aren't imported, so they aren't listed.

| Slice | What | Done when |
|---|---|---|
| **R0** | A list of everything a pack can name: people by room, messages, voice lines and notes, written from the player's own disc. Check whether voiced scenes also show text | Every message and voice the RE2 routes play is in the list |
| **R1** | One pack, one room: a person from RE1 in RE2, one message, and one voice line muted with a subtitle | Seen in the game; the story routes still finish; with the pack off nothing differs |
| **R2** | Notes, drawn from text (was R3) | A changed note reads right on every page |
| **R3** | All people, messages and voices of RE2; recordings; two packs at once (was R2) | A pack that changes every message finishes all five RE2 routes. To run: `PE_TEST_RE_STORY=<pack.txt>` with `test-mod-re-route`; its trace must equal the one without |
| **R4** | For other writers: a menu to turn packs on, "Check pack", reload without restarting, a guide | Someone who hasn't seen the code makes a working pack. Not tried yet; `mod-re-story` reads every example in the guide |

R1 comes first because it holds the riskiest part, the crossover. If that person can't be made to move well, we learn
it before building the rest.

## Step 2: add

| Slice | What | Needs |
|---|---|---|
| **A1** | Conditions and memory: "if you have the key", "only once", "after you met Barry" | The save section |
| **A2** | New notes, placed in a room | A1, R2 |
| **A3** | New people standing in a room, to talk to | A1, R1 |
| **A4** | Short new scenes: walk, turn, speak, camera, wait | A3. RE-Play runs the room scripts itself, so a scene can use the commands it already has |
| **A5** | Chapters: scenes that lead to each other | A4 |

A pack can't change the main story's own flags until A5, so it can't make a save impossible to finish.

## Shared with Phone Calls

`pe_phone` already has packs of text files, conditions (`needs`), actions (`does`), "heard once" memory, translations and
an in-game checker. Its files and its picking are written for calls, so story packs start with a reader of their own and
use the same words for the same things. The conditions other mods offer are shared in A1. Joining the two is worth a
look only after that.

## Open questions

1. Decided for R1 (owner, 2026-12-22): Kendo in the gun shop (1-01) as RE1's Barry.
2. Where does it live? The main repository doesn't take new Resident Evil code, so RE-Play's branch or the planned add-on.
3. Should a pack be able to give a line in several languages from the start?
