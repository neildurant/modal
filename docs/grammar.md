# The editing grammar

This is how editing in Modal works now: every key, what it takes and where. The reasons behind it, and how it got this way, are in [design.md](design.md) and [decisions.md](decisions.md).

Editing follows Vim's model: an operator, then what it acts on, a range or an object, with counts. `d]b` deletes to the next bar line, `>ib` transposes this bar up a semitone, `3qq` quantises three bars. `.` repeats the last change.

Every key here is a binding in the built-in `modalrc` and can be changed (see [configuration.md](configuration.md)). Two things teach the keys as you go. After any key that starts longer ones (`g`, `z`, `]`, the leader `,`, or an operator), a pause shows the **hint menu** of what can follow. `, ?` lists **every key that does something where the cursor is**, in groups.

## Where the cursor is

The cursor is one place in the song, a track, a time and in the piano roll a pitch, shown by each view in its own way. What a key does depends on where it is:

- **The arrangement's tracks:** bars on tracks. `ga` shows the arrangement.
- **The section strip,** above the arrangement's tracks: the song's sections. `gs` goes to it (or `k` from the first track), `j` back.
- **The piano roll:** one track's notes, by time and pitch. `gr`, or Enter on a bar in the arrangement.
- **The event list:** one track's events as rows. `ge`; `gc` shows the conductor's list (tempo and meter changes), as track 0.
- **The Tracks view:** track settings in columns. `gt` or `, v t` opens it; `3gt` chooses track 3.
- **The Ports view:** this machine's MIDI ports. `gm` or `, v m` opens it.

`Backspace` goes back to the view before. Ctrl-PageDown and Ctrl-PageUp go to the next and previous track, with counts moving that many tracks. The event list includes the conductor as track 0; the piano roll wraps among note tracks; the Tracks table stops at its first/last row.

Some keys mean different commands in different places: `J` joins sections on the strip and goes down an octave in the piano roll. A key that does nothing where the cursor is says where it does something.

## Modes

- **Normal:** moving and operating. The default.
- **Visual:** selecting before acting (`v`, `V`, `Ctrl-v`).
- **Operator-pending:** after an operator, waiting for what it takes.
- **The command line:** `:` for named commands (`:quantize 1/16 swing=55`), and the questions commands ask.
- **Insert:** step entry, to come with milestone 8.

## Moving

### The cursor and time

| Keys | Moves |
| --- | --- |
| `h` `l` (or arrows) | A grid step in the piano roll (off a note at the cursor's pitch in one), a bar in the arrangement, a field in the event list, a section on the strip |
| `j` `k` | A pitch step in the piano roll, a track in the arrangement, a row in the event list |
| `0` `$` | The first and last positions listed for each view below |
| `gg` `G` | The start and end of the song (the first and last sections on the strip); `12G` bar 12, or section 12 on the strip |
| `{` `}` | The same place a bar back or on (`4}`) |
| `[b` `]b` | The bar line before, the next bar line |
| `(` `)` | The chord before, the next chord (events starting within `chordwindow` of each other) |
| `[s` `]s` | A section's start before, the next |
| `[l` `]l` | The label before, the next |
| `Tab` `Shift-Tab` | The next note's start at any pitch, and the one before (piano roll); past empty bars to the next bar with events, and the one before (arrangement) |

The ends that `0` and `$` go to depend on the view:

| Where | `0` | `$` |
| --- | --- | --- |
| Arrangement, on a track | The song's first bar | The song's last bar |
| Section strip | The first section | The last section |
| Piano roll | The current bar's start | The current bar's last grid step |
| Event list | The first field in the row | The last field in the row |
| Tracks view | The first track column | The last track column |

On an arrangement track, `d$` takes the events from the cursor's bar through the song's last bar on that track. `dib` takes just the current bar's contents. In the event list, `0` and `$` move between fields and aren't ranges after an operator.

Counts set a motion's distance, as `3l` or `2]b`; with `gg` and `G` they choose a bar, or a section on the strip. In the event list, the time motions go to the event at or after where they land. A bar motion into a shorter bar remembers where it wanted to be, as Vim does with columns.

### Pitch (piano roll)

`k` and `j` move a semitone, `K` and `J` an octave.

`gp` asks for a pitch and moves to its row without changing time. Tab completes drum names and note spellings. `:select pitch PITCH` moves there and selects the row as `V` would. Both take a pitch such as `C2`, a MIDI number such as `36`, or a name from the current track's drum map. The palette's `~` prefix lists those names with their pitches and MIDI numbers.

`za` toggles pitch folding. `zF` or `:fold` chooses Occupied, Named or Both, across the whole track or current section. When folded, `j` and `k` move through the displayed rows and `V` edits only those pitches. A direct jump such as `gp` temporarily brings its destination into view.

`zP` or `:pitch-always-show` toggles the current pitch's Always show mark on a track with a drum map. A dot identifies the row. The mark travels with the map and keeps the pitch in every fold even when it has no notes.

### Finding and searching

| Keys | Does |
| --- | --- |
| `f` `F` and a note name | The next or previous note of that pitch class, any octave: `fE`, `fF#`, `fbb` (B flat); the letter in either case |
| `;` / `Alt-;` | The last find again, the way it went / the other way |
| `/` | Search the track: `/C1`, `/C`, `/>A3`, `/A3-A5`, `/vel<60`, `/len<1/32`, `/cc64>63`, `/bend`, terms together (`/C1 vel<60`); `/outside D dorian` and `/inside D dorian` |
| `/36` or `/snare` | Search for one exact MIDI pitch by number or by a name from the current track's drum map |
| `n` `N` | The next and previous match, round past the ends, keeping the search's way |
| `*` `#` | Search forwards and back for the exact pitch under the cursor |
| `/` Enter, `:noh`, `, S c` | Clear the matches |

A find or search counts (`3fE`, `3n`). After an operator, `f` takes the range through the note it finds, `F` from it, and `n` up to the match. A `#` or `b` straight after a find's letter makes it a sharp or flat; after an operator it does the operator again to the sharp or flat, as one change, and Escape then undoes it.

If several drum pitches match, choose by name, MIDI number and the number of notes in the current track. The most-used pitch is offered first.

### Marks

`ma` marks the cursor's place with a letter, saved with the song; `'a` (or `` `a ``) goes there, and after an operator is the range to it (`d'a`). `''` goes back to before the last jump. `:marks` lists them, `:mark-delete a` deletes one. The leader group `, l`, labels and marks, has `, l l` a label at the cursor (asking its name, or renaming the one there, `:label`), `, l d` delete it, or in Visual mode every label selected (`:label-delete`), `, l s` start a section at it (as `, s l`), `, l m` list the marks and `, l x` delete marks, asking which letters.

`Ctrl-o` goes back through the jump list, to where each jump came from, across views and songs, and `Ctrl-i` forward again; a count goes that many places. Jumps are those `''` goes back from, changing view (including Backspace) and switching songs; a closed song's places are dropped. After going back, a new jump drops the places stepped back over. `:jumps` lists the places, oldest first, the one last gone to marked `>`.

### Views and scrolling

`zi` `zo` `z0` zoom in, out and back; `zf` follows the playhead again after moving away from it while playing. `Ctrl` with `h` `j` `k` `l` or the arrows moves the cursor and scrolls with it; `Ctrl-Shift-h` / `l` a page; `Ctrl-d` `Ctrl-u` half a page; `Ctrl-f` `Ctrl-b` a page; `zz` centres the cursor.

## Operators

| Key | Does |
| --- | --- |
| `d` `y` | Delete, yank |
| `>` `<` | Transpose up and down a semitone |
| `t` `T` | Shift later and earlier by a grid step |
| `q` | Quantise notes' starts to the grid; with pedalling there, as `quantizepedal` says (by default the pedalling goes with its notes) |
| `^` | Velocity: asks for a value (`80`), a change (`+10`) or a percentage (`80%`) |
| `~` | Humanise: a little at random in time (`humanizetime`) and velocity (`humanizevel`) |
| `!` | Transform: then a transform's key (see Transforms) |

- **Doubled, an operator takes this track's events in the cursor's bar:** `dd`, `yy`, `>>`, `qq`; `3dd` three bars.
- **Counts.** A count before an operator with a "how far" of its own is how far (`3>ib` up three semitones, `2t]b` two grid steps); one after it is the range's (`>3ib` three bars). For `d`, `y`, `q`, `^`, `~` and `!`, counts before and after multiply.
- **What each takes.** Transposing, velocity, quantising and humanising change notes only. Shifting moves every event in the range, so pedalling and controllers stay with their notes; in the piano roll, which shows only notes, it moves the notes.
- **Refused whole.** A change that would put a note out of range, an event before the song's start, or a note onto another of its pitch is refused, naming the note, rather than made in part.
- **While an operator waits,** the message row says what it will do ("Transpose up 3 semitones · then a range or object"), and the hint menu lists the objects and the motions apart, each with what it would take here.
- **`x` and `Y`** delete and yank the note or event under the cursor.

