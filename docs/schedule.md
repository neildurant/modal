# Schedule

The ongoing plan for Modal, agreed 9 November 2026. This is the source of truth for milestone order and work status; the milestones completed are in [schedule-archive.md](schedule-archive.md). [design.md](design.md) specifies behaviour, [decisions.md](decisions.md) records reasons, and [status.md](status.md) holds the current handoff and validation results.

## Keeping this plan current

Use standard Markdown checkboxes with an explicit state:

- [ ] **To do** — scheduled, not started.
- [ ] **Doing** — actively being worked on; add a short progress or blocker note.
- [x] **Done** — implemented and validated, with any required UI trial accepted. Record evidence in status.md.

Change an item's state when work starts or finishes, and update status.md in the same change. Split large items into reviewable steps before implementation.

Put each sub-step on its own indented checklist line with an explicit **To do**, **Doing** or **Done** state. Keep parent entries short; link to the design and handoff for behaviour, trial history and validation details. Keep a milestone's completed items here until the whole of it is complete, then move it, heading and all, to the end of [schedule-archive.md](schedule-archive.md), and point the links to its heading there. Anything still outstanding, as a manual check, stays here under Outstanding from earlier milestones, so the archive holds nothing to do. Work on one milestone at a time; agree changes to scope or order before recording them here. A milestone is complete when its items are Done and required checks are complete; state outstanding manual checks explicitly. Future items remain To do until work actually starts. Someday maybe items are deliberately unscheduled, not the next tasks in a queue.

## Outstanding from earlier milestones

- [ ] **To do** — 3–6. Finish the outstanding manual desktop checks; the grid renderer, editing views and full grammar are implemented. Linux X11/Wayland checks and Windows mixed-display scaling checks remain; see status.md.

## 13. Composition tools

