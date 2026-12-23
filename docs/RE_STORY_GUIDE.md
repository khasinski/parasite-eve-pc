# Make your own story pack

A story pack changes who is in an imported Resident Evil game and what they say and write. You need a text editor
(Notepad is fine) and Resident Evil 2 imported from your own disc. Characters can also come from Resident Evil 1 and 3
if you have imported those. Your discs and saves are never changed, and you can turn a pack off at any time.

Everything below is in **F1 > Play imported games > Your story packs**.

## 1. Your first pack

1. Choose **Open the packs folder**. A folder called `re_story` opens. If it doesn't, it is beside the `import` folder in
   the game's settings folder.
2. Make a new folder in it, for example `my_first_pack`.
3. In that folder, make a text file called `pack.txt` with this in it:

```ini
format = 1
game = re2
name = My first pack
author = Me

; The owner of the gun shop is now Barry
[person kendo]
look = re1:barry
```

4. Save it. If your editor asks for an encoding, choose **UTF-8**.
5. In the game, choose **Check the packs**. It should say "no mistakes".
6. Start Resident Evil 2 and go into the gun shop. Barry is waiting there. If you don't have Resident Evil 1, use
   `look = re2:marvin`.

The first two lines are always the same. `name` and `author` are shown in the menu. A line starting with `;` is a note to
yourself.

## 2. Find what you want to change

Choose **Write the lists of names**. The game stops for a few seconds and writes `names_re2.txt` in `re_story`, and one
for each other Resident Evil game you imported. Open it and search for a room, a name or some words from the game. It
looks like this:

```
==== room 1-01 Kendo Gun Shop, leon
[person kendo]  ; Kendo, re2:enemy/em48, placed 2 times
[text 1-01/13]  ; (what the message says)
[voice leon/1/0]  ; script 5, ...
```

Copy the part in brackets into your pack. The people you can use for `look` are near the end, under **looks**.

These lists contain the game's own text. Keep them to yourself: don't share them or put them in your pack.

## 3. What you can change

### A person

```ini
format = 1
game = re2

[person chief_irons]
look = re1:wesker
```

Everyone with that name changes, in every room. They still move, act and fight as the original did. A gun the original
holds is often part of their body, so the new person may aim with empty hands. Some people are in
the game twice, for example `chief_irons` and `chief_irons_2`. Change both.

### A message

```ini
format = 1
game = re2

[text 1-01/13]
say = Somebody has already been through these.
```

At most 199 characters. Use plain letters only: accents and curly quotes show wrong here. If the game asks a question,
your words are asked and the answers stay the same.

### A spoken line

```ini
format = 1
game = re2

[voice both/1/0]
play = off
subtitle = Barry: Hold it!
```

`both` means whether you play as Leon or as Claire. Use `leon` or `claire` for only one of them.

- `play = off` silences the line. The scene still takes its time.
- `play = hold_it.wav` plays your own recording. Put the WAV file in your pack's folder. Stay close to the length of the
  original, as some scenes don't wait. Two minutes is the most.
- `subtitle` shows words while the line plays. With only a `subtitle`, the original voice stays.

### A note or a file

```ini
format = 1
game = re2

[note memoto_leon]
title = Barry's Memo
page = To whoever reads this,
line =
line = The gun shop is still standing, and so am I.
page = Don't wait for me.
```

`page` starts a new page and `line` goes on under it. An empty `line` leaves a gap. A page holds 12 lines and 600
characters. Your pages replace all of the old ones. With only a `title`, the old pages stay.

## 4. Try it without restarting

After saving your file, choose **Read story packs again**. New looks show at once. New words show the next time that
line comes up.

To get to a room quickly, use **Stage**, **Room** and **Go to that room** in **F1 > Play imported games > Testing**. For room 1-01, that is
stage 1 and room 1. In the list, the letters A to F in a room number are 10 to 15: room 1-0E is room 14.

## 5. When something is wrong

A mistake never breaks the game: that one change is left out and the original shows. **First mistake** gives the file and
line. **Check the packs** also writes all of them to `check.txt` in `re_story`.

| It says | What to do |
|---|---|
| there is no .txt file right in this folder | The pack is one folder too deep. Move `pack.txt` up |
| a pack's files go in a folder of their own | Make a folder in `re_story` and move the file into it |
| re2 has no person called ... | Copy the name from `names_re2.txt` |
| re1 isn't imported | Import that game first, or use someone from another one |
| ... can't look like ... | That body is built differently. Choose someone from the **looks** list |
| message ... is empty on your disc | It belongs to a spoken line. Put your words in that `[voice]` as `subtitle` |
| pack ... changes this too, and wins | Two packs change the same thing. Turn one off, or rename the folders: the later name wins |
| this file is saved as UTF-16 | Save it again and choose UTF-8 |
| there is no such file in the pack's folder | Check the recording's name, and that it is beside `pack.txt` |

## 6. Share it

Send your pack's folder as a ZIP file. Include only what you made yourself: your text and your recordings. Don't include
the lists of names, or pictures, models or sounds taken from a game. Whoever uses it needs their own discs.

A finished example is in [re_story_example/barry_at_kendos](re_story_example/barry_at_kendos/pack.txt). How the system
works inside is in [RE_STORY_PACKS.md](RE_STORY_PACKS.md).