## Ranges

After an operator, a motion that lands on a boundary it names is a range, from the cursor up to that boundary: `d]b` the rest of the bar, `d[b` from the bar line before, `d]s`, `d]l`, `dG` to the end, `dgg` from the start, `dj` this event and the next, `d'a` to a mark, `dfE` through the next E, `dn` up to the next match. `{` and `}` are ranges too, as are `0` and `$` where they move in time; in the event list those two only move between fields. `Tab`, `(` and `)` only move, and say so.

## Objects

An object is a whole thing at the cursor, named by its letter: `i` is its contents, `a` the thing itself.

| Object | On a track (arrangement, piano roll, event list) | On the section strip |
| --- | --- | --- |
| `d` (doubled) | This track's events in the bar | — |
| `ib` | This bar's events | — |
| `ab` | This bar as time: `dab` takes it out, closing up to the section's end (not in the event list) | — |
| `in` | The note or event under the cursor | — |
| `ic` | Its chord (piano roll, event list) | — |
| `is` | This section's events on this track | This section's events on every track |
| `as` | — | This section itself: `das` takes it out of the song |
| `it` | This track's events (`2it` two tracks in the arrangement) | — |
| `ie` | — | The whole song, every track |
| `gn` | The match at the cursor, or the next | — |

An object never reaches beyond the cursor's place: on a track, that track; on the strip, every track. One not offered where the cursor is says where it is. A count takes more (`d2is`, `>3ic`). To the operators that change events in place, `ab` is `ib` and `as` is `is`.

With `gn`, an operator changes the next match and moves on to the one after; `.` changes it too and `n` skips it.

## Visual mode

| Key | Selects |
| --- | --- |
| `v` | From here as the cursor moves: bars on every track (arrangement), grid steps at every pitch (piano roll), events (event list), sections (strip) |
| `V` | Whole rows: complete tracks with settings (Tracks view), track contents at every time (arrangement), pitch rows across the whole track (piano roll); in the event list and on the strip, as `v` |
| `Ctrl-v` | A box: tracks by bars (arrangement), pitches by grid steps (piano roll) |

- Its own key again, or Escape, ends it; another of them changes to it. `o` goes to the other end; `gv` selects the last selection again.
- **An object selects exactly what an operator would take with it,** so `v` then an object then an operator does what the operator does with the object: `visd` is `dis`, `v2itd` is `d2it`. Moving the cursor, or `V`, `v` or `Ctrl-v`, lets go of the object; another object replaces it. After `V` or `Ctrl-v`, which chose the rows, an object sets only their time (`Vjis`).
- **Operators act at once** on the selection: `d` and `x` delete what's selected (`d` alone for complete tracks in the Tracks view), `y` and `Y` yank it, the others change it, a count before them saying how far.
- **`D` takes the selection's time out,** closing up within each section. The event list refuses it, as does a piano-roll selection restricted to some pitches; use `v` in the piano roll to select time at every pitch.
- **`p` and `P` put** the register in place of the selection, as one change.
- **`|` cuts notes crossing the edges** for the selection, so operators take only the parts inside; before an operator in Normal mode, for that one (`|d]b`).
- **`:` on a selection** runs a command that takes a range over it (`gsvie:label-to-section` for the whole song).
- **Selecting from the leader,** `, S`: `b` the bar, `s` the section, `t` the track, `v` what's shown; with a capital (`, S B`, `S`, `T`, `V`) only the search's matches in it, which operators then take; `, S m` in Visual mode keeps only the matches in what's selected; `gn` selects the match at the cursor or the next.
- **Grow and shrink:** `]v` starts or grows a selection through note or event, chord, beat, bar, section and track, skipping any step that cannot enlarge the selection. The arrangement starts at bar on the current track. The section strip grows from the section's events to the whole song. `[v` restores the previous selection and cursor.

## Putting and registers

| Key | On arrangement tracks and in the piano roll | On the strip | In Visual mode |
| --- | --- | --- | --- |
| `p` | Over what's there (`put-merge`) | Sections after this one | In place of the selection |
| `P` | In, moving the rest of the section later (`put-insert`), asking to lengthen it if it must | Sections before this one | In place of the selection |
| `Alt-p` `Alt-P` | As `p` and `P`, at the cursor's pitch too (piano roll only) | — | — |