- [x] **Done** — Voicing transforms on ordinary notes, before the rest of the chord track (moved ahead 10 December 2026, when chords as objects on tracks were first considered; see [decisions.md](decisions.md#voicing-first-10-december-2026)). Invert up and down, drop-2 and drop-3, close and spread, and each chord nearest the one before. See [design.md](design.md#midi-transforms).
    - [x] **Done** — Step 1: the voicings in the core, with tests. Internal. See [status.md](status.md#voicings-in-the-core-10-december-2026).
    - [x] **Done** — Step 2: the `, x C` group and the `:voice-` commands. Accepted on trial 11 December 2026, with the voicing panel asked for. See [status.md](status.md#voicing-keys-10-december-2026).
    - [x] **Done** — Step 2b: the voicing settings panel, `, x C s` and `:voice`, Inversion and Shape heard while playing, spread moved to `o` (asked for and agreed 11 December 2026). Accepted on trial 11 December 2026. See [status.md](status.md#the-voicing-panel-11-december-2026).
    - [x] **Done** — Step 3: nearest to the chord before, a first form of voice-leading: `, x C n`, `:voice-nearest` and a Leading field in the voicing panel (plan agreed 14 December 2026). Accepted on trial 14 December 2026, with Lead renamed Leading. See [status.md](status.md#voicing-nearest-14-december-2026).
    - [x] **Done** — Step 4: grammar, README and the manual. Accepted on review 14 December 2026. See [status.md](status.md#the-voicing-manual-14-december-2026).
- [x] **Done** — Keys and chord objects, as the tools after them read the key and chords (moved here 24 November 2026; design and steps agreed 10 December 2026; paused at step 5 for the voicing transforms; chords made objects on tracks, and the steps from 5 replaced, 14 December 2026). See [design.md](design.md#keys-and-chords), [design.md](design.md#chord-objects) and [decisions.md](decisions.md#chord-objects-14-december-2026).
    - [x] **Done** — Step 1: keys in the core: each section's own or none, kept through section edits, saved with the song, key signatures in MIDI files. Tests. Internal. See [status.md](status.md#keys-in-the-core-10-december-2026).
    - [x] **Done** — Step 2: the key strip, its look chosen from renders with chords in them; `, h k` and `, h d`; keys in the conductor's list. Accepted on trial 10 December 2026. See [status.md](status.md#the-key-strip-10-december-2026).
    - [x] **Done** — Step 3: the song's key filled in where a transform asks for one, and notes and chords spelled to suit the key. Accepted on trial 10 December 2026. See [status.md](status.md#using-the-key-10-december-2026).
    - [x] **Done** — Step 4: chords in the core: a chord as its notes, one table for showing, reading and naming, saved with the song. Tests. Internal. See [status.md](status.md#chords-in-the-core-10-december-2026).
    - [x] **Done** — Step 5: chord objects in the core: in tracks' sections, the notes they play, Leading between them, baking, the song file and MIDI export; the song-wide chords taken out. Tests. Internal. See [status.md](status.md#chord-objects-in-the-core-14-december-2026).
    - [x] **Done** — Step 6: chord objects in the piano roll and playback: drawn framed with their symbols, `, h c`, moving, deleting and yanking, the inspector and panel. Accepted on trial, with changes, 14 December 2026. See [status.md](status.md#chord-objects-in-the-piano-roll-14-december-2026).
    - [x] **Done** — Step 7: chord objects everywhere else: the event list, the arrangement, range operators, transposing, and `, x C` on them; on a chord object, `ac` taking the object itself (`dac`, `yac`, `vac`) and `ic` its notes: `yic` yanks them as plain notes, `vic` selects its span, operators changing notes in place act on the object, and `dic` refuses, pointing to `dac`; off one, `ic` stays the notes struck together, and a note of the track's own at the cursor takes precedence (asked for and agreed on trial, 14 December 2026). Plan agreed 15 December 2026. Accepted on trial 15 December 2026; its manual follows at step 10.
        - [x] **Done** — 7a: the event list: a row for each chord object, its inspector and panel, and the piano roll's keys on it.
        - [x] **Done** — 7b: range operators and objects take chord objects (piano roll, event list, arrangement), the arrangement's shading, and `ac` / `ic`.
        - [x] **Done** — 7c: Transforms: transposing (`, x T` along the key's scale, renaming the chord), retrograde; inverting leaves them alone.
        - [x] **Done** — 7d: `, x C` on chord objects sets their Inversion, Shape and Leading, and its panel.
    - [x] **Done** — Step 8: baking chord objects and finding them in notes played.
        - [x] **Done** — 8a: `, h b` baking chord objects into notes. Accepted on trial 15 December 2026, with the changes below asked for.
        - [x] **Done** — Leading's arrows on chord objects' symbols, before one led and after one it's led from: accepted on trial 15 December 2026.
        - [x] **Done** — Leading turned off for a chord object left first on its track: accepted on trial 15 December 2026.
        - [x] **Done** — `, h c` at the cursor for the default note length, rather than the bar: accepted on trial 15 December 2026.
        - [x] **Done** — `, n n` on a chord object takes its length and velocity as the default note: accepted on trial 15 December 2026.
        - [x] **Done** — `, h c` uses the default note's velocity: accepted on trial 15 December 2026.
        - [x] **Done** — 8b: `, h f` finding chord objects in notes played (design agreed, built and accepted on trial 15 December 2026).
    - [x] **Done** — Step 9: transposing keys with notes: the question, and `, h t`. Accepted on trial 15 December 2026; its manual follows at step 10.
    - [x] **Done** — Step 10: grammar, README and the manual, with a figure of the key strip and chord objects: all of chord objects' manual, steps 6 to 9, written here once settled (agreed 15 December 2026), saying that finding chords goes by rules of thumb and isn't always the best approach. Accepted on review 15 December 2026, with Visual `M` muting chord objects too.
- [x] **Done** — Altered dominants: `7alt` chord objects with chosen tensions (asked for and placed here, after chord objects, 14 December 2026; plan agreed 15 December 2026). See [design.md](design.md#chord-objects).
    - [x] **Done** — Step 1: in the core: the chord and its tensions, transposing, saving, and choosing the tensions nearest the chord before. Tests. Internal.
    - [x] **Done** — Step 2: in the piano roll and event list: the Tensions field, and `, x C t`. Accepted on trial 15 December 2026.
    - [x] **Done** — From that trial: the inspector's fields keep their places as each is edited, and the cursor landing on a chord object plays it. Accepted on trial 16 December 2026.
    - [x] **Done** — Step 3: `, h f` finds them, checked against the passages recorded; then grammar, README and the manual, saying how Leading, which follows, differs from `, x C t`, which chooses once. Accepted on trial 16 December 2026.
- [x] **Done** — Your own chord names, defined by their notes, for showing, reading and finding chords (asked for and placed here 10 December 2026; plan agreed 16 December 2026). See [design.md](design.md#chord-objects).
    - [x] **Done** — Step 1: in the core: the names, matched exactly; the 8 going with the lowest note; a note in two octaves shown, typed and kept along a scale. Tests. Internal, but for those last.
    - [x] **Done** — Step 2: `chordname` in `modalrc`, and everywhere chords are named or typed. Trial.
    - [x] **Done** — Step 3: `, h f` finds them, of three notes or more, as played, before doubled notes are left aside; then the configuration page, grammar and the manual, with the names wanted as examples. Accepted on trial and review 16 December 2026.
- [x] **Done** — Entering phrases: type a phrase in a compact text, as LilyPond writes notes, e.g. `c4 d e f | g2 g`, at a prompt or live in Insert mode, and have it entered at the cursor (plan agreed 16 December 2026, Insert mode brought forward from milestone 14 for it). See [design.md](design.md#entering-phrases).
    - [x] **Done** — Step 1: in the core: reading a phrase into notes, from a start, meter, starting pitch and default note, with mistakes named and placed. Tests. Internal.
    - [x] **Done** — Step 2: `, p` and `:phrase`: entered at the cursor as a put, one undo step, `.` repeating it, the cursor moving on. Trial.
    - [x] **Done** — Step 3: Insert mode on `i`: each note entered and heard as it's typed, Backspace, Escape keeping it as one undo step, `.` repeating it. Trial.
    - [x] **Done** — Step 4: grammar, README and the manual, explaining both. Review.
- [x] **Done** — Chord names in phrases: type names such as Em9 or G/B among a phrase's notes, at `, p` or in Insert mode, so a whole progression goes in at once (direction agreed 17 December 2026, narrowed from chords by name, and the design and plan the same day: quoted names going in as chord objects; see [design.md](design.md#entering-phrases) and [decisions.md](decisions.md#chord-names-in-phrases-17-december-2026)).
    - [x] **Done** — Step 1: in the core: quoted names read into chord objects, their registers, octave marks, ties and mistakes. Tests. Internal.
    - [x] **Done** — Step 2: `, p` and `:phrase` entering them with the notes, refused where `, h c` is. Accepted on trial 17 December 2026.
    - [x] **Done** — Step 3: Insert mode: heard at the closing quote, Backspace a character at a time. Accepted on trial 17 December 2026.
    - [x] **Done** — Step 4: grammar, README and the manual. Accepted on review 17 December 2026.
- [x] **Done** — Refuse a drum map on a track with chord objects, however it would be given one, as chord objects are refused on a track with a drum map (decided 17 December 2026; see [design.md](design.md#chord-objects)). One step, agreed 17 December 2026: the song refusing chord objects on a drum track and a drum map on a track with them, the chooser and `, k B` saying so, and a song file with both read with its chord objects baked. Accepted on trial 17 December 2026.
- [x] **Done** — Editable inversions of performed chords: covered by chord objects, with nothing further to build (agreed 17 December 2026; see [decisions.md](decisions.md#chord-names-in-phrases-17-december-2026)).
- [x] **Done** — Change mode: move a phrase between modes by scale degree, e.g. major to Dorian, or minor to Phrygian. A quick way to recolour a theme. Plan agreed 17 December 2026: `, x M`; see [design.md](design.md#keys-and-chords) and [decisions.md](decisions.md#changing-mode-17-december-2026).
    - [x] **Done** — Step 1: in the core: notes and chord objects mapped from one scale to another by degree (`pitchInMode`, `changeMode`, `chordInMode`, `changeChordObjectMode`); scales of different sizes are refused in step 2. Tests. Internal.
    - [x] **Done** — Step 2: `, x M` and `:mode`, asking for the key and the new scale, chord objects, asking whether to set the song's key too, drum tracks left out. Accepted after trial, 18 December 2026.
    - [x] **Done** — Step 3: grammar, README, configuration and the manual, with a worked example. Accepted on review, 18 December 2026.
- [x] **Done** — Chord substitutions: on a chord object, offer common substitutes to try in place, heard while looping. Plan agreed 18 December 2026: `, h s`; see [design.md](design.md#keys-and-chords) and [decisions.md](decisions.md#chord-substitutions-18-december-2026).
    - [x] **Done** — Step 1: in the core: the substitutes for a chord from its key and the chords either side, with reasons and how each connects (`chordSubstitutes`). Tests. Internal.
    - [x] **Done** — Step 2: `, h s` and `:chord-substitute`: the panel, its list and voicing fields, heard in place. Accepted on trial, 19 December 2026.
    - [x] **Done** — Step 3: grammar, README and the manual, with a worked example. Accepted 19 December 2026.
- [x] **Done** — Percussion tracks: a track setting saying its notes are drums, which the chord-name lane, transposing and the harmony commands leave out (plan agreed 20 December 2026); their manual comes with the chord-name lane's. See [design.md](design.md#keys-and-chords) and [decisions.md](decisions.md#percussion-tracks-and-the-chord-name-lane-planned-20-december-2026).
    - [x] **Done** — Step 1: in the core: the setting, saved with the song, turned on by a first drum map, and chord objects refused by it. Tests. Internal.
    - [x] **Done** — Step 2: the `D` button and `, t u`. Accepted on trial 20 December 2026.
    - [x] **Done** — Step 3: what follows it: the harmony commands, transposing, and the inspector's Chord block. Accepted on trial 20 December 2026.
    - [x] **Done** — From that trial: percussion sets Chase both ways, and `C`, `D` and `T` in the Tracks view, with `, t t`. Accepted on trial 20 December 2026.
    - [x] **Done** — Step 4: `importch10asdrums`. Accepted on trial 20 December 2026.
- [x] **Done** — A chord-name lane: a row showing the cursor's track's chords across the page, e.g. Em9 · · · Cmaj7 · · · D/F# ·, so the harmony of a dense part reads at a glance (plan agreed 20 December 2026; one track's, 21 December 2026). See [design.md](design.md#keys-and-chords).
    - [x] **Done** — Step 1: in the core: one track's chords, by `, h f`'s rules a bar at a time (`core::trackChords`). Tests, and the names printed bar by bar on real songs (`[.chords]`). Internal.
    - [x] **Done** — Step 2: kept for each track, found again only for a track that changes (`core::TrackChordCache`). Tests.
    - [x] **Done** — Step 3: the ruler row, its look chosen from renders (blocks in teal, one chord per bar in the arrangement where they don't fit), and measured on a large song. Accepted on trial, 22 December 2026.
    - [x] **Done** — Step 4: `, T c` and the `chordnames` setting. Accepted on trial, 22 December 2026.
    - [x] **Done** — Step 4a: where the track is cut, and the delay on first showing a long track. Accepted on trial 23 December 2026 ([status.md](status.md#current-handoff)). Each note in the bar of its nearest grid line, each bar found with its neighbours ([decisions.md](decisions.md#where-the-chord-name-lane-cuts-a-track-and-its-rules-to-tune-23-december-2026)); the pedal read once, not for each bar; only the bars an edit changes found again. Measure first.
    - [x] **Done** — Step 4b: tune `, h f`'s rules from the lane's trial: a separate bass, slashes as inversions, the bass as root, a tune dipping below, a new bass under a chord, held notes counting, spelling, chords lacking a third or fifth, a chord struck again voiced differently. Tests from the passages. All accepted on trial, spelling by the section's key last (see [status.md](status.md)). See [decisions.md](decisions.md#where-the-chord-name-lane-cuts-a-track-and-its-rules-to-tune-23-december-2026).
    - [x] **Done** — Step 4c: on a trial branch (`chord-scoring`, kept unmerged), before the manual describes either, chords found by scoring rather than ordered rules: each candidate chord scored at each beat from the notes sounding, by length, loudness, height and place in the beat, with a cost for changing chord and the best path through the beats taken, each choice printable with its scores. Judged against the verdict passages and the lanes of the three recorded songs; kept only if it clearly does better (agreed 26 December 2026). Shelved 27 December 2026: in fourteen fresh bars judged blind the rules were right in ten, scoring in two. See [decisions.md](decisions.md#chords-found-by-scoring-tried-and-shelved-27-december-2026).
    - [x] **Done** — Step 4d: tune the rules where the blind test found them wrong: *Melt* Rhodes 175; F_DAWN piano 155 and choir 164; *Behind The Lines* keys 36. Each as a passage in `chord_verdicts_test.cpp`.
        - [x] **Done** — *Melt* Rhodes 175: last resorts on all the notes struck before one is left out, and `Maj7#11(no3)`. Accepted on trial.
        - [x] **Done** — *Behind The Lines* keys 36: a short stab, the chord before with its top note moved, named with its fourth added, inverted. Accepted on trial.
        - [x] **Done** — F_DAWN piano 155: a short note inside a held chord left out as an ornament. Accepted on trial.
        - [x] **Done** — F_DAWN choir 160–165: `C` over the C held from bar 157, and `Dm7add11/C` over the held C and G. Accepted on trial.
        - [x] **Done** — A brief chord made by one note of the next played early, F_DAWN choir 170 and violin 19 (found on trial, 27 December 2026). Accepted on trial.
    - [x] **Done** — Step 5: grammar, configuration, README, tools.md and the manual, for percussion tracks, `, s k` and quantising chord objects too. Accepted on review 28 December 2026.
- [x] **Done** — A section's key found from its notes, `, s k` (direction agreed 23 December 2026, plan 27 December 2026). See [design.md](design.md#keys-and-chords).
    - [x] **Done** — Step 1: in the core: a section's key where it's clear, and where it changes (`findSectionKey`), with tests, printed for recorded songs by `[.chords]`. Internal.
    - [x] **Done** — Step 2: `, s k` and `:section-key`, on a section or a selection. Its manual comes with the chord-name lane's step 5.
- [x] **Done** — Quantise moving chord objects, `q` and `, x q`, as it moves notes, above all for objects found in a performance (asked for 27 December 2026, plan agreed 28 December 2026). See [design.md](design.md#chord-objects).
    - [x] **Done** — Step 1: in the core: `quantizeChordObjects`, used by playback quantise, Freeze and merging too, Freeze having left chord objects as stored. Internal but for Freeze.
    - [x] **Done** — Step 2: `q` and `, x q` with its preview, and chord objects standing out in a Visual selection, as notes do. Its manual comes with the chord-name lane's step 5.
- [x] **Done** — Time stretch (`, x s`) and note lengths (`, x n`) taking chord objects, and a stretch in the piano roll taking the pedalling (asked for and plan agreed 28 December 2026).
    - [x] **Done** — Step 1: in the core: `stretchChordObjects` and `changeChordObjectLengths`. Tests. Internal.
    - [x] **Done** — Step 2: in the core: pedals stretched with their notes, a pedal left down taking its lift. Tests.
    - [x] **Done** — Step 3: the commands, in the piano roll, event list and arrangement. Accepted on trial 28 December 2026.
    - [x] **Done** — Step 4: design, decisions, grammar, README and the manual. Accepted on review 28 December 2026.
- [x] **Done** — Ghost notes, with remembered per-track choices (brought forward from milestone 15, 18 December 2026; plan agreed 28 December 2026). See [design.md](design.md#views).
    - [x] **Done** — Step 1: in the core: each track's ghosts, and how percussion shows among them, saved with the song and kept through copying and deleting tracks. Tests. Internal.
    - [x] **Done** — Step 2: drawing them, the look chosen from renders, and `]g` / `[g`. Accepted on trial 28 December 2026.
    - [x] **Done** — Step 2b: notes above and below the rows in view, the track's own and ghosts', marked at the top and bottom edges of the notes (asked for on step 2's trial, 28 December 2026). The look chosen from renders. Accepted on trial 28 December 2026.
    - [x] **Done** — Step 3: the `, g` list and `, T G`. Accepted on trial 28 December 2026.
    - [x] **Done** — Step 4: the percussion band, its look chosen from renders, and `b` in the list. Accepted on trial 28 December 2026.
    - [x] **Done** — Step 4b: how many drums the band shows as a setting, `ghostdrums` (asked for on step 4's trial). Accepted on trial 29 December 2026.
    - [x] **Done** — Step 5: a settings draft showing the notes a transform takes away (Split's) as ghosts where they were, so a draft that empties the view isn't disconcerting (asked for on trial, 4 December 2026). Accepted on trial 29 December 2026.
    - [x] **Done** — Step 5b: a settings panel for Filter, `, x f`, showing the notes it deletes as ghosts (agreed 29 December 2026). See [design.md](design.md#midi-transforms).
        - [x] **Done** — Notes: pitch, velocity, length and key. Accepted on trial 29 December 2026.
        - [x] **Done** — Controllers and pitch bend. Accepted on trial 29 December 2026.
    - [x] **Done** — Step 6: grammar, README and the manual, notes out of view and Filter's panel included. Accepted on review 29 December 2026.
- [x] **Done** — Split piano-roll panes synchronised in time, with independent pitch scrolling (brought forward from milestone 15, 18 December 2026; plan agreed 29 December 2026). See [design.md](design.md#views), Split view.
    - [x] **Done** — Step 1: the workspace holding a list of piano rolls, and naming views by kind rather than by pointer; renders identical before and after. Internal.
    - [x] **Done** — Step 2: the look, chosen from renders: title line, divider, focus, a dimmed selection, two and three panes.
    - [x] **Done** — Step 3: the track chooser, `Ctrl-w t`. Accepted on trial 29 December 2026.
    - [x] **Done** — Step 4: splitting, closing, moving and going round, with shared time, playback, selections, undo and jumps, and the least height; and a `, w` leader group for the pane commands, `Ctrl-w t`'s included. Accepted on trial 29 December 2026.
    - [x] **Done** — Step 5: changing heights, evening them, and windows too short for them all, their keys in `, w` too. Accepted on trial 29 December 2026.
    - [x] **Done** — Step 6: design, decisions, grammar, README and the manual, with a figure. Accepted on review 29 December 2026.
- [x] **Done** — Song-format compatibility policy between versions, and how the format is versioned (brought forward from milestone 16, 18 December 2026). Accepted on trial 30 December 2026. See design.md's [Versions of the format](design.md#file-formats).
- [x] **Done** — Pasting and copying text in every line typed into, `Ctrl-v` and `Ctrl-c` (asked for and plan agreed 30 December 2026). See [design.md](design.md#customisation).
    - [x] **Done** — Step 1: the keys. Accepted on trial 30 December 2026.
    - [x] **Done** — Step 2: README and the manual, with the leading range's. Accepted on review 30 December 2026.
- [x] **Done** — Voice-leading: take a sequence of chords, or chord-track symbols, and re-voice them so each moves as little as possible to the next, within a range you set. Leading `nearest` and `, x C n` do the first part already; what was left is the range, a setting of the track (plan agreed 30 December 2026). See [design.md](design.md#midi-transforms).
    - [x] **Done** — Step 1: in the core: the range, saved with the song in format 4, and followed by led chord objects and chords of notes. Tests. Internal.
    - [x] **Done** — Step 2: `, t v` and `:voice-leading-range`. Accepted on trial 30 December 2026.
    - [x] **Done** — Step 3: grammar, README and the manual. Accepted on review 30 December 2026.
- [x] **Done** — Pedalling that follows chord changes: re-pedalling by harmony, the live version dropped after trial (31 December 2026). See [design.md](design.md#midi-transforms) and [decisions.md](decisions.md#re-pedalling-by-harmony-and-live-pedalling-dropped-31-december-2026).
    - [x] **Done** — Step 1: in the core: where the harmony changes (`harmonyChanges`), compared with pedalling as played. Tests. Internal.
    - [x] **Done** — Step 2: Follow, `struck` or `harmony`, in `, x P r`. Accepted on trial 31 December 2026.
    - [x] **Done** — Step 3: grammar, README and the manual. Accepted on review 31 December 2026.
- [x] **Done** — Polyrhythm spans: fill a range with n evenly spaced notes against the bar, e.g. 5 against 4 or 7 over two bars, as a starting rhythm (plan agreed 2 January 2027). See [design.md](design.md#midi-transforms) and [decisions.md](decisions.md#polyrhythm-spans-2-january-2027).
    - [x] **Done** — Step 1: in the core: the notes, over the range, each bar or each beat (`polyrhythmNotes`). Tests. Internal.
    - [x] **Done** — Step 2: `, x p` and `:polyrhythm`, with the settings panel, on empty ranges too. Accepted on trial 2 January 2027.
    - [x] **Done** — Step 3: grammar, README and the manual, with a worked example. Accepted on review 2 January 2027.
- [ ] **To do** — Transpose by relative intervals: (+m3, +5, −M2) in place of chromatic intervals.

## 14. Step entry and remaining input features

- [ ] **To do** — Detailed per-input channel, message-type and range filtering.
- [ ] **To do** — MIDI keyboard step entry: notes, chords, rests, ties and cursor advancement.
- [ ] **To do** — Computer-keyboard step entry: `c` as change followed by entry, and Insert mode's other keys (Insert mode itself, typing phrases, brought forward to milestone 13, 16 December 2026).
- [ ] **To do** — Drum entry on percussion tracks: a key toggling a hit of one grid step at the cursor (suggested 20 December 2026).
- [ ] **To do** — Playable computer keyboard, with note-off on key release.

Build on milestone 8's input and monitoring. Settle the Insert-mode palette/step-entry keys before binding them.

## 15. Views and section navigation

- [ ] **To do** — Open selected arrangement tracks as one editable track plus ghosts.
- [ ] **To do** — Extract the piano roll's controller lane before adding simultaneous lanes. See the [maintainability review](status.md#maintainability-review-30-november-2026). The lane reading and writing through a source comes first, in tempo shaping (milestone 12).
    - [ ] **To do** — Extract lane drawing with explicit inputs. Compare offscreen renders before and after. The drawing of values (held line, stems, dots) brought forward to tempo shaping's step 3d-1 (milestone 12), for the tempo strip (9 December 2026); ramps, pedal regions, the join's labels and the velocity lane remain.
    - [ ] **To do** — Review the ownership boundary for lane editing and ramp drafts against the shared cursor, selection, edit target, undo and playback.
    - [ ] **To do** — Extract ramp draft state and lifecycle. Validate keep, cancel and audition.
    - [ ] **To do** — Extract lane value and event editing. Validate cursor, selection and undo.
    - [ ] **To do** — Extract pedal and ramp command handling. Validate each path before adding simultaneous lanes.
- [ ] **To do** — Several controller lanes displayed simultaneously. (The tempo lane moved to tempo shaping in milestone 12, 8 December 2026.)
- [ ] **To do** — Outline view sharing the section strip's editing operations.
- [ ] **To do** — Section cueing, cue slots and queued jumps, available from existing views as well as the outline.
- [ ] **To do** — Section recolouring and remaining section-length commands.
- [ ] **To do** — Broader search across arrangement tracks.
- [ ] **To do** — Hand-picked note selections.
- [ ] **To do** — Drum hits drawn as symbols, such as diamonds, on percussion tracks, a drum's length rarely mattering (suggested 20 December 2026).
- [ ] **To do** — Remaining pitch-navigation commands: next sounding note above/below and direct pitch jumps.

Resolve the related [design questions](design.md#to-decide) before implementation. Cueing follows the transport work and can be delivered independently of the outline.

## 16. Daily-use polish and version-1 completion

- [ ] **To do** — Configurable status bar and inspector.
- [ ] **To do** — Per-view column visibility and ordering.
- [ ] **To do** — Song-tempo controls with an explicit relationship to the conductor.
- [ ] **To do** — Port aliases and reusable instrument/program-name tables.
- [ ] **To do** — MIDI-device connection/disconnection during a session.
- [ ] **To do** — Windows MIDI Services and owned Windows ports, subject to backend feasibility.
- [ ] **To do** — Consolidate command applicability before adding another invocation path. See the [maintainability review](status.md#maintainability-review-30-november-2026).
    - [ ] **To do** — Review existing applicability and refusal paths. Record intentional differences and agree the first command family to migrate.
    - [ ] **To do** — Migrate one command family. Compare keys, palette, prompt and macro behaviour before widening the change.
    - [ ] **To do** — Review the first migration before moving remaining duplicated policy in small groups.
- [ ] **To do** — Hideable conventional menu bar, using registry commands and their current bindings.
- [ ] **To do** — MIDI-export marker options, including labels as markers for programs that ignore cue points.
- [ ] **To do** — Remaining settings, performance review and necessary improvements.
- [ ] **To do** — Documentation, command reference and configuration examples.
- [ ] **To do** — The program's icon on Linux: for its window, on X11 and Wayland, and in the desktop's menus, as Windows has it (asked for 31 December 2026). See [decisions.md](decisions.md#the-icon-31-december-2026).
- [ ] **To do** — Complete outstanding desktop and hardware validation.

The version-1 completion point is here. Backups are earlier, in milestone 10. Reliability fixes land when needed. Review command-line polling and separation of specification from historical notes during polish.

## 17. Timing, harmony and musical tools

- [ ] **To do** — Arbitrary and nested tuplets.
- [ ] **To do** — Euclidean rhythm generation.
- [ ] **To do** — Humanising and accents by drum, e.g. hi-hats looser than the kick (suggested 20 December 2026).
- [x] **Done** — Existing time-stretch transform with ratio/percentage input, delivered with the full grammar.
- [ ] **To do** — Extend time stretching/compression with a target length in beats or bars; settle range and ripple semantics before implementation.
- [ ] **To do** — Half-speed recording, independently usable before free-time tempo fitting.
- [ ] **To do** — Free-time recording, then fitting a tempo map and bar lines. One way to fit it, Sequencer Plus Gold's Tap-Tempo: play the track back and tap a note on each beat, the tempo map following the taps; it also locks onto music recorded without a click.
- [ ] **To do** — Release velocity tools: setting and adjusting note-off velocities over a range, as `^` does note-on velocities (Sequencer Plus Gold's Set-NoteOff and Adjust-NoteOff).
- [ ] **To do** — Splitting by more than pitch: by velocity, duration, whether on or off the grid, and every nth note (Sequencer Plus Gold's Modulus); and, going beyond it (its Pitch Map does one note at a time, as remap does), a pitch map remapping many pitches at once as a table. How it does these is in design.md, Feature notes.
- [ ] **To do** — Negative harmony: mirror a passage around the key's axis, turning major-sounding harmony into its minor mirror image. Related to the existing invert, but harmonically aware. (Moved from milestone 13, 18 December 2026, to come back to later.)
- [ ] **To do** — Scale lock and a semitone motion that ignores it, after the chord/key track; off on percussion tracks.
- [ ] **To do** — Track-wide ripple editing.

## 18. Takes, alternatives and reusable material

- [ ] **To do** — Section alternatives, auditionable in place.
- [ ] **To do** — Persistent musical notebook: named/tagged fragments with source date, song, section, key, tempo and meter.
- [ ] **To do** — Yank or record into the notebook; search by name, tag or source, audition and put fragments into songs.
- [ ] **To do** — Reusable snippets/templates, using fragment metadata such as key and length.
- [ ] **To do** — Optional fitting to the destination key and timing, using milestone 15's foundations.
- [ ] **To do** — Undo tree.

Notebook design details and open questions are in [design.md](design.md#feature-notes). It does not require retrospective capture.

## 19. Alternative song structures and views

Each is a substantial, separately reviewed step:

- [ ] **To do** — Independent track loops.
- [ ] **To do** — Song playlist mode using ordinary section references, without linked sections or patterns.
- [ ] **To do** — Tracker view, beginning with the existing linear song model; settle off-grid notes, lengths and chords before implementation.
- [ ] **To do** — MusicXML export, using the meter and harmonic metadata established earlier.

## 20. Sound hosting and configuration tools

- [ ] **To do** — In-process VST3/CLAP hosting, with a separate design review for audio and real-time architecture.
- [ ] **To do** — Theme editor.
- [ ] **To do** — Shareable configuration packs.

## Engineering work as needed

These support the milestones rather than forming a separate feature milestone. Start them when the related feature or a measurement justifies the work.

- [ ] **To do** — Capture open-song view state as typed values. Take this up with the next change to song switching or saved view state, or review its scope in milestone 16. See the [maintainability review](status.md#maintainability-review-30-november-2026).
    - [ ] **To do** — Inventory what each view and the navigation history retain. Add switch-away-and-back coverage before changing ownership.
    - [ ] **To do** — Introduce typed capture and restore one view at a time, with the existing switch path still in use.
    - [ ] **To do** — Review and migrate song switching to typed state, then remove the live view transfer. Validate cross-song navigation and playback.

- [x] **Done** — Extract status-bar presentation from Workspace into an independent UI component supplied with a value snapshot. Preserve indicators, styling and width priorities; add direct tests and retain Workspace integration coverage. All six Linux configurations pass; publication before the visual trial was explicitly requested 16 November 2026. The deferred visual trial was accepted 17 November 2026. See status.md.

- [x] **Done** — Extract recording-session lifecycle ownership before multiple-song support: one owner for the pending take, preview, recorded-track guard and undo commit; file commands and window closing consult that session. Preserve the current recording and stop-first behaviour. Implemented with fake-clock and Workspace coverage; all six Linux configurations pass and the practical UI trial was accepted 16 November 2026. See status.md.
- [x] **Done** — Extract pedal-region queries and editing rules into core, preserving behaviour. All six Linux configurations pass and the UI trial was accepted 16 November 2026; see [status.md](status.md).
    - [x] **Done** — Step 1: shared region descriptions and queries.
    - [x] **Done** — Step 2: editing operations with whole-batch validation and typed refusals. The view retains keys, grid/nudge destinations, selection, undo and rendering.
- [x] **Done** — Four fixes from the 16 November 2026 review, with regressions, all six Linux configurations passing and the UI trial accepted 16 November 2026. See [status.md](status.md).
    - [x] **Done** — Pending-take file safety, including delayed open-dialog handling.
    - [x] **Done** — Recording across live tempo edits.
    - [x] **Done** — Selected pedal-region collision handling.
    - [x] **Done** — Playback completion attributed to the correct session.
- [x] **Done** — Shared inspector editing across views; accepted on trial and published 17 November 2026. See [status.md](status.md) and [design.md](design.md) (Editing in the inspector).
    - [x] **Done** — Shared `InspectorEditor` and drawing for keys, buttons, choice lists, tint and dimming; each view keeps its own fields and setting rules.
    - [x] **Done** — Manual explanation and links from the affected views, delivered with the ramps' manual and accepted 18 November 2026.
- [ ] **To do** — Resolve blocking Windows SysEx delivery if needed for input/recording.
- [ ] **To do** — Measure large-song edits and playback-plan rebuilds with milestone 10; optimise only where warranted.
- [ ] **To do** — Improve note-off scheduling if density measurements justify it.
- [x] **Done** — Faster tests and builds: commands found through an index, keymaps made once and when needed, the two slowest tests split by place, six compile and test jobs locally and four test jobs in CI, Windows Debug and Release in separate CI jobs. See [decisions.md](decisions.md#test-and-build-speed-30-november-2026) and [status.md](status.md).
- [ ] **To do** — Review whether every test still serves: near-duplicates left by the take model's changes, and tests of behaviour since replaced. Remove only what no longer serves.
- [ ] **To do** — Separate test executables when build/test costs warrant it.
- [ ] **To do** — Reduce command-line polling where useful during polish.
- [ ] **To do** — Further separate current specification from historical decisions during polish.

## Someday maybe — unscheduled

No milestone or implementation commitment. Keep these unchecked unless they are explicitly promoted into the schedule.

- [ ] **Unscheduled** — A piano-roll key to scroll vertically so that as many of the current bar's notes as possible are in view (suggested 26 December 2026), as a chord is often half off the top on arriving at a bar.
- [ ] **Unscheduled** — Punch recording within a loop (suggested 25 November 2026): with a punch range inside an armed loop, `R` records only the punch range on each pass, to retake a fill while hearing the bars around it.
- [ ] **Unscheduled** — Adjust transforms by ear while a selection loops, with transform presets and palette support where needed (deferred 24 November 2026). See [design.md](design.md#midi-transforms).
- [ ] **Unscheduled** — Editable groove regions. Adjust swing or follow the timing and accents of a recorded phrase over a range, then bake the resulting note timing and velocities.
- [ ] **Unscheduled** — Chord-driven parts. Let a bass figure or arpeggio follow the chord track while adjusting its rhythm, register and voicing, then bake it into notes.
- [ ] **Unscheduled** — Editable rhythm patterns. Adjust the number and placement of hits, phase and accents over a span, then bake the pattern into notes.
- [ ] **Unscheduled** — Saved sessions (suggested 20 November 2026): reopen a set of songs together, each at the view and place it was left, across program runs.
- [ ] **Unscheduled** — View snapshots (suggested 20 November 2026): save how a song is being looked at (view, places, zoom, folds) and restore it later, without changing the music. Shares a value-type capture of each view's place with saved sessions; song switching could then use the same capture.
- [ ] **Unscheduled** — A paste-history panel while swapping (suggested 23 November 2026): straight after a put, a few lines above the message row list the paste history, newest first, the copy in the song highlighted; `[p` and `]p` move the highlight, and the next other key closes it. A new kind of panel, as `:registers`' listing closes on the next key.
- [ ] **Unscheduled** — Playback drum-map translation (kept unscheduled 19 November 2026): suggest source-to-destination drum pitches from names and aliases, review ambiguous/unmatched guesses, and apply an accepted mapping at playback while preserving written notes. Playback/audition/export details need a separate design before implementation.
- [ ] **Unscheduled** — Copying tempo changes (suggested 8 December 2026): a Visual selection of tempo changes in the tempo lane, yanked and put elsewhere in the song, as a passage's tempo shaping is reused. Needs the register to hold the conductor's tempo, not only tracks' events; until then the tempo lane's `x` deletes without the register, and `d`, `y`, `p` and `M` are refused there.
- [ ] **Unscheduled** — A phrase length lasting to the bar line (suggested 17 December 2026), for whole bars in meters no one length fills, as `"C"1~ "C"4` is a bar of 5/4; LilyPond writes `1*5/4`. Making `|` lengthen the note before it to the bar line would do much the same, but would stop `|` catching mistyped lengths.
- [ ] **Unscheduled** — Musical search/replace by interval or rhythm pattern.
- [ ] **Unscheduled** — Linked variations and linked sections.
- [ ] **Unscheduled** — Retrospective capture.
- [ ] **Unscheduled** — Polytempo.
- [ ] **Unscheduled** — Arranging checks.
- [ ] **Unscheduled** — Text lanes.
- [ ] **Unscheduled** — Live rig mode and setlists.
- [ ] **Unscheduled** — Patterns/phrases.
- [ ] **Unscheduled** — MIDI learn.
- [ ] **Unscheduled** — MIDI clock input and MTC.
- [ ] **Unscheduled** — MIDI clock output and transport/sync settings; removed from version-1 scope.
- [ ] **Unscheduled** — MIDI 2.0.
- [ ] **Unscheduled** — Lua scripting and scripted transforms.
- [ ] **Unscheduled** — SPG song import.
- [ ] **Unscheduled** — macOS support; retain the existing portability practices.
- [ ] **Unscheduled** — Closer track buttons in the arrangement: M, S, A and K nearer together, to give the timeline back some width (suggested 29 November 2026, after the `K` column began showing on most songs; not needed yet).
