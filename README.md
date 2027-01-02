# Modal

Modal is a fast, keyboard-driven MIDI sequencer for Linux and Windows, inspired by Voyetra Sequencer Plus Gold. It's a GUI program drawn on a fixed character grid, like a terminal, with Vim-like modal editing. It's MIDI only: no audio tracks.

## Status

Early: it plays, opens, edits and saves songs, but it isn't yet ready for making music. Built so far:

1. **Engine and MIDI layer:** playing Standard MIDI Files with timing measured on real hardware.
2. **Recording:** with metronome, count-in and pre-roll (from the command line, for now).
3. **Grid renderer:** the window, font and grid, keys and key bindings, settings and themes, and a `:` prompt.
4. **The event list,** the first real view. Songs made of sections, opened, saved and exported in a plain-text format or as MIDI files, with undo; Vim-style motions and operators; editing events in place; an inspector; and playback from a play-from marker.
5. **The arrangement and the piano roll.** The arrangement as the home view, with its section strip; the piano roll, for writing and editing notes; one cursor shared by the views; and an editing grammar of ranges and objects, with bars taken out and put in across the tracks.
6. **The full grammar:** the leader key and its hint menus, Visual mode, the operators and objects, the command palette, `.` repeat, registers, macros, marks and labels, `f` and `F`, search, and the MIDI transforms (velocity, pitch, keys and scales, chord voicings, quantising, lengths, thinning, splitting and the pedalling tools), all of it described in [docs/grammar.md](docs/grammar.md).

![The event list, playing](docs/screenshot.png)

The ongoing milestone plan, progress checkboxes and unscheduled ideas are in [docs/schedule.md](docs/schedule.md), and completed milestones in [docs/schedule-archive.md](docs/schedule-archive.md). See [docs/design.md](docs/design.md) for behaviour and architecture, [docs/grammar.md](docs/grammar.md) for editing keys, and [docs/status.md](docs/status.md) for the current handoff and validation results.

## Building

The [user manual](docs/manual/README.md) has twelve explanatory chapters, reference
appendices and an example song, built as both a website and a PDF with `just manual` or
`cmake -P tools/build-manual.cmake`. It requires Quarto 1.11.9; the application
build does not.