- What was taken as bars (`dd`, `ib`, `ab`, the arrangement's bars) goes to the start of the cursor's bar; anything else to the cursor.
- Whole bars (`yy` and `dd`, `ab`, `as`, `it`, `ie`, the arrangement's bars) bring their bars: where the tracks they land on have other bars there, those tracks take the copy's meter as their own over it, said in the message (`…, keeping its 7/8`). `ib` and `is` take events, which land in the bars where they're put. In another song, sections give their content to the tracks of the same names, adding any without a match, and whole tracks are laid along time, a section being added for anything past the end. See [design.md](design.md#copying-between-songs). The event list has `p` but not `P`.
- **At the cursor's pitch,** the notes keep their intervals to the pitch the cursor was on when they were taken (in Visual mode, the pitch the selection was started on; taken outside the piano roll, their lowest), so a riff or chord shape moves to another pitch.
- **`:put-ending`** (no key) puts the register over what's there so it ends at the cursor, or at its bar line for bars: a sweep ending on a downbeat.
- After a put the message row says what, how and where ("Put 4 events in Bass at bar 3, over what's there").
- **Registers:** `"a` before a yank, delete or put uses register a; `"A` adds to it. Every yank and delete also goes into the paste history, `"1` the newest to `"9`, for the session: `"3p` puts the third newest; they can't be named for a yank or delete. Straight after a put, `[p` puts the copy before it in the history in its place, and `]p` the copy after, a count going further; the put and its swaps are one undo step. `"0` holds the last yank, which deletes leave alone (`"0p`); `"_` is the black hole, `"_dd` deleting without touching the unnamed register, the history or `"0`. `"+` (or `"*`) is the system clipboard: `"+yy` copies there as well as to the unnamed register, as Modal's song text, and `"+p` puts a copy from Modal, in this song, another or another Modal. `:registers` lists them.

## Whole tracks and their settings

**Drum maps:** Enter on Drum map in Tracks, `, t k` (kit) or `:drum-map` opens a chooser for this track: None, General MIDI, reusable `.drum-map` files and its embedded copy. Type to narrow, Up/Down choose, Enter takes and Escape leaves. The piano roll uses 20 cells for drum names and the inspector shows the full name beside the pitch and MIDI number; unnamed rows keep pitch labels. Choosing a map undoes once. `:drum-map-load FILE` and `:drum-map-save FILE` take relative paths in `drum-maps/` beside `modalrc`, adding `.drum-map` to a filename without an extension; no FILE opens the file picker. The chooser flags differences from saved maps of the same internal name and reviews their Song/Saved pitch names, PageUp/Down scrolling. Keep leaves both, Use replaces this track's map as one undo step, Replace writes over the reviewed file, and Save as another asks for a new name and filename, renaming this track's copy only after saving. Duplicate saved names require choosing a file. `:drum-map-save! FILE` reviews a differing existing file before replacement; a same-name load reviews differences too. File writes are outside song undo.

`:e FILE` opens a song or switches to its open copy. `:new` adds an untitled song. `:song-select` lists open songs by name and location, with unsaved edits marked. Type to narrow, use Up/Down to choose, Enter to switch, and Escape to cancel. `:song-close[!]` closes the current song, with `!` to discard unsaved edits. `:q` (or `:qa`) checks every open song and `:wq` saves the active song before checking the rest. `:wa` (`:write-all`) saves every song with unsaved edits, those with files at once and then each new one in turn, shown and asked for a file in the picker; `:wqa` (or `:xa`) does the same and then quits. `:song-open-copy FILE` opens a copy of a song file as a new song without a file. `:song-save-as` (alias `:saveas`) saves to another file, opening the picker with the current name suggested when no FILE is given; the song then belongs to the new file. `]f` and `[f` (or Ctrl-Tab and Ctrl-Shift-Tab, `:song-next` and `:song-previous`) switch to the next and previous open song in the chooser's order, going round at either end; a count steps that many songs, and the message row names the song reached and its place. Returning to a song brings back the view it was left in, each view's place, its Backspace history, `''`, `gv` and its play-from marker. `Ctrl-g` (`:file`, as Vim's) says the song's title, its file with `~` for the home folder, whether it's modified and its length in bars and time, the status line showing only `+`.

**File picker:** `:e`, `:w` and `:wq` when a filename is needed, and the drum-map file commands and `:write-config` without a filename. Up/Down select, Enter opens the selected file or enters a directory, and `../` goes up. Type to narrow or enter a path, with Tab to complete and cycle names. Alt-Down opens Places, and Escape backs out. For a save, Enter with no input accepts the suggested filename. `y` confirms overwriting, while `n` or Escape resumes the picker.

In the Tracks view, `j` / `k` select rows and `h` / `l` select columns. `0` / `$` go to the first/last column; `gg` / `G` go to the first/last track, or track N with a count. Page keys scroll through rows. Space keeps its transport meaning.

- The hint menu gives a toggle's name and what it's set to now, such as `Rewind: on` or `Mute this track: off`.
- While a field is edited, here and in every view, the message row says what it takes and what the keys do; Up and Down step a value that can be stepped.
- Enter or `e` edits the selected field in its cell; while it's highlighted whole, typing replaces the value and Backspace or Delete clears it, and a key that moves the cursor keeps it for editing. Enter commits, Escape leaves it, and Tab/Shift-Tab commit and move to the next/previous editable track column, wrapping at the ends.
- **Output** (after Input, `▾` at its right) is chosen from a list at the cell, with Default first: typing narrows it, whatever the case, Up and Down move through it, and Enter or Tab takes the one chosen, or Escape leaves it. Only what's listed can be chosen, `:port NAME` still taking a name. `Default` and `All` are dim in the table, as following the machine's choice. A port that can't be used is in the warning colour, with the inspector saying why: not found, disabled (`(disabled)` in the chooser rather than `(not found)`), no default set, the default not found or disabled, or for All no input enabled or connected; it stays until something else is chosen.
- Grid, Length and Vel are what the piano roll uses for the track: its editing grid, and a new note's length and velocity. Length is a note length, or `grid` to follow the grid.
- The inspector says first what the column under the cursor is, such as "Mute: silence this track in playback", much as a tooltip would.
- Mute, Solo, Arm, Thru, Chase and Quantise are adjacent columns of buttons, without headings: each shows its letter, `M` `S` `R` `T` `C` `Q`, grey when off and filled with its colour when on. Enter or `e` toggles a button straight away, with no editor, and Tab passes over them. On a `V` selection, every selected row takes the opposite of the cursor's row, with Enter or, in this view, `M`, `S` and `, t m/s/c`. Chase is per track: when enabled it starts notes already held at the playback position.
- Arm and Thru are buttons after Mute and Solo, working the same way: `A` when the track is armed to record, `R` while it's being recorded, and `T` when MIDI input is sent through to it. Thru on a track that isn't armed shows its `T` in its colour but unfilled, since only armed tracks hear the input. `A` (or `, r a`) arms or disarms the current track, and `, r t` switches its Thru, from any view with a track, or every row of a `V` selection. Arming a track while others are armed names the others in the status line, in case they were left armed by mistake.
- **Input**, before Output, three cells apart, chooses **Default** (the initial choice: the default input set in the Ports view), **All** (every enabled input) or one of the enabled input ports. Enter opens the chooser; typing filters, Up/Down choose, Enter applies, Escape leaves, and Tab applies and goes on. A Visual track selection takes the same choice with one undo step. The choice is saved with the song; unavailable inputs are in the warning colour with an inspector warning and receive nothing. The status line shows an `In` activity light and the last message in, but a note-off, with its channel (`In 10 CC64   127`), in every view. `, T t` switches machine-wide Thru, through the `thru` setting; `Thru off` remains visible while disabled. Held notes and pedals can still finish at their original destinations.
- MSB, LSB and Program are `-` until set, and clearing the field unsets it. A `•` after Program means the track has program changes of its own, and the warning colour that another track on its port and channel asks for something different. Stepping starts from unset at 0. An edit is sent at once, unless the track's own program change is in force during playback, when the status line says it waits for the next play.
- `, e` opens a searchable list of non-note event types. Type to narrow the list, use Up or Down to move and press Enter to choose. Enter submits each field and inserts after the last one. Escape cancels from the chooser or a field. The conductor offers Tempo. `:event-insert EVENT` takes the event directly, for example `cc 7 100`, `program 5`, `bend -200`, `pressure 60`, `polypressure C4 60`, `sysex F0 7D 01 F7`, or `text`, `lyric`, `cue`, `copyright` or `instrument` with words in quotes. `tempo 96` sets the conductor's tempo from the cursor, replacing a change already at that time.
- **Playback quantise:** the `Q` button, or `, t q` from any view with a track, quantises it as it plays, keeping its settings when off. Enter on the Quantise column edits them in the inspector: Tab and Shift-Tab go between Grid, Strength, Swing and Moves and the Keep and Cancel buttons, Up and Down step one (the grid through the triplets too, Moves through its choices), and typing replaces it (`grid` for the track's editing grid); see Editing in the inspector, below. Moves (`▾`) has a drop-down list, which Enter or Alt-Down opens: Up and Down choose, a letter goes to the choice starting with it, and Enter takes it. `, T q` bypasses quantise for every track, to compare, and `, T m` shows or hides the piano roll's faint marks of where quantised notes will be heard.
- **Reordering tracks,** in the Tracks view and the arrangement, on the cursor's track or a selection: `, t o` starts a `MOVE` mode, where `j` / `k` or Down / Up move them through the others, with a count, `gg` and `G` go to the first and last place, Enter accepts, as one undo step, and ends any selection, and Escape puts them back, keeping the selection, with no undo step. Every other key does nothing, transport included. Alt-Up and Alt-Down (or `Alt-k` and `Alt-j`) move them at once instead, with a count, and repeated moves of the same kind undo together within that unchanged selection. Ending Visual mode or redefining the selection starts a new undo step for its next moves, including after Escape and `gv`. A track's settings, events, meters and marks go with it. The conductor stays first.
- **Adding, deleting and renaming tracks,** from any view with tracks: `, t a` (`:track-add [NAME]`) adds an empty track after the cursor's, `, t i` (`:track-insert-before`) before it, `3, t a` three; each is named `Track` and the next number, on the lowest channel no track uses (1 when all are), playing to the cursor's track's port, and one alone asks for its name, its own to keep with Enter. The cursor goes to it, in the same view. `, t d` (`:track-delete`) deletes the cursor's track, or the tracks a `V` or `Ctrl-v` selection takes (a `v` range, being time across every track, is refused), keeping them in the register as whole tracks, as `Vd` in the Tracks view does. `, t r` (`:track-rename [NAME]`) renames it, asking with its name to edit. Each is one undo step.
- `M` and `S` (or `, t m` and `, t s`) mute and solo the current track, and `, t c` toggles its chasing, from the Tracks view, the arrangement's tracks, the piano roll and the event list. Each is an undoable edit. The arrangement shows Mute, Solo and Arm after each track's name, as the Tracks view does; there `M`, `S` and `A` on a `V` or `Ctrl-v` selection switch the tracks it takes, following the cursor's track, and refuse a `v` range, which is time across every track. The conductor has none of these, and the section strip has no current track. The Name column grows with the longest name, to 32 characters or as far as the table still fits the window; a longer name is cut short there, and is whole in the bar above.
- `=` / `-` and Ctrl-A / Ctrl-X step numeric fields. For musical offsets these add the track's editing grid to the note fraction, keeping the fine ticks, while `+` / `_` step the fine ticks alone. An offset given in plain ticks stays in ticks. Millisecond offsets step by 1 ms. In the button columns, an upward step sets on and a downward step sets off.
- Time offsets accept `-40ms`, `+120t`, `+1/16` and composites such as `+1/16-22t`. These are absolute settings, including their sign; the last example is +218 ticks at 960 PPQN. Limits are ±1000 ms or ±64 whole notes. Musical and millisecond units retain their meaning through save/load. A musical value stays as it was typed, on screen and in the song file: `+1/16-33t` is not rewritten around a nearer fraction. A change of PPQN keeps the fraction and scales the fine ticks.
- `V` selects complete rows. Enter assigns the field to all selected tracks; steps change each track relative to its own value. The entire edit is refused if any row would be invalid. Each batch is one undo step; names are edited individually.
- From any view with tracks, `, t y` yanks the current whole track (or those `V` or `Ctrl-v` selected), `, t p` / `, t P` put the register's whole tracks after / before the current one as new tracks, as `p` / `P` do there while the register holds whole tracks, and `, t D` duplicates the current track just after it, the register left as it was. `, r A` disarms every armed track.
- `Vy` copies one whole track, `Vjy` two; `yy` or `Y` also copies the current track. Settings, editing defaults, all section events and per-section meter ownership are included. `Vd` deletes explicitly selected tracks; `dd` and event-deletion keys do not delete whole tracks.
- Normal `p` / `P` insert copies after/before the current row, with new IDs and unique numbered names. Visual `p` / `P` replace selected rows as one undo step. Routing and mute/solo are preserved. Named registers work (`V"ay`, `"ap`); appending adds rows. Event contents and sections remain separate payloads, and cannot be pasted as whole tracks.
- The first implementation requires matching PPQN, section names, order and lengths when pasting. An incompatible paste leaves the song and register unchanged. `yit` in the editing views still takes only event contents.

## Freezing playback transforms

`, t f` or `:track-freeze` opens a list: **All**, Transpose, Velocity, Quantise and Time offset. Up/Down choose any entry, including dimmed ones, stopping at the first and last entries. Enter freezes an available choice; on a dimmed choice it does nothing, shows no status message and keeps the list open. Escape cancels. All is selected initially. Unavailable choices stay dimmed with their reason. `:track-freeze all`, `transpose`, `velocity`, `quantise` or `time` makes the choice directly (`quantize` and `offset` are aliases); a refused direct command still reports why.

Freeze takes the whole current track, or selected whole rows in Tracks; leave other Visual selections first. Playback must be stopped. All selected tracks validate and change together, as one undo step restoring both events and settings.

The list checks the result of each choice, dimming invalid results with their reason, such as an event starting before zero. It also dims a choice with "Nothing to freeze" when no selected track has that transform active; All is dimmed when none has any active transform. A zero offset is inactive in any unit, and retained quantise parameters are inactive while Q is off. A choice stays available when one selected track has work and another has none, provided every row can accept it. Enter and direct commands check the same rules again before editing.

Only the chosen transform is applied and reset. All applies quantise before time offset. Quantise turns off but keeps its parameters; other playback settings, bank/program setup and routing stay as they are. Time offset alone requires quantise off: freeze quantise first, or choose All. Quantise and All require bypass off where a chosen track has quantise enabled.

A pitch outside MIDI range or an event before the song refuses the whole edit. Events can cross sections, keeping notes whole and growing the last section when needed. Millisecond offsets capture the current tempo map, rounding each end to the nearest tick, ties earlier; a new collision or a positive note collapsing to zero length refuses the edit. Quantise's notes left in place and pedal-order fallback are reported, as in playback.

## Coarse and fine note timing

The note inspector in the piano roll and event list has the Note heading above Pitch, Velocity and Off Vel on the left. To their right, Start, Length and Ends each have a row across a coarse value, a signed fine value and an exact value, under Units, Fine(t) and B:B:T, with the colons lined up. Elapsed time is in the bar above, with the cursor's bars, beats and ticks and the meter, in every view with a timeline. Units follow the track grid by default; `:set timingunit=1/16` fixes them, and `:set timingunit=grid` follows the grid again. Changing units never moves notes.

A value stays in place as editing starts. `e` opens the inspector on Pitch at first, then remembers the last field. Tab/Shift-Tab move through pitch/velocities, then along the Start, Length and Ends rows, Up/Down step them, Enter commits and Escape leaves. Start and end steps count from one, within the bar the time falls in, and changing an end changes only the note's length; length steps count from zero. Fine is signed ticks from the nearest coarse step (ties use the earlier step). Coarse edits preserve that fine remainder. Fine entries such as `-22t` are absolute remainders. The exact Position and Length fields retain their existing input forms. In the event list, Enter still edits the current cell directly; `e` also keeps cell editing on conductor rows.

## Time and ripple

- `dib` deletes and leaves silence; `dab` takes the bar out, the rest of the section closing up, silence gathering at the section's end. `P` puts in, moving the rest of the section later. Ripple stays inside the section, so the rest of the song stays aligned.
- **Bars on every track,** changing the song's length: `, b d` (`:bar-delete`) deletes the cursor's bar (`2, b d` two), keeping them in the register as a section; `, b i` (`:bar-insert`) inserts empty bars before it, asking how many and in what meter, Enter taking one bar in the meter there.
- **Meters, never moving a note:** `, b m` (`:meter 3/4`) puts in a meter at the cursor, to the next meter change or the end of the section, for what the cursor's track follows: the song's meter, or the track's own where it has one; mid-bar, that bar becomes a remainder bar first. It asks for the meter, the prompt naming what it will change (`Meter from bar 5 of Verse, for the song (4/4):`), Enter taking the meter there. In Visual mode, `, b m` (`:rebar 3/4`) rebars the selection: a `v` range in the arrangement, or sections on the strip, in the song's meter, the meter before resuming at its end and tracks with their own meter keeping it. A `Ctrl-v` box or `V` rows rebar only the tracks selected, which then have a meter of their own for the whole of each section touched, the conductor untouched; a box over tracks in different meters counts in the cursor's track's bars, cutting remainder bars in the others where it starts and ends inside their bars. In the piano roll and event list, a Visual rebar is the track shown's. `, s f` (`:meter follow`) sets the cursor's track following the song's meter again in the cursor's section, or in Visual mode the selected tracks (every track for a `v` range or sections on the strip), the selection having to cover whole sections exactly. The arrangement tints a track's bars where it has a meter of its own (`, T b` turns that off), the bar above says `own` after the meter there, and the piano roll's ruler shows the track's meters.
## Notes in the piano roll

| Keys | Does |
| --- | --- |
| `o` | Add the track's default note at the cursor |
| `O` | Add it and move on, past its end, or with `gridadvance` (`, T g`) to the next grid step; `8O` eight in a row |
| `Alt-h` `Alt-l` | Move the note onto the grid line before, the next |
| `Alt-H` `Alt-L` | Nudge it earlier, later (the `nudge` setting, in milliseconds) |
| `Alt-{` `Alt-}` | Move it a bar |
| `Alt-k` `Alt-j`, `Alt-K` `Alt-J` | Move it a semitone, an octave (or Alt with the arrows) |
| `=` `-` | Move its end to the grid step after, before |
| `+` `_` | Lengthen, shorten it by a nudge |
| `Ctrl-a` `Ctrl-x` | Velocity up, down |
| `gk` `gj` (`g Up` `g Down`) | Up, down the chord's notes, each from its start, with counts; the inspector's Chord block shows the chord's name, notes and velocities |

On a Visual selection, the moving and length keys act on every note it takes, refused as a whole if a note would overlap another of its pitch, and the selection moves with them; repeated moves of the same kind undo together within that unchanged selection. Ending Visual mode or redefining the selection starts a new undo step for its next moves, including after Escape and `gv`. After the first move, it retains those notes: passing over another note does not collect it, and snapping off-grid notes keeps the bounds around all their new starts. Deleting, yanking and transforms take that same moved set, including after Escape and `gv`. Deliberately extending the selection, changing its Visual kind or choosing another object selects an area again.
| `e` | Edit its fields in the inspector (see Editing in the inspector, below) |

**The controller lane** below the notes shows velocity at first; `, c c` chooses what it shows from a list, Velocity first, then the lanes chosen most lately (remembered across songs), then the track's own controllers, most events first, then Volume, Modulation, pitch bend and aftertouch, typing a number or name narrowing it, Enter choosing and Escape leaving it; `:lane cc74`, `:lane bend`, `:lane pressure` or `:lane velocity` choose at the prompt, and `]c` / `[c` step through the controllers the track has. `, c h` makes the lane taller for precise work: a quarter of the view, then half, then its three rows again, kept with the track. Each track keeps its own, saved in the song; its name on the left says which: `vel`, `cc1`, `bend`, `pres`. The `, c` group, Controllers, also holds the pedalling tools, `, c P`, as `, x P` does.

**The velocity lane,** below the notes: `gl` goes in, onto the velocity of the note the cursor was in, its name `vel` lit and the lane tinted while the cursor's there, the current note's bar in the brightest colour, and `Escape` goes back to the notes.

| Keys | Does, in the lane |
| --- | --- |
| `h` `l` (`Left` `Right`) | The note before, the next, as `Shift-Tab` and `Tab`, with counts |
| `Tab` `Shift-Tab` | The next note's velocity, the one before: a chord's notes in time, those starting together low to high, as their bars fan out side by side |
| `Ctrl-a` `Ctrl-x` | Velocity up, down by 1, with counts (`10 Ctrl-a`), as in the notes; on a step where no note starts, refused |
| a number, `Enter` | Set the velocity: `100 Enter`; in a controller's lane `0 Enter` sets 0, `0` there waiting for `Enter` rather than going to the start |
| `Enter` | Ask for a velocity or a change: `100`, `+30`, `-10`, or `80%` to scale it |
| `k` `j`, `K` `J` (the arrows, `Shift` with them) | Move a `Ctrl-v` box's velocity edge by 1, by 10; refused outside a box |

Velocities stop at 1 and 127. Steps one after another on a note undo together, as `Ctrl-a` and `Ctrl-x`'s do, and `.` repeats the last. `v` there selects from the note it started on to the one the cursor's on, as `Tab` takes them, `vib` a bar's notes and `v]b` those to the bar's end, not the next bar's first; `Ctrl-a` and `Ctrl-x` move every velocity it takes, keeping their differences, and a number and `Enter` sets them all, or `Enter` alone asks. `Ctrl-v` selects a box of notes and velocity, its corners on the note it started on and the one the cursor's on, at their velocities, taking only the notes whose velocities are in it: `h`, `l` and `Tab` move its corner a note at a time, `o` goes to its other corner, `k`, `j`, `K` and `J` move its moving velocity edge from there, which then stays as set while the cursor goes on, and `Ctrl-a`, `Ctrl-x`, a number and `Enter` change those it takes, which it keeps as their velocities leave it, until the cursor or its edge moves. The velocity transforms (`, x v`) take what a selection there takes. `V`, the operators, `x` and the Alt keys are refused in the lane, a velocity belonging to its note; Escape goes back to the notes for those.

**A pedal's lane** (sustain, 64, to 69) shows where it's down as regions, edited as notes are: `Tab` / `Shift-Tab` go region to region, `h` / `l` a grid step and `H` / `L` a nudge, `Ctrl-v` refused; `o` presses it at the cursor (after a lift, never on its tick), `=` / `-` lift it a grid step later or earlier and `+` / `_` a nudge, `Alt-h` / `Alt-l` move it a grid step and `Alt-H` / `Alt-L` a nudge, `x` deletes it and `d` / `y` take whole regions, a selection's together, none running into another; and `, c v` switches to its values, to see and edit them as a controller's, and back. In the notes, a tail after each note the sustain holds runs to its lift (`, T s` turns them off), and `, T S` tints where it's down.

**A controller's lane** works as the velocity lane does, on its events: `Tab` / `Shift-Tab` go event to event, `h` / `l` a grid step (unlike the velocity lane, where they go note to note), `H` / `L` (`Shift-Left` / `Shift-Right`) a nudge, a thin bright line showing where, `Ctrl-a` / `Ctrl-x` change the value, a number and `Enter` set it and `Enter` alone asks (`100`, `+10`, `-500` for pitch bend, `80%`), and `v` and `Ctrl-v` select its events. Its events are bars, pitch bend's up and down from the middle, joined by a faint line at the value each holds. `Enter` alone's prompt starts with the value, highlighted: a number typed replaces it, and `+10` typed after it builds on it. `o` adds an event at the cursor at the value before it, a number and `Enter` on an empty spot one at that value (`Enter` alone asks), `x` deletes the current event and `d` / `y` a selection's or a motion's, and `Alt-h` / `Alt-l` move the event, or a selection's, a grid step, `Alt-H` / `Alt-L` a nudge.

**Controller ramps** (built 17 November 2026): in a continuous controller's, pitch bend's or aftertouch's lane, `, c r` ramps it across the Visual selection, from one end to the other, or an object's time or the cursor's bar, from the value held at its start to the value held at its end, and opens the ramp in the inspector as a draft: Start, End, From, To, Shape (Linear, Curve, S-curve or Equal power, from a list), Amount (a curve's, -100 to +100) and Density (points a quarter note, 1 to 96). Each change is made at once, to see and hear; `Tab` / `Shift-Tab` go round the fields, `Up` / `Down` step one (the ends a grid step, bend by 64), it's edited as every inspector is (see Editing in the inspector, below), a new ramp opening on From, each change made at once, to see and hear, and `Space` playing and stopping while it's open; Keep makes the ramp and its changes one undo step, and Cancel makes no new ramp. The ramp is tinted across its span, its ends marked and its curve drawn, its points in the accent colour. With the lane's cursor in a ramp, the inspector shows it and `e` or `Enter` opens it again. There `Alt-h` / `Alt-l` (`Alt-Left` / `Alt-Right`) move it a grid step and `Alt-H` / `Alt-L` a nudge, the cursor going with it; `=` / `-` move its end a grid step and `+` / `_` a nudge, the curve stretched over its new length; steps one after another undo together. `x` or `dd` deletes it, what it hid playing again, into the register for `p`, and `yy` yanks it, with no selection needed. `d` and `y` in the lane take the ramps wholly in their range or selection, without the events they hide, and `p` / `P` put them at the cursor, becoming the lane's controller's (refused between a 0 to 127 controller and pitch bend); a range cutting through part of a ramp is refused, naming it. Editing its points one by one (`o`, `Ctrl-a` / `Ctrl-x`, a number and `Enter`, or a selection taking them) is refused; `, c R` makes it ordinary events instead. Elsewhere, deleting, inserting or yanking time (`D`, `ab`, the arrangement's bars, `P`) carries ramps with the events they hide, refusing a cut through one; transforms leave a ramp's points alone, saying how many ramps they did, counting only those they would have changed; the event list draws a ramp's points in the accent colour, shows the ramp in the inspector on one and refuses `x`, `Enter`, `e` and `Ctrl-a` / `Ctrl-x` there, and its `d` and `y` leave them, saying how many ramps they left; a take recording a ramp's controller inside it removes the ramp; and starting a section, or deleting or inserting bars, inside a ramp is refused, naming it.

**Off the grid:** `H` / `L` (`Shift-Left` / `Shift-Right`) move the cursor a nudge at a time (the `nudge` setting), in the notes and a controller's lane, so `o` adds a note exactly there; `h` / `l` go back to the grid's steps (asked for 15 November 2026).

**The grid and default note,** each track's own: `zh` `zl` finer and coarser, `Ctrl-t` triplets on and off, `:grid 1/16`, `:len 1/8`; `, n` takes the current note's length and velocity as the default note.

**Audition:** the cursor landing on a note plays it, by any move but in Visual mode, as does adding one with `o` or `O` (the first, of several) or moving one note to a new pitch, for its length but from 150 ms to a second, on the track's port and channel; not while playing or recording. `, T a` turns it on and off (the `audition` setting), the status line saying `Audition off` while it is.

## Sections

- **On the strip:** `h` `l` go between sections; `x` and `Y` delete and yank one; `p` and `P` put after and before; `Alt-h` `Alt-l` (or `Alt-Left` `Alt-Right`) move one a place; `J` joins it with the next; `+` `-` lengthen and shorten it by a bar; `i` `a` insert one before and after; `c` renames it; `e` edits its name and length in the inspector; Enter plays from it.
- **From any view, on the cursor's section,** `, s`: `r` rename, `i` and `a` insert one before and after, `j` join with the next, `s` start one at the cursor's bar line, `l` start one at the label before.
- A new section's name is asked first, with "Section N" to edit; Enter puts it in named, as one change, and Escape puts none.

## Repeating, undo and macros

- `u` and `Ctrl-r` undo and redo, going back to where each change was made. Each change is one step.
- `.` repeats the last change, with its range and answers; `5.` with a count of five in place of its own.
- `Qa` records keys into macro a until `Q` (`QA` adds to it); `@a` plays it, `@@` the last again, `3@a` three times. A macro stops where a command is refused, whatever its message, and only there. `:macros` lists them.

## Transforms

`!` then a range and a key, or the leader's `, x` and a key then a range, or `:` and the transform's name. For transforms with questions at the prompt, Enter takes the default shown.

- **Pitch and time:** `t` transpose by semitones, `T` in a key, `i` invert, `I` in a key, `x` retrograde (also `, c x`), `q` quantise (asking how), `s` stretch, `n` note lengths, `h` humanise, `y` split at a note to a track.
- **Velocity:** `v` velocity, `l` lift, `L` lower, `M` limit, `r` ramp, `c` compress, `e` expand, `p` phrase.
- **Chords and controllers:** `a` accent chords' top notes, `b` balance chords, `C` compress chords, `E` expand chords, `m` remap a controller, note or program-change event, `d` thin controller density, `f` filter (delete matches).
- **Controller values,** `, c` or `, x K`: `s` scale (percentage, offset or fit to a range), `l` limit, `i` invert, `m` smooth (mean), `u` remove repeats (unique), `x` retrograde (reverse the contour, as `, x x`); then a range or object. `:ctl-scale cc1 80%`, `:ctl-limit cc1 30-110`, `:ctl-invert cc1` take the selection or cursor's bar; named amounts `by=` and `range=` are also accepted. Each asks which stream (continuous `ccN`, `bend`, `aftertouch`), defaulting to the active controller lane; elsewhere it must be named, Tab offering those in the range. Scale names its centre (64 for pan and balance, 0 otherwise). Scale and limit keep resets; ramps are skipped and counted. `:ctl-smooth cc1 strength=50% window=1/16` adjusts existing values, keeping times, resets and gesture ends; `:ctl-dedupe cc1` removes exact repeats of a known held value, including context before the selection, keeping the first value after reset/program/SysEx messages. Smooth and remove repeats accept `all` and default to it outside a continuous lane. Controller lane ranges need no accompanying notes.
- **Controller timing:** in a continuous lane, `:retrograde`, `, c x` or `, x x` reverses the held-value contour over the target span, with boundary messages as needed; the final value holds until the next untouched event, with an event exactly at the right edge unchanged. For a selection of the lane's events the last value counts as lasting as long as the gap before it, but not past the lane's next event or the end of its bar. Unknown context, reset/program/SysEx messages partway through, a partial selection omitting lane events and a same-stream ramp crossing refuse the whole edit. `t` / `T` and `:stretch` affect the active lane in time selections and non-Visual ranges, leaving notes and other streams alone; an ordinary event moving into a ramp's owned range is refused, including position edits in the event list. Convert a ramp with `, c R` to work through its span.
- **Programs:** `:remap program 5 to=program 12` (or `:remap type=program 5 to=12`) remaps matching selected program-change events, using 0–127. Bank messages and track setup stay as they are.
- **Remap's questions:** `, x m` asks the type (`program`, `controller` or `note`; `controller` in a controller's lane, `note` elsewhere), then from (the lane's controller, or the first of the type in the target) and to, in that type's form, Tab offering those in the target. A full form at the type question (`cc1`, `program 5`, `C1`) gives the type and goes on to to.

- **Pedalling,** `, x P`: `r` re-pedal at chord changes, `t` re-time the pedalling, `b` pedal each bar or beat, `c` clean up, `x` clear a pedal, `o` offset, `k` bake the sustain into notes. Re-pedal and re-time work from the sustain lane too: selecting pedal regions there re-pedals the chords under them.

`2!!` transforms this bar and the next.

**Quantise settings panel.** With several settings to ask for, Quantise shows the target and a draft of Grid, Strength, Swing and Move, with Pedals (`follow` or `stay`) where the notes moving have pedalling. Tab and Shift-Tab go round the fields and **[ Keep ]** and **[ Cancel ]**. Up and Down step a value. Enter sets typed values, opens a choice list or presses the focused button. Alt-Down opens the list on Grid, Move or Pedals. In a list, Enter takes the highlighted value. Grid also takes a typed fraction such as `1/8t`; `grid` uses each track's editing grid. The draft is shown applied to the original notes from opening, following each value as it's set or stepped, and Space starts or stops playback at the usual place (decided 4 December 2026, replacing a Preview button). Pedals starts as `quantizepedal` says, `ask` starting at `follow`, until a draft is kept. Keep or Ctrl-Enter commits the current settings as one undo step and remembers them for next time. Escape closes an open list or puts back unaccepted typing, then abandons the draft and preview. Dot repeats the settings and pedal choice of the last change from the inspector. At the `:` prompt, `pedals=follow` or `pedals=stay` answers the pedalling question.

**Other transforms' settings panels (decided 4 December 2026).** A transform with more than one setting still to answer shows them together in the settings panel, as Quantise does: compress, expand and phrase (Amount, Window, Centre, Only), controller scale, limit and smooth (Controller with By, Range, or Strength and Window), thin (Data, Per quarter, Least change), re-pedal (Lift at, Press at: milliseconds from each change, earlier negative), pedal each bar or beat (Each, Lift at, Press at) and re-time (Lift at, Press at, Near). Remap and Split still ask in turn. What a transform acts on, known from where it's used (a lane's controller), isn't counted, so in a lane `, c s` and `, c l` still ask only their amount at the prompt; editing starts on the first setting that is a question. The draft is shown from opening and follows each value as it's set; Up and Down step through a field's offered values, or a number by 5 for a percentage or milliseconds and 1 otherwise, stopping at the least and most the setting takes, so stepping never makes a value it refuses, nor one the transform refuses with the other settings, as a lift at or after the press, stopping at the last it takes (decided after trial, 4 December 2026); a typed value outside them is refused, saying so. A value the transform refuses is said, and the song shown as it is; a setting with nothing in it (scale's By, limit's Range, a controller where there's no lane) must be filled before Keep (`By needs a value`). Keep is one undo step and remembers the rules for next time, across songs and sessions; what it acted on (the controller, the data thinned) isn't remembered. The prompt's defaults for a single setting come from what was remembered too. `.` applies the kept settings again without the panel.

## The leader

The leader is `,` (the `leader` setting). Its groups:

| Keys | Group |
| --- | --- |
| `, b` | Bars on every track: `d` delete, `i` insert |
| `, e` | Insert an event at the cursor, asking which |
| `, k` | Takes: `o` keep only the playing take, `d` discard it |
| `, f` | Files: `f` open a file (`:e`), `o` switch to an open song (`:song-select`), `n` new song, `s` save, `S` save as, `c` close this song, `x` export MIDI, `i` import tracks from a file (`:track-import`), `r` recent songs (`:song-recent`), `t` the song's title (`:song-title`), `b` open a backup of the song's file as a new song (`:song-backups`) |
| `, s` | Sections, on the cursor's section |
| `, t` | Tracks: `a` add after, `i` add before, `d` delete, `r` rename, `m` mute, `s` solo, `c` chase, `q` quantise as it plays, `o` reorder, `f` freeze playback transforms |
| `, v m` `gm` | The Ports view: this machine's MIDI ports, to enable, alias and choose the default input and output |
| `, r` | Recording: `a` arm this track, `t` its Thru, `m` replace or overdub, `A` disarm every track, `p` arm a punch range, `l` a punch range between labels, `P` clear it |
| `, m` | Metronome: `m` off, while recording or always; `c` count-in, pre-roll or neither; `s` the Metronome settings |
| `, S` | Select |
| `, x` | Transforms |
| `, v` | Views: `t` Tracks, `a` arrangement, `r` piano roll (as `gr`), `e` event list |
| `, T` | Toggles: `Space` rewind, `a` audition notes, `g` grid advance, `q` bypass playback quantise, `m` quantise marks, `b` the tint of bars in a track's own meter, `n` names inside piano-roll notes, `z` Zen mode |
| `, n` | Default note from this one |
| `, :` | The command palette (also `Ctrl-p`) |
| `, ?` | The keys here |

In the command palette, `$` lists takes. Type a take number, track name or section name to narrow the list. Enter jumps to the chosen piece's lane in the arrangement, opening the lanes on that track. Ctrl-o returns to the previous place.

`, T z` or `:zen` toggles Zen mode in the arrangement and piano roll. `:zen on` and `:zen off` set it explicitly.

## Playing

While recording or waiting for its take to finish after stopping, save, export, open, new and quit (including `!` and the window's close button) are refused, with `Stop recording first` while recording and `Finishing the take: try again in a moment` in the moment after stopping, as `R` is then.

`Space` plays from the play-from marker (▶) or stops where it is; `Shift-Space` stops and goes back to where the cursor was; `m Space` puts the marker at the cursor; `Ctrl-Space` puts it there and plays; `, T Space` turns rewind on and off; `Ctrl-.` panics. `R` records onto the armed tracks from the marker, after the song's count-in, and `Space` stops, the take going in as one undo step, or, in replace mode with nothing played, leaving the part as it was; `, r m` switches the song between replacing what's there and overdubbing it. `:countin 2`, `:countin 3 beats`, `:countin off`, `:preroll 2` and `:preroll 3 beats` set what comes before recording.

`, P` is the Punch group, built as `, L` is. `, P P` arms a punch range: the cursor's section, or in Visual mode the selection's time span. `, P l` chooses its two labels, with the last pair offered again, and `:punch IN OUT` names them. `, P d` clears it, and `, P t` switches punching off, keeping the range, and on again; while off, `R` records from the marker. The range stays armed in the song, saved with it, arming and clearing being undo steps, shown by a dashed bracket along the foot of the ruler and `PUNCH` in the status line; a section range follows its section through edits, a label range its labels, and a selection's stays in time. With a range armed, `R` records it: from the lead-in before punch-in to punch-out, where recording ends and playback carries on with the take in, one undo step; Space stops. While playing, `R` punches in at the range's start if the playhead hasn't reached it yet. `, P d` first to record from the marker instead.

`, L` is the Loop group. `, L L` arms a loop: the cursor's section or the Visual selection's time span. `, L l` chooses a start and end from the song's labels, with the previous pair preselected when available. `:loop START END` takes names directly, with double quotes around names containing spaces. Arming plays nothing; it's saved with the song, an undo step, and follows edits as the punch range does. With a loop armed and on, Space plays from its start, with the playback lead-in, wrapping before its end; `Ctrl-Space` plays from the cursor, into the loop or within it, or straight on from past its end; Space stops. `, L t` switches looping off and on, keeping the loop; `, L d` clears it. The ruler shows it as a solid bracket in the accent colour, dim while off, and `LOOP` lights while it's on. Armed, switched or cleared while playing, the change is heard at once while the playhead is before the loop's end; past it, playback carries on and the next Space plays the loop. With a loop armed and on, `R` records it pass after pass: the recording lead-in, then the loop seamlessly, `● REC 2` saying which pass. Each pass goes in as the loop wraps, one undo step each (`Record pass 2 onto Bass`); in replace mode a pass with nothing played leaves the one before, and the tracks recorded stay silent until stopped. Space stops, the last pass going in as far as it got. While a loop plays, `R` records it from its next pass, or from its start if the playhead hasn't reached it, `● PRE` until then, the tracks recorded in replace falling silent at once. While recording a loop, `, L` keys are refused, and with a punch range on too, `R` is refused until one is switched off.

`]j` and `[j` go to the next join between takes on the cursor's track and the one before, where what plays changes from one take to another or to or from None, in the arrangement (to its bar) and the piano roll (to its time) (added 2 December 2026). A count goes that many, and a join is a jump, so `''` comes back. With no join that way, the cursor stays.

In the piano roll, the cursor standing at a join's time, off a note, in the notes area or a lane (off an event and a ramp), makes the join current, as a ramp is in its span (decided 2 December 2026): its line is drawn in the cursor's colour, the inspector shows it without editing it, Keep and Cancel left out (`Nothing to choose: …` where there's nothing), and the status line says `A take join: e or Enter changes it`. `e` (`inspector-edit`) or Enter (`join-edit` in the notes area, `lane-value-set` in a lane) opens the join inspector on it; on a note, Enter in the notes area is refused (`Enter edits a join the cursor is on: ]j goes to the next`). `, k j` (`:join-inspect`) opens the join inspector on the join at the cursor on its track, or else the nearest in the cursor's bar, in the arrangement and the piano roll (added 2 December 2026). From the arrangement it opens the piano roll, as `gr` does; the cursor goes to the join, and onto a note overlap's pitch. The inspector takes the inspector panel: `j` and `k` or Down and Up go among the items, a note overlap bringing its pitch into view; `h` and `l` or Left and Right step the focused item's rule, skipping any whose value isn't known, and `1` to `3` choose one by its place, each heard at once. Tab and Shift-Tab go round the items and **[ Keep ]** and **[ Cancel ]**, where Enter presses the button; on an item, Enter does nothing, its rule already chosen. Ctrl-Enter keeps the rules as one undo step (`Rules kept at the join at 3:1 on Keys in Verse`, or `No change at …` with none made), and Escape cancels, leaving the song as it was (`Join inspector cancelled`). Space plays and stops. `Alt-h` and `Alt-l` (or `Alt-Left` and `Alt-Right`) move the join to the grid line before or after, and `Alt-Shift-h` and `Alt-Shift-l` (or with the arrows) by a nudge, the cursor going with it, the title saying where it is and the items listed again for there, each move heard at once (added 2 December 2026). A step past the edge of the time both takes cover stops at the edge, off the grid if need be, and the next is refused, saying where (`Take 2 starts at 2:1:000`, `Take 1 ends at …`); one onto or past the join either side is refused (`The join before is at …`, `The next join is at …`). Ctrl-Enter keeps the move with the rules as one undo step (`Join moved from 3:1 to 2:4:480 on Keys in Verse`), and Escape puts the join and the cursor back. A join with nothing to choose opens too, to be moved, saying `Nothing to choose: no overlaps or changed values`. It's refused with no join in the bar (`No join in this bar: ]j goes to the next`), on a take's own piano roll (`Joins are in the comp: Backspace to leave the take`), and in other views.

`]t` and `[t` step to the next take and the one before over the cursor's bar, or the Visual time selection, on its track, in Normal and Visual mode, in the arrangement, piano roll and event list (decided 1 December 2026, replacing choosing a take over its whole span). A take covering part of the range plays only where it covers. The round holds how the range played before, as its take if one played over all of it, else first as `As it was`, then the takes with time there whose choosing would change what's heard, in stack order; None isn't in it. A count steps several. Steps one after another are one undo step, each from the song as the first found it, so going round restores a punch exactly, and back where they started leaves no step; moving the cursor, another edit or another view ends the run. Messages count the place in the round (`Take 2 on Keys in A, bar 3 (2 of 3)`, `As it was on Keys in A, bar 3 (1 of 3)`, a part covering less `Take 3 on Keys in A, 1:3:000 to 2:1:000 (2 of 3)`); with nothing else to step to, `No other takes on Bass in A, bar 1`. Refused while editing a take (`Takes are chosen in the comp, not in a take`). Every part's events belong to takes: what's entered, pasted or imported into a part without one makes a take over the section, and replace recordings add takes to the stack. On a part with nothing to choose between, `]t` and `[t` say `No other takes on Bass in A`. The newest take normally plays over its recorded span, including its rests. Choosing a take makes it play over its own span, as one undo step, heard at once even while playing. The message says which, by the take's number across the song, with how many takes the part has (`Take 4 (2 takes) on Keys in A, bars 1–2`). Earlier notes keep their ends and held controller values carry until an event changes them.

`, k d` discards the take playing at the cursor on its section and track, and `N, k d` take N, playing or not, revealing the takes below it, or silence where there are none (`Discarded take 4 on Keys in A`). `, k r` restores the take playing, and `N, k r` take N: it plays over all its span again, over choices, None and newer takes (`Restored take 3 on Keys in A, bars 1–2`). `, k b` bakes the comp in place: what the part plays becomes one new take over the section, replacing the takes (`Baked the comp on Keys in A into take 12, replacing 3 takes`); a lone take with nothing chosen silent has nothing to bake. A count naming no take says `No take 9 on Keys in A`. The keys work stopped or during playback, and `u` undoes each change.

`, k k` chooses a take for the cursor's bar or the Visual time selection on the current track, within one section, on any part with a take (otherwise `No takes here`). The take lanes open beneath the arrangement track or over the top of the piano roll's notes, None's lane first. `j` and `k` or Down and Up highlight None, then the takes with time in the range; the highlight starts on the lane's take when opened from a lane, or else on what plays at the range's start. The highlight is the only cursor while the chooser is open, drawn as the lane cursor is; the arrangement's cursor and the piano roll's note cursor are hidden. `c` chooses the highlighted take, heard from then on, where it covers the range, or None over all of it; the bottom row counts the choices (`2 chosen`). Space starts or stops playback. Enter keeps the choices in one undo step and leaves the chooser (`Take 8 on Keys, 3:1:000 to 3:3:000`, `None on Keys, 4:1:000 to 5:1:000: silent there`, or for several `Takes chosen in 2 places on Keys, bars 3–4`); with none it says `Nothing chosen: c chooses the highlighted take`. Escape leaves the chooser and drops them. Leaving puts the arrangement's cursor on the highlight's lane, or on the track's row if the lanes were opened only for the chooser. None's ranges are hatched in the comp row and on the None lane.

`, k v` shows or hides the current track's take lanes in the arrangement and piano roll, including while selecting a range. In the arrangement, `K` is the shortcut; the `K` indicator shows on any track with a take and lights when expanded, and `K` on a track without takes says `No takes on Bass`. In the piano roll the lanes cover the top note rows, the view scrolling only to keep the cursor's pitch below them. Enter or Escape leaves the chooser and returns to the track's visibility setting. The chooser's hints and preview indicator are at the bottom.

In the arrangement, with a track's lanes open, `j` and `k` step onto them as rows of their own, None's first, the lane's label lit and the cursor's bar boxed there; `Ctrl-PageDown` and `Ctrl-PageUp` go from track to track over them. Moving into a section where the part has fewer takes keeps the cursor on the last lane there, or takes it back to the track's row if there are none, as closing the lanes does. On a lane, `, k d`, `, k r` and `, k N` work on its take without a count (on None's lane, `Nothing to discard on the None lane`). `h`, `l`, `gg` and undo keep the cursor on its lane.

Enter on a take's lane opens the piano roll on that take, as Enter on the track's row opens it on the comp (on None's lane, `Nothing to edit on the None lane`). It shows the take's events alone, heard or not, without the part's ramps, with time outside its span shaded; the header says `Editing: Take 5`, adding `, not playing here` where it isn't heard at the cursor, and the take's label is lit if the lanes are open. Editing works as on the comp, into the take; auditioning plays its notes, heard or not, while playback plays the comp. An event outside the take's span is refused (`Outside take 5, bars 1–2`), as are changes to the song's time and sections (`Not while editing a take`), making a ramp, freezing, and `, k k` (`Takes are chosen in the comp, not in a take`). `p` puts one track's events into it, over what's there; `P` is refused. `, k c` without a count chooses the edited take where it covers the bar or selection and is refused in another section. `, k d`, `, k r` and `, k N` without a count work on the edited take in its own section, wherever the cursor is. A count names a take in the section at the cursor (or in the selection's section for `, k c`). Leaving the piano roll, with Backspace or otherwise, leaves the take, the arrangement's cursor back on its lane.

When `, k k` opens on the cursor's bar, `h` and `l` or Left and Right move to the adjacent bar, keeping what's chosen. A Visual time selection stays fixed.

`, k c` (`:comp-choose-take`) on a lane chooses its take, or None on None's lane, for the cursor's bar or the Visual time selection in one undo step, where the take covers (`Take 3 on Keys, 1:1:000 to 2:1:000`); `N, k c` chooses take N from anywhere, the piano roll included. It's refused where the take has no time (`Take 3 has no time in bar 2 on Keys in A`), already plays (`Take 3 already plays there on Keys in A`), or on the track's row without a count (`Go onto a take's lane to choose it, or give its number`).

`, k t` (`:take-copy`) copies what's selected in the piano roll or its lane, from the comp or a take, in the event list (its rows' events, or a chord object's notes), or in the arrangement (one track's events starting in the selected bars: the comp's on the track's row, or on a take's lane that take's, heard or not), to another take at the same times, off the grid too, keeping the originals, in one undo step (`Copied 3 events to take 5 on Keys in A`). A ramp's points stay with the ramp, said as `d` and `y` say it (`Copied 2 events to take 5 on Keys in A; a ramp left alone`, or with nothing else selected `No events but a ramp's points; a ramp left alone`). `N, k t` names the take; without a count, a list of the takes the whole selection fits in opens, other than the one they're copied from, Enter copying to the highlighted one and Escape leaving it. `.` then copies the next selection to the same take. It's refused with nothing selected (`Select what to copy first`), in the conductor's list (`Only a track's events go into a take`), over several tracks in the arrangement (`Select within one track: a take belongs to one track`), on the None lane (`Nothing to copy from the None lane`), across sections (`Select within one section: a take belongs to one section`), outside the take (`Outside take 2, bar 1`), over a note of its pitch there (`Would overlap the C4 at 1:1:000`), or into the take they're copied from (`That's the take they're copied from`).

Three keys make takes by hand, in the arrangement or piano roll, each one undo step giving the new take the next number and a free colour; the two copies are chosen. `, k n` (`:take-new`) makes an empty take over the Visual time selection or the cursor's section, to write an alternative part into, not chosen, so what played plays on; in the arrangement the track's lanes open with the cursor on its lane, for Enter to open it (`New take 7 on Keys in A, bars 1–2, empty: Enter on its lane to write into it`), and from the piano roll the message says to do that in the arrangement. It works on an empty part too. `, k N` (`:take-duplicate`) copies the whole take playing at the cursor, or with a count the take of that number (`5, k N`), every event in its span, heard or not, and chooses the copy over all of that span, hiding any punch within it until it's chosen again (`Duplicated take 3 as take 8 on Keys in A, bars 1–2`); where None plays it says `No take playing here to duplicate`. `, k C` (`:take-create-from-comp`) makes one take of what plays over the Visual time selection or the section, None's silences included, and chooses it there, keeping the takes it came from (`Created take 9 from the comp on Keys in A, bars 1–2`). Commands on a whole take are named for the take, and those on what plays for the comp: the chooser is `:comp-choose`.

`, k p` (`:put-as-take`, takes, put) puts the register as a new take on the cursor's track, and on the tracks after it for a register of several tracks, as `p` does, each chosen over its time, so what played there becomes an alternative and joins form at both ends. It goes where `p` puts: taken as bars, at the cursor's bar; otherwise at the cursor. Its length is the register's, not up to its last note, so a rest in it silences what was there; in Visual mode it replaces the selection's time, refused if the register's events reach past it (`The register is longer than the selection`). Across a section's start it makes a piece in each section with one number, as a recording does. Whole tracks or sections are refused, as are a time past the song's end and a take edited on its own (`Put as a take on the comp: Backspace to leave the take`); ramps are left out, as they belong to the part, the message saying so. It's one undo step (`Put 12 events as take 7 on Bass, bars 3–4`, or `as takes 7–8 on 2 tracks`), and the take lanes are left as they are, as there's nothing more to write. Undo with `u` (`Undid: Put as a take`).

`, k B` (`:comp-bake-to-track`) writes what the cursor's track plays, join choices applied, to another track, over the whole song, or over the Visual selection's time. A list offers `New track below, muting this one` first, then the other tracks; Enter bakes, Escape leaves. A new track goes below the source, named after it (`Keys comp`), with its settings, so it sounds the same, and the source is muted in the same step (`Baked the comp of Keys to Keys comp, bars 1–32; Keys muted`). On an existing track, what it had over the time is replaced, its takes there flattened into one plain take in each section it reaches, with what it played outside the time kept, and its settings left alone (`Baked the comp of Keys to Bass, bars 1–2, replacing what it had there`). The source's ramps go as ramps, replacing the destination's that touch the time, as this bakes the takes, not the track; `, c R` bakes ramps. The source keeps its takes and comp, to revise and bake again. It's one undo step, refused while editing one take and where nothing plays (`Nothing plays on Bass there to bake`).

## The Metronome settings panel

`, m s` or `:metronome` opens the metronome's settings over the view, as a draft, in three columns: **Metronome**, **Before playback** and **Before recording**. Tab and Shift-Tab go through the fields, then **[ Keep ]** and **[ Cancel ]**. Typing replaces a value and Enter sets it; Up and Down step it; a field marked `▾` opens its list with Enter or Alt-Down, a letter going to a choice starting with it (the port's list narrows to what's typed). Enter on **Test** plays that click, as changing its note or velocity does, from the draft. **Before playback** and **Before recording** each have their own Before, Count-in and Pre-roll, and a **Loop lead-in** of **First pass** or **Every pass**: under Before playback for loop playback, under Before recording for loop recording. The draft is in place while the panel is open: Space plays the song with it, clicking even where the click plays only while recording. Ctrl-Enter, or Enter on Keep, keeps every change as one undo step; Escape puts back what's typed, closes a list, or cancels the draft.

## Questions and lines typed into

- **A yes-or-no question** takes `y`, `n` or Escape; any other key shows it again.
- **A question at the prompt** shows its default in brackets, which Enter takes ("how many (1)").
- **In any line typed into,** Escape gives it up; Backspace on an empty line does nothing, so a press too many can't throw away what's being asked.
- **`Ctrl-p`** opens the command palette: type part of a command's name or what it does. A first `@`, `#`, `'` or `?` searches sections, tracks, labels and marks, or settings. What's typed is at the palette's top, the best match first under it; Down and Ctrl-n go to the next, Up and Ctrl-p back.
- The `:` prompt, search and questions are typed on the message row, above the status line, which nothing covers; Tab's matches show in a small popup above the word, the first nearest the line; Up goes on through them and Down back, Down from none chosen starting at the top one shown.

**Editing in the inspector** (decided 17 November 2026, after use): `e` opens the inspector for editing: the piano roll's note, a ramp in a controller's lane, the event list's event, the section strip's section and the Tracks view's quantise settings. Its changes are made at once, to see and hear, and are one undo step. Enter sets a field and stays on it; Tab and Shift-Tab set it and go round the fields and the **[ Keep ]** and **[ Cancel ]** buttons at the panel's bottom right, shown only while editing (in the piano roll in place of New note, which shows only in the notes area while browsing), where Enter presses the button; Ctrl-Enter keeps from any field. Escape puts back what's typed, closes an open list, or with nothing to put back cancels, every change since the inspector opened taken back with nothing left to redo. Up and Down step a field, a choice field's choices too, its list staying closed until Enter or Alt-Down opens it; Enter there chooses and closes it. The panel is tinted while it's being edited; every value is dim but while editing, when those that can be edited are bright and the others stay dim. Closing the window cancels an open edit first. Editing a table's cell in place (the event list's cells, the Tracks, Ports and Metronome tables) is unchanged: Enter sets it and leaves, Escape leaves it, each field its own step.