Modal is C++20, built with CMake 3.25 or later, with its libraries from [vcpkg](https://vcpkg.io) in manifest mode. Set `VCPKG_ROOT` to a vcpkg clone, then use a preset: `windows-msvc` on Windows; `linux-gcc` or `linux-clang` on Linux.

```
cmake --preset windows-msvc
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release
```

Or, with [just](https://just.systems) installed (`winget install Casey.Just` on Windows, `apt install just` on Debian and Ubuntu), the [justfile](justfile)'s short commands do the same on either, Debug unless `release` is given:

```
just build            configure if need be, and build
just test             build and run the unit tests; just test debug "*meter*" runs those matching
just run debug --demo build and start Modal, with its arguments
just fmt              format the code; just fmt-check checks it, as CI does
just check            on Linux every preset, as CI builds them; on Windows the build, tests and formatting
just clang            the Clang Debug build and tests, in WSL on Windows
just samples          draw the hidden sample renders to build/samples
```

`just` alone lists them. On Linux they use GCC; `just compiler=clang build` uses Clang.

On Linux, vcpkg also needs Ninja, `pkg-config`, autotools (`autoconf autoconf-archive automake libtool`) and the X11 and Wayland development packages (`libx11-dev libxext-dev libwayland-dev libxkbcommon-dev libegl1-mesa-dev`), and MIDI needs the ALSA runtime (`libasound2t64`).

## Running

The programs are in `build/<preset>/apps/Release` (or `Debug`):

- `modal` is the GUI.
- `modal-ports`, `modal-play`, `modal-record` and `modal-loopback` list MIDI ports, play and record MIDI files, and measure timing. See [docs/tools.md](docs/tools.md).

The whole editing grammar, every key and what it takes where, is in [docs/grammar.md](docs/grammar.md); what follows is a tour.

### The arrangement

Modal opens in the arrangement: a row for each track, its bars drawn as blocks shaded by how busy they are, under a ruler of sections, labels, marks, meters, the tempo and bar numbers. The cursor is a bar of a track: `h` `l` move by bars, `j` `k` between tracks, `gg` `G` (or `0` `$`) to the first and last bar, `]s` `[s` to sections, Tab and Shift-Tab past empty bars to the next or previous bar with events on the track, `zi` `zo` `z0` zoom, and Enter opens the bar in the piano roll. `d` and `y` take bars as Vim's operators take text: `dd` (or `dib`) deletes the events starting in the cursor's bar, `3dd` in three bars, `d2l` this bar and the next, `dG` to the end, and `dj` the cursor's bar on this track and the next; `dab` takes the bar out, moving the rest of the section up a bar. `dis` deletes the events in the cursor's section on its track, and `dit` all of the track's (`d2it` this track's and the next's). An object never reaches beyond the cursor's place: what spans every track is on the section strip (`gs`), where `is` is the section's events on every track, `das` takes the section out of the song, and `die` deletes the whole song's events. `p` puts what was yanked or deleted at the start of the cursor's bar, over what's there, and `P` puts it in, moving the rest of the section later (asking first if the section must grow). The other operators take bars too: `>>` transposes this bar up a semitone, `t]s` moves the rest of the section on by a grid step, controllers too, and `qj` quantises this bar on this track and the next.

`M` mutes the cursor's track. To silence some bars and keep them, `v` over bars then `M` mutes their events on every track, and a `Ctrl-v` box mutes them on the tracks it covers; `M` again unmutes them. A bar's shade counts only what plays: a bar all muted, or on a muted track, is grey, and a bar with some of its events muted has a thin grey band just below it. See [muting part of a track](docs/manual/tracks-recording.qmd#sec-muting-events).

On every track at once: `:bar-delete` (`, b d`) deletes the cursor's bar (`:bar-delete 2` or `2, b d` two), keeping it in the register as a section, and `:bar-insert` (`, b i`, asking how many and in what meter, Enter taking one in the meter there) puts an empty bar in before it (`:bar-insert 2 3/4` two bars of 3/4). `:label-to-section` starts a section at the label at or before the cursor, named after it; on a selection, at every label in it, so `gsvie:label-to-section` does it for the whole song (`ie` being the section strip's, `gs` goes there first), as for an imported MIDI file whose labels mark its structure.

At the top of the ruler, above the tracks, is the section strip: `gs` (or `k` from the first track) goes to it, and `j` back. There `h` `l` go between sections; `x` and `Y` delete and yank a section, `d` and `y` with `h` `l` or `gg` `G` several, and `p` and `P` put them after or before; `is` takes the section's events on every track (`dis` clears it, `qis` quantises it, `>is` transposes it); `Alt-h` `Alt-l` move one; `J` joins it with the next; `+` `-` lengthen and shorten it by a bar; `i` `a` insert a new one; `c` renames it; `e` edits its name and length in the inspector; and Enter plays from it. `ge` shows the event list at the cursor, `ga` the arrangement, and Backspace goes back to the view before.

### The piano roll

`gr`, or Enter on a bar in the arrangement, opens the cursor's track in the piano roll: pages of whole bars, under a ruler of sections and labels, the play-from marker, marks and meters, the tempo, and bar numbers, with the note names down the left and the velocities in a lane below. The cursor is a time and a pitch, and the note it's on is shown in the inspector above.

| Keys | What they do |
|------|--------------|
| `h` `l`, `k` `j`, `K` `J` | A grid step later or earlier, a semitone up or down, an octave up or down |
| `Tab` `Shift-Tab`, `)` `(` | The next or previous note, at any pitch, or chord |
| `]b` `[b`, `}` `{`, `0` `$` | The next or previous bar line, the same place a bar on or back, the bar's start or last step |
| `gg` `G`, `]s` `[s`, `]l` `[l` | The song's start and end (`5G` bar 5), sections, labels (`:label fix the fill` puts one at the cursor, `:label-delete` deletes it, `, l v` moves one to the cursor, a loop or punch range between labels following it) |
| `zh` `zl`, `Ctrl-T` | A finer or coarser grid, triplets on or off (`:grid 1/16` sets it) |
| `zi` `zo` `z0`, `zz` | Fewer or more bars to a page, or back to the page size it opens at; centre the cursor |
| `i`, `, p` | Type a phrase, as `c4 d e f \| g2 g`, with chords by name in quotes, `"Dm7"2 "G7"2`: in Insert mode, each note going in and heard as it's typed, until Escape; or at a prompt, all at once (`:phrase`). In the event list too |
| `o`, `O` | Add the track's default note at the cursor; or add it and move on to its end (`8O` eight in a row) |
| `, n n`, `, n 8`, `, n v`, `, n s` | The track's default note: take this note's length and velocity, set a length (`, n 1` to `, n 3`, `.` dotted, `t` triplet, `g` the grid), the velocity, or both in the settings panel; `:len 1/8` sets the length |
| `x` `Y` | Delete or yank this note |
| `M` | Mute this note, or unmute it: it stays, in grey, but doesn't play; Visual `M` the notes selected (unmuting them where all are muted), `:mute` and `:unmute` one or the other; in the lane, the event, a pedal's whole region or a ramp. `, t m` mutes the track |
| `d` `y` with a range | The notes starting from the cursor to `]b` the next bar line, `]s` the next section, `G` the end |
| `dd` `yy`, `dib` `yib` | This bar's notes, `3dd` three bars' |
| `ic`, `is`, `it`, `as`, `ie` | With an operator, the chord the cursor's note is in (`>ic`), this section's notes on this track (`qis`), the track's (`dit`); on the section strip, `is` the section's on every track, `as` the section itself (`das` takes it out of the song) and `ie` the whole song |
| `dab` `yab` | This bar as time, controllers too: `dab` takes it out, moving the rest of the section up |
| `>` `<` with a range, `>>` | Transpose the notes up or down a semitone: `>>` this bar's, `3>ib` three semitones, `>3ib` three bars |
| `t` `T`, `q` | Move the notes later or earlier by the grid step (`tt` this bar's); quantise their starts to the grid, the pedalling going with them (`quantizepedal` can keep it or ask) |
| `^`, `~` | Set or change velocity, asking how (`80`, `+10`, `80%`); humanise, moving notes a little at random in time and velocity |
| `!` | Transform: a range, then the transform menu's key (`!ib` then `t`, transpose by semitones, asking how many); on a selection, at once. The same keys before a range, `, x` and the transform's key, are its operator (`, x t ib`), those for velocity, controllers and pedalling in menus at `v`, `c` and `P`; `:transpose -12` does the selection's, or the cursor's bar's |
| `, c t`, `, c d` | Thin controller, bend and aftertouch density (`all` or `cc1`, 16 a quarter note, changes of 2 or more; never the pedals), and remove repeated values; also `, x c t` and `, x c d`; `:thin`, `:ctl-dedupe` |
| `]g` `[g`, `, g`, `, T G` | [Ghosts](docs/manual/notes.qmd#sec-ghost-notes), other tracks' notes shown in grey behind this one's: the next or previous track's, several ticked in a list, or all hidden. Percussion shows in a band of named rows along the bottom (`ghostdrums` sets how many) |
| `Ctrl-w` or `, w`, then `s` `t` `j` `k` `w` `+` `-` `e` `c` `1` | [Panes](docs/manual/notes.qmd#sec-panes) of the piano roll, one above another at the same time: split, choose the track from a list, go below, above (or the arrows) or round (also ``Ctrl-` ``), taller (or `=`), shorter, even heights, close this one (or `0`) or the others |
| `, x f` `y` `m` | Filter (delete the notes, controllers or bends that match a panel's fields, seeing them go first; `:filter vel<20` at once), split at a note to another track (a new name making a new track), and remap a controller or note (`cc1` to `cc11`, `C1` to `D1`); `:filter`, `:split`, `:remap` |
| `, x P` | Pedalling: `r` re-pedal at chord changes (the sustain replaced), at everything struck or only where the harmony changes, `t` re-time the pedalling played to the chord changes near it, `b` each bar or beat, `c` clean up repeats and flicker, `x` clear a pedal, `o` offset (20 ms), `k` bake the sustain into longer notes; the lift and press around a change from `pedallift` (10 ms) and `pedaldown` (60 ms) |
| `, x v` then `l` `L` `M` `r` | Velocity: lift towards 127 or lower towards the floor by a percentage (25% at Enter), limit (`M`) between two values (`20-110`), or ramp from one value to another by time (`60-100`) or by percentages of the notes' own (`80%-120%`); `:vel-lift`, `:vel-lower`, `:vel-limit`, `:vel-ramp`. Relative changes ease off near the limits (`velclip`) |
| `, x q` | Quantise, asking in turn for the grid (the track's at Enter), how far onto it (100%), the swing (50% straight, 25% to 75%) and what to move (`starts`, `ends`, `both` or `lengths`), Enter throughout doing what `q` does; `:quantize 1/8 swing=60` asks only for the rest |
| `, x s` `n` | Stretch time about the range's first event by a ratio (`2` half time, `1/2` double time, `150%`); note lengths: `legato` (each note or chord held until the next, but for the last), a length (`1/8`) or a percentage (`80%`); both take chord objects, and a stretch in the piano roll the pedalling with the notes; `:stretch`, `:length`, `:legato` |
| `, x p` | [Polyrhythm](docs/manual/performance.qmd#sec-polyrhythms): fill a range, empty or not, with evenly spaced notes at the cursor's pitch, as 5 against 4 (`, x p i b`) or 7 over two bars (`, x p 2 i b`); a panel sets how many, over the range, each bar or each beat, and their length, `full` up to the next; `:polyrhythm 5 over=each bar length=1/16` |
| `, x v` then `c` `e` `p` | Velocity over time: compress towards, or expand away from, the average of the notes around (50%), or scale the phrase dynamics (130% bigger swells, 70% flatter); each asks for its settings in turn, Enter taking the default shown and Tab listing choices: how much, the window (`1bar`, `2bars`, `1/2`), and for compress and expand the centre (`local`, `average` or a velocity) and which notes (`all`, `>90`, `<30`); `:vel-compress 60% window=2bars` asks only for the rest; `:vel-expand`, `:vel-phrase` |
| `, x T` `i` `I` `x` | Pitch: transpose in a key by degrees, invert about a note (the first, at Enter), chromatically or in a key, and retrograde; a key is asked for each time (`D dorian`, `Eb`, `F#m`), the one the notes fit best offered at Enter and Tab listing the next best, Up for those before, Tab completing tonics and scales; `scale NAME 1 b2 3...` in your modalrc adds one; `:transpose-key +2 key=D dorian`. `/outside D dorian` finds the notes not in a key, `/inside` those in it |
| `, x M` | Change mode: the notes and chord objects into another scale on the same tonic by degree, C major to C minor or dorian; `minor` offered from major, Tab listing the scales; asks whether the song's key follows; `:mode dorian key=C major harmony=yes` |
| `, x v` then `a` `b` `C` `E` | Chords: accent the top note (10), balance by pitch from bottom to top (`70-95`, or `95-70` for the bass), compress or expand within each chord (50%); `:chord-accent`, `:chord-balance`, `:chord-compress`, `:chord-expand` |
| `, x C` | Chord voicing, each chord's notes moved by octaves: `k` `j` invert up and down, `2` `3` drop-2 and drop-3, `c` close, `o` spread (open), `n` each chord nearest the one before; `s` the settings panel, Inversion, Shape and Leading heard as they're stepped; `:voice-invert 2`, `:voice-drop 3`, `:voice-nearest`, `:voice 1 shape=drop-2` |
| `, t v` | The track's voice-leading range (`:voice-leading-range G3 G5`, or `none`): the lowest and highest notes that led chord objects, and chords voiced with `, x C n`, keep between |
| `, h k` `t` `d` | The song's keys, shown in a strip of the ruler: set one, transpose it, delete its change; notes are named by them, and transposing every pitched track asks whether the key moves too |
| `, s k` | Find a section's key from its notes and set it: at once where it's clear, asking with the likely keys first where it isn't, and saying where the key seems to change; in Visual mode, for each section selected |
| `, T c` | The chord-name lane: a row in the ruler naming the chords the cursor's track plays |
| `, h c` `b` `f` `s` | Chord objects, chords kept as a symbol (`Am7`, `G/B`, `G7alt`, or a name of your own from `chordname` in `modalrc`) and a voicing: make one, bake them into notes, find them in notes played, or try other chords in the place of one, heard in the song |
| `p`, `P` | Put what was yanked over what's there (`put-merge`), or put it in, moving the rest of the section later (`put-insert`); bars go to the start of the cursor's bar; in Visual mode, in place of the selection (`put-replace`); `Alt-p` and `Alt-P`, in the piano roll, put the same at the cursor's pitch too, the notes keeping their intervals to the pitch the cursor was on when they were taken; `:put-ending`, with no key, puts it so it ends at the cursor, or at its bar line for bars, as for a sweep ending on a downbeat. The status line says what was put and where |
| `Alt-h` `Alt-l`, `Alt-k` `Alt-j` | Move the note a grid step, or a semitone (`Alt-K` `Alt-J` an octave, `Alt-{` `Alt-}` a bar) |
| `Alt-H` `Alt-L`, `=` `-`, `+` `_` | Nudge it by 5 ms (`set nudge`); lengthen or shorten it to the grid, or by a nudge |
| `Ctrl-A` `Ctrl-X` | Step its velocity, with counts |
| `e` | Edit its fields in the inspector: Tab and Shift-Tab go between them, Up and Down step one, Enter sets it and Escape leaves it |
| Ctrl-PageDown / Ctrl-PageUp | The next or previous track |

### The Tracks view

`gt` or `, v t` opens the track-settings table; `3gt` chooses track 3. Columns are number, name, mute, solo, arm, thru, chase, percussion and quantise buttons, input and output ports, channel, bank MSB and LSB, program, drum map, transpose, velocity offset, time offset and the quantise settings. Numeric values align on the right. A track can ask for a bank and program when playback starts. Use `j/k` for rows, `h/l` for columns and Enter to edit in the cell; the output port is chosen from a list of the ports there are. `, t o` or Alt-Up and Alt-Down reorder tracks, here or in the arrangement. The `Q` button, or `, t q`, quantises a track as it plays, with its settings in the inspector, and `, T q` bypasses it to compare. The buttons have no headings: each shows its letter (`M`, `S`, `A`, `T`, `C`, `D`, `Q`), grey when off and filled with its colour when on, and Enter toggles them, while the inspector says what the column under the cursor is. `, r a` arms a track to record and `, r t` switches whether MIDI input is sent through to it while armed; the `inputs` setting chooses which MIDI inputs Modal listens to, every one by default; `S` solos the current track from any view, and `M` mutes it here and in the arrangement; `, t m` mutes it from any view, as `M` in the piano roll and event list mutes a note or event. Chase starts notes already held when playback begins partway through them; it belongs to each track. The `D` button, or `, t u`, marks a track as percussion (drums), which chords, keys and transposing several tracks then leave out; a first drum map does so, as does importing a MIDI track on channel 10 (`importch10asdrums`).

`, t k` (kit), or Enter on Drum map in Tracks, chooses General MIDI or a custom map and reviews differences from reusable files. Names appear in the piano roll and inspector; each song retains its own copy. See [the drum-map explanation](docs/manual/tracks-recording.qmd#sec-drum-maps) for load/save commands and file management.

`Vy` copies a complete track with its settings and section content; `Vjy` copies two. Normal `p/P` insert new tracks after/before, and Visual `p/P` replace selected rows. Copies retain their routing and mute/solo settings. Enter and numeric steps also edit selected rows together, as one undo step. Whole-track deletion requires `Vd`.

Offsets accept milliseconds (`-40ms`), ticks (`+120t`) and musical composites (`+1/16-22t`). Musical offsets stay as typed. The note inspector groups pitch and velocities on the left, and has a row each for Start, Length and Ends across their coarse, fine and exact values. `e` edits those fields; `:set timingunit=grid` follows the editing grid, or a fraction such as `1/16` fixes the display unit.

`, t g` merges the current track, or the tracks selected with `V`, into another chosen from a numbered list, as a part split out and reworked goes back: what it plays goes in, ramps as ramps, notes meeting one of their pitch as `p` puts them, as one undo step, the source left as it was. Where transpose, velocity or time offset, or playback quantise differ, it asks whether to disregard the source's track settings or process them first, so the notes are heard as they were; where both have different drum maps it says so. See [merging tracks](docs/manual/tracks-recording.qmd#sec-merging-tracks).

Whole-track paste initially requires the same PPQN and section names/order/lengths. Freeze (`, t f`) commits all or one playback transform to the track's events and chord objects, resets the chosen settings and undoes as one edit. Its list offers All, Transpose, Velocity, Quantise and Time offset; playback must be stopped. Time offset alone requires quantise off, so freeze quantise first or choose All. See [the grammar](docs/grammar.md) for the detailed keys and limits.

### The event list

`modal FILE` opens a song (`.modal`) or imports a MIDI file (`.mid`), and the event list shows it one track at a time; plain `modal` starts a new song, and `modal --demo` opens a made-up demo song. `:w` saves, `:e FILE` opens, `:export FILE.mid` exports a MIDI file and `:q` quits, as in Vim; closing the window with changes not saved asks whether to save them. Each event is a row, with its fields in columns. The conductor's section starts, meters, tempos and labels are shown dimmed among a track's events, to find the way by; they're edited in the conductor's own list, track 0.

| Keys | What they do |
|------|--------------|
| `j` `k`, `h` `l`, arrow keys | Move between events and fields, with counts such as `12j` |
| `0` `$`, Home End | First and last field |
| `gg` `G` | First event and the end; with a count, that bar |
| `}` `{`, `]b` `[b` | The event at or after the same place a bar on or back, or a bar line |
| `)` `(` | The next or previous chord: events within 30 ms of each other (`set chordwindow`) |
| `]s` `[s`, `]l` `[l` | The next or previous section's start, or label |
| `/`, `n` `N`, `*` `#` | Search the track: `/C1 vel<60`, `/>A3`, `/A3-A5 vel=60-90`, `/cc64>63`, `/len<1/16`, terms all matching, then Enter; `n` and `N` the next match and the one before, round past the ends, `match 3/24` in the status line; `*` and `#` search for the pitch under the cursor; `/` and Enter alone, or `:noh`, clears the search |
| `gn` | After an operator, the search's match at the cursor or the next (`^gn` then `+15`), the cursor then going on to the next, which `.` changes and `n` skips, the status line saying so; alone, selects the match |
| `, S` | Select: `b` the bar, `s` the section, `t` the track, `v` what's shown; with a capital (`, S B`, `S`, `T`, `V`) only the search's matches in it, which operators then take (`, S T` then `^` to change the velocities of every match on the track); in Visual mode `, S m` keeps only the matches in what's selected; `, S c` clears the search |
| `, s` | Sections, from any view, on the cursor's section: `r` rename, `i` and `a` insert one before or after, `j` join with the next, `s` start one at the cursor's bar line, `l` one at the label before |
| `, b` | Bars on every track: `d` delete, `i` insert, asking how many and in what meter (with counts) |
| `f` `F` and a note name, `;` `Alt-;` | The next or previous note of that pitch class, any octave (`fE`, `fF#`, `fbb`); `;` finds it again the same way and `Alt-;` the other way; after an operator, the range through it (`dfE`, `d;`), done again to the sharp or flat if `#` or `b` follows, and Escape then undoes it |
| `d` `y` with a motion, `dd` `yy` | Delete or yank events: `dj` this event and the next, `d]b` up to the next bar line, `dd` (or `dib`) this bar's |
| `ic`, `is`, `it` | With an operator, the chord this note is in, this section's events, the track's |
| `>` `<`, `t` `T`, `q`, `^`, `~` | Transpose, move by the grid step, quantise, change velocity and humanise the events a motion takes, as in the piano roll (`>j` this event and the next) |
| `x` `Y`, `p` | Delete or yank this event; put what was yanked or deleted at the cursor's time, or bars at the start of the cursor's bar |
| `M` | In the event list, mute this event or unmute it, any kind of event (a ramp's point muting the ramp), its row dimmed and marked `M`; Visual `M` the events selected |
| Enter | Edit the field under the cursor: type a value, or a change such as `+10` or `+1/16` |
| `e`, Tab Shift-Tab, Up Down | `e` edits the inspector, including coarse/fine note timing; Enter edits the current cell. In either editor, Tab and Shift-Tab set the field and go on, and Up and Down step it |
| `+` `-`, `Ctrl-A` `Ctrl-X` | Step the field up or down, with counts |
| `o` | Add a note at the cursor's time, typing its pitch |
| `u` `Ctrl-R` | Undo and redo, going back to where the change was made |
| `"a` with `y` `d` `p` | Yank, delete or put with register a; `"A` adds to a, end to end; `:registers` says what they hold |
| `Qa` … `Q`, `@a` | Record the keys typed into macro a until `Q` (`QA` adds to it), and play it; `@@` plays the last again, `3@a` three times, as one undo step; a command failing stops it; `:macros` lists them |
| `ma`, `'a`, `''` | Mark the cursor's place as a, saved with the song; go to it, or after an operator take the range to it (`>'a`); go back to before the last jump |
| `.` | Repeat the last change, with its range or object (`>>` then `.` on another bar); a count replaces its own |
| `v`, then a motion or object | Select: in the arrangement bars on every track, in the piano roll time at every pitch, in the event list rows, on the strip sections; an object selects exactly what an operator takes with it (`vis` this track's section, as `dis` takes it; `vin` the note), so selecting first shows what an operator will do; then `d` deletes what's selected, `D` takes its time out, closing up within each section (refused in the event list and for piano-roll selections restricted to some pitches; `:bar-delete` takes the bars out of the whole song), `y` yanks, `p` puts over it and the other operators change it. `o` the other end, `gv` the last selection again, Escape ends it |
| `V`, `Ctrl-v`, `ie`, `:` | Select whole rows: tracks in the arrangement, pitch rows across the whole track in the piano roll (the status line says so), an object setting the time (`Vjis`); or a box, tracks by bars or pitches by grid steps; on the section strip, `ie` is the whole song (`vie`, `die`); `:` on a selection runs a command over it (`gsvie:label-to-section`) |
| Enter on a selection | In the arrangement, open its bars in the piano roll as the page, turning on by as many |
| `\|` | Cut the notes crossing the edges, so operators take only the parts inside: on a selection, or before an operator for it alone (`\|d]b`) |
| Ctrl-PageDown / Ctrl-PageUp, `gc` | Next and previous track, the conductor as track 0; `gc` shows the conductor's list from any view |
| Ctrl with `j` `k` or the arrows | Move, scrolling so the cursor stays in place on screen |
| `Ctrl-D` `Ctrl-U`, `Ctrl-F` `Ctrl-B` | Scroll half a page, or a page |
| `Ctrl-Shift-h` `Ctrl-Shift-l` (or the arrows) | In the arrangement and the piano roll, a page earlier or later, the cursor staying in place on screen |
| `zz` | Centre the cursor |
| `Ctrl-p`, `, :` | The command palette: type part of a command's name, what it does or its keys, Enter runs it, Tab puts it on the `:` prompt; `@` first searches sections, `#` tracks (the conductor first), `'` labels, `?` settings |
| `Ctrl-v` `Ctrl-c` in a line or field | Paste the clipboard's text, line breaks as spaces; copy the whole line |
| `Ctrl-+` `Ctrl--` `Ctrl-0` | Text bigger, smaller, or back to its configured size |
| Space, Shift-Space | Play from the play-from marker (the ▶ in the margin), or stop where it is, the cursor landing there; Shift-Space stops and goes back to where the cursor was |
| `m Space`, `Ctrl-Space` | Put the play-from marker at the cursor; or put it there and play |
| `, T Space` | Rewind on or off: whether the play-from marker stays put when playback stops, so Space plays the same again, or moves to where it stopped, so Space carries on |
| `Ctrl-.` | Panic: stop, and All Notes Off and Reset All Controllers on every channel |
| `R` | Record onto the armed tracks (`A` arms one) from the play-from marker, after a count-in; Space stops. `, r m` switches between replace and overdub |
| `, a r`, `, a R` | Make a tempo ramp, an accelerando or ritardando, over the selection, the bar or the strip's section, or change the one there, in the settings panel, Space playing the song with it; bake it into ordinary tempo changes |
| `, a s` | Scale the tempo (`95%`) or shift it by BPM (`+4`) over the selection, the bar or the strip's section, its ramps staying ramps; `:tempo-scale` |
| `, a t`, `, a d` | Thin crowded tempo changes over the same time (at most 4 a quarter note, changes of 1 BPM or more), and remove repeated ones; `:tempo-thin per=4 step=1`, `:tempo-dedupe` |
| `, a l` | The tempo strip, the ruler's graph of the tempo: hidden, small or large, the arrangement's and the piano roll's apart; a ramp is in the accent colour until it's baked |
| `, m s`, `:metronome` | The Metronome settings, over the view: the click's port, channel, notes, velocities and length, with a Test button for each click, and what comes before playback and recording in bars or beats, Space playing the song with them until kept; fields marked `▾` open a list with Enter; `, m m` and `, m c` cycle the metronome and count-in |
| `ga`, `ge`, Backspace | The arrangement, the event list, and back to the view before |
| `,` | The leader key, for commands used now and then: after any keys that start longer ones, or an operator, a pause shows a menu of what can follow |
| `, ?` | List the keys that do something here, in groups |
| `:` | The command prompt: `:set theme=light`, `:set fontsize?`, `:port loopMIDI`, `:write-config modalrc`, `:q`; Tab completes commands and their arguments |

Tracks play to their own output port, or if they're set to Default (as an imported MIDI file's are) to the default output, and listen to the default input, all inputs or one of their own. Ports are chosen in the Ports view (`, v m`): each one Modal finds starts disabled, so enable the inputs and outputs you use, give them short aliases, and mark the default input and output. `:section-split NAME` starts a new section at the cursor's bar line, and `:section-rename NAME` renames the cursor's section; without a name, each asks for one. `:port NAME` sets the current track's port, by its alias or name, or any part of it that matches only one enabled port; `:port` alone says which it plays to and lists the ports. On Linux, Modal also makes a port of its own, `Modal`, for a plugin host or another program to connect to (`set ownports=4` for `Modal 1` to `Modal 4`); on Windows, a virtual cable such as loopMIDI does the same job. While playing, the list scrolls to keep the row playing a third of the way down.

## Configuring

Settings, key bindings and colours live in a Vim-style `modalrc` file. `:write-config modalrc` writes one with everything in it to start from. See [docs/configuration.md](docs/configuration.md).

## Contributing

Contributions are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md), and open an issue first for anything substantial.

## Licence

Modal is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. See [LICENSE](LICENSE).

Modal is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

The libraries it's built with, and its built-in JetBrains Mono font, are under their own licences, all compatible with the GPL: see [licenses/](licenses/README.md).
