# Schedule

The ongoing plan for Modal, agreed 9 November 2026. This is the source of truth for milestone order and work status. [design.md](design.md) specifies behaviour, [decisions.md](decisions.md) records reasons, and [status.md](status.md) holds the current handoff and validation results.

## Keeping this plan current

Use standard Markdown checkboxes with an explicit state:

- [ ] **To do** — scheduled, not started.
- [ ] **Doing** — actively being worked on; add a short progress or blocker note.
- [x] **Done** — implemented and validated, with any required UI trial accepted. Record evidence in status.md.

Change an item's state when work starts or finishes, and update status.md in the same change. Split large items into reviewable steps before implementation.

Put each sub-step on its own indented checklist line with an explicit **To do**, **Doing** or **Done** state. Keep parent entries short; link to the design and handoff for behaviour, trial history and validation details. Keep completed items here as history. Work on one milestone at a time; agree changes to scope or order before recording them here. A milestone is complete when its items are Done and required checks are complete; state outstanding manual checks explicitly. Future items remain To do until work actually starts. Someday maybe items are deliberately unscheduled, not the next tasks in a queue.

## User manual

The user manual is being brought forward from milestone 14, agreed 16 November 2026, initially on the `user-manual` branch. The full draft was accepted 16 November 2026; further manual work takes place on `main` alongside application development.

- [x] **Done** — Publication prototype and revised samples accepted 16 November 2026. One Quarto source builds offline HTML and PDF with the agreed visual style, explanatory tone, example song and labelled offscreen illustrations. Validation evidence is in status.md.
- [x] **Done** — Initial full draft written and validated 16 November 2026: ten explanatory chapters and three appendices, with generated settings/transform references and ten reproducible figures. Full-draft review feedback on arrows/directions, section scope, commands/bindings, search paragraphs, independent letter names and native-file wording is applied and validated. Revised PDF/HTML accepted 16 November 2026; see status.md.
- [x] **Done** — Working procedures and regular upkeep added 16 November 2026: update the manual by user-visible feature completion, permit explicit related-commit follow-ups, review at milestone boundaries, check registry reference drift in normal tests, and build both formats in a dedicated CI workflow. Local builds/checks pass; the first hosted CI run is pending publication on `main`, recorded in status.md.

## Completed foundations

- [x] **Done** — 1. Engine and MIDI layer; timing measured on Linux and Windows.
- [x] **Done** — 2. Recording engine and command-line recorder; measured on Linux and Windows.
- [ ] **To do** — 3–6. Finish the outstanding manual desktop checks; the grid renderer, editing views and full grammar are implemented. Linux X11/Wayland checks and Windows mixed-display scaling checks remain; see status.md.
- [x] **Done** — 7. Tracks view: settings, whole-track copying, musical offsets and timing inspector, bank/program setup, track reordering, playback quantise and Freeze. UI trials accepted.

## 8. Basic GUI recording

First make it possible to record new material in Modal for daily use. Reuse the measured engine and recorder; step entry, loops and take management follow later.

- [x] **Done** — Fix input replacement so held Thru notes/pedals are released and the engine acknowledges reset before IDs are reused; all six Linux configurations pass and the functional trial was accepted on 10 November 2026.

- [x] **Done** — Step 8.1: GUI MIDI input and the machine's input-port selection, independent track arming, per-track Thru while stopped or playing, and Arm/Thru buttons in Tracks. Tried and published; validation is in status.md.
- [x] **Done** — Before 8.2: fix moved Visual selections, including off-grid snapping and separate undo steps for separate selections; all six Linux configurations pass, and the real-window trials were accepted on 10 November 2026.
- [x] **Done** — Before 8.2: extract input-port ownership, ID mapping and asynchronous reset into a component tested with fake ports; six focused tests and GCC/Clang Debug pass.
- [x] **Done** — Before 8.2: bound and fairly schedule engine input processing, preserve SysEx/recording stamps and keep collecting until the backlog is drained; all six Linux configurations pass.
- [x] **Done** — Step 8.2: each track's input selection and Input column, input activity/last-note display, and the machine-wide Thru control. Behaviour is agreed in [design.md](design.md#per-track-input-and-monitoring); all six Linux configurations pass; trial accepted and publication authorised on 10 November 2026; the hardware checks deferred then were done on Windows on 10 November 2026 (see status.md).
- [x] **Done** — Ports and aliases before linear recording; all three steps accepted on trial and published 11 November 2026. See [design.md](design.md#ports) and [status.md](status.md) for behaviour, trial refinements and the Linux port-name diagnosis.
    - [x] **Done** — Step 1: per-machine `ports` file, aliases, enabled ports and name resolution; remove the `inputs` and `port` settings without migration.
    - [x] **Done** — Step 2: Ports view, editing and following ports as they come and go; accepted after reworking defaults, On/Default columns and text fields.
    - [x] **Done** — Step 3: Tracks choosers by alias, clear Default/All and unavailable-port states, and Output/Input headings; accepted with `gm` opening Ports and unusable defaults warned of.
    - [x] **Done** — Resolve duplicate Linux MIDI port names, guard against virtual-port Thru feedback and refuse unmatched `inputs` at the prompt.
- [x] **Done** — Small fixes from the 8.2 hardware trial; accepted and published 11 November 2026. See [status.md](status.md).
    - [x] **Done** — Fixed-width `In` light showing the channel and last message other than note-off, so the status line stays still.
    - [x] **Done** — Complete setting values containing spaces in quotes.
    - [x] **Done** — Refuse `write-config FILE!`, explaining that overwrite is `:write-config! FILE`.

Start loopMIDI before Modal and a plugin host: Modal keeps the port it first opened.

- [x] **Done** — Accepted on trial and published 11 November 2026: `R` records from the marker after the count-in, clicking on the song's metronome port or the default output, Space stops, the take one undo step growing the song as needed; `, r m` replace or overdub; `● REC` / `● ODUB` and `Armed 2 Replace` in the status line. Linear recording into armed tracks, replace or overdub, starting at the chosen record position and continuing beyond the song's end; clear recording state in the transport/status line.
- [x] **Done** — Accepted after a second trial and published 11 November 2026, with the changes from the first: drop-down lists, Test buttons, count-in and pre-roll as a number and Bars/Beats, digits starting to type. `, m` keys, `:countin` and `:preroll`, the Metronome page, `● COUNT` / `● PRE` / `● REC` at one width, and the count-in and `No click` in the status line. GUI metronome controls, count-in and pre-roll; distinguish playback start from recording start.
- [x] **Done** — Accepted on trial and published 12 November 2026: the take shown as it's played, and edits to recorded tracks refused while recording. Held notes and pedals ending at the stop, and the pass as one undo step with the song growing, were already done with linear recording. Finish held notes and pedals correctly; show recorded material immediately; one pass, including song extension, is one undo step.
- [x] **Done** — Accepted on trial and published 12 November 2026. In replace mode, silence the tracks being recorded from the record point, as replace will leave them (agreed 12 November 2026; design.md, Recording in the GUI).
- [x] **Done** — Accepted on a second trial and published 12 November 2026, with a 150 ms minimum. Audition notes in the piano roll as the cursor lands on them, and as one is added or moved to a new pitch; the `audition` setting with `, T a`, grid-advance moving to `, T g` (agreed 12 November 2026).
- [x] **Done** — Status line arranged into fixed zones and panels; each step rendered, tried and published 12 November 2026. See [design.md](design.md), [decisions.md](decisions.md) and [status.md](status.md).
    - [x] **Done** — Step 1: theme roles and fixed-position dim/lit indicators on the right, with the click in the settings' blue.
    - [x] **Done** — Step 2: permanent message row above the status line for messages, hints, state, pending keys, search and the `:` prompt.
    - [x] **Done** — Step 3: panels on the left, the transport's state block and chips, and the piano roll's grid in its top bar; accepted on the second trial.
    - [x] **Done** — Step 4: agreed priorities when the window narrows.
- [x] **Done** — Accepted on trial and published 12 November 2026, ARM kept red. Complete unavailable-input and input-overflow handling for recording, building on the existing input-loss warning and safe stop/panic.
- [x] **Done** — Save the remaining track and song recording settings. Found already saved, 12 November 2026: the split between song and machine recorded in design.md, with no change needed.
- [x] **Done** — Accepted on trial and published 12 November 2026. Layout tweaks after use (agreed 12 November 2026): the status line's indicator groups further apart; the Tracks view's gap after the buttons wider and between Input and Output narrower; the Ports inspector's port and state first and About last, as wide on every row; the Metronome page spread out by group, its boxes lined up, velocities labelled and Test buttons as chips.
- [x] **Done** — Tests added and published 12 November 2026; the hardware checklist passed on Windows and Linux 13 November 2026 (status.md, Recording: coverage and hardware trials); two fixes found alongside it accepted on trial and published 13 November 2026. Automated coverage and real MIDI trials for the remaining recording features; preserve measured results in status.md.
- [x] **Done** — Rebarring and track meters, brought forward after milestone 8 for a composition in progress; all three steps accepted on trial and published 13 November 2026. See [design.md](design.md) (Inserting a meter and rebarring) and [status.md](status.md).
    - [x] **Done** — Step 1: insert a meter and rebar the song's meter over a `v` range, keeping notes at their times.
    - [x] **Done** — Step 2: rebar selected tracks with `Ctrl-v` or `V`, the shown track in piano roll/event list, and restore following with `:meter follow` (`, s f`).
    - [x] **Done** — Step 3: tint arrangement bars with their own track meter, toggle with `, T b`, show `own` after the meter and track meters in the piano-roll ruler.
- [x] **Done** — Accepted on trial 13 November 2026: `, t a` and `, t i` add tracks after or before the cursor's, `, t d` deletes and `, t r` renames (agreed 13 November 2026). After milestone 8, next: adding tracks, which until now needed a track copied, put and emptied (asked for 13 November 2026; `, t a` kept for it).
- [x] **Done** — Accepted on trial and published 14 November 2026, with the track rows shaded across the names and bars in place of the line after the names: the arrangement shows Mute, Solo and Arm from the Tracks view's shared columns, its header widening for them with names kept at 14; `M`, `S` and `A` on `V` or `Ctrl-v` tracks there; `A` arms, the Arm button showing `A`, and `R` while recording the track. After milestone 8, then: Mute, Solo and Arm buttons beside the arrangement's track names, the Tracks view's own columns with the same keys and meaning (agreed 12 November 2026; design.md, Shared columns, future configuration).
The input foundation precedes step entry and loops. Behaviour and unresolved recording choices are in [design.md](design.md#input-and-recording) and [To decide](design.md#to-decide). Related engineering work is listed below.

## 9. Controllers, drums and folding

Completed 19 November 2026. See [status.md](status.md#guided-event-insertion-19-november-2026) for the final validation.

- [x] **Done** — Editable velocity, controller, pitch bend and aftertouch lanes; all steps accepted on trial and published by 15 November 2026. See [design.md](design.md) (Editing in the lane) and [status.md](status.md).
    - [x] **Done** — Step 1: velocity lane navigation, value editing, chords fanned out, time selections and value boxes; accepted on the fifth trial.
    - [x] **Done** — Step 1b: chords as a whole with `gk` / `gj`, the inspector's range and `^ic`, including chord names in the inspector.
    - [x] **Done** — Step 2a: choose and navigate CC, pitch bend and aftertouch lanes, draw their events, change values and select; include cursor and nudge refinements from trial.
    - [x] **Done** — Step 2b: add, delete and move lane events; accepted on the second trial with held-value prompts and selection/box refinements.
    - [x] **Done** — Step 3: search highlighting in the lane, built with the lanes and confirmed by tests and trial.
- [x] **Done** — A taller controller lane for precise work (asked for 14 November 2026): `, c h` steps the track's lane from three rows to a quarter of the view, half, and back, saved with the track; accepted on trial 17 November 2026.
- [x] **Done** — Switch-controller regions for sustain, sostenuto, soft pedal and similar controllers, preserving imported half-pedal values. See [design.md](design.md) (Pedals in the lane and the notes) and [status.md](status.md); further ideas remain in Feature notes.
    - [x] **Done** — Part 1: draw regions, toggle values with `, c v`, navigate regions, inspect them and show sustain tails and tint; accepted and published 15 November 2026.
    - [x] **Done** — Part 2: edit regions with the familiar note keys; accepted on the second trial and published 16 November 2026, with grid-step `h` / `l` and value boxes refused among regions.
- [x] **Done** — Program-change event markers in the piano-roll ruler, delivered with bank/program setup; validation and the accepted trial are recorded in status.md.
- [x] **Done** — Thin keeps resets to 0 (asked for 16 November 2026, after Sequencer Plus Gold's): never removing a controller's, pitch bend's or aftertouch's event of 0 (or pitch bend's centre), so a reset survives thinning, as well as each gesture's first and last. Implemented with core/Workspace regressions; all six Linux configurations pass and the modulation trial was accepted 17 November 2026. See status.md.
- [x] **Done** — Controller ramps and shaping. Agreed behaviour is in [design.md](design.md) (Controller ramps; Shaping controller values), reasons in [decisions.md](decisions.md), and validation in [status.md](status.md).
    - [x] **Done** — Editable ramps; designed, built, tried and published 17–18 November 2026.
        - [x] **Done** — Step 1: persistent ramp definitions, source events, materialised playback events, validation and native-file storage.
        - [x] **Done** — Step 2: lane drawing and inspector editing with visual/audible preview; accepted after the trial refinements.
        - [x] **Done** — Step 3: timing keys, delete/yank/paste, recording taking precedence, protected points in transforms and clear structural refusals.
        - [x] **Done** — Step 4: manual chapter, worked example, illustration and key/reference updates; accepted on reading 18 November 2026.
        - [x] **Done** — Follow-up: mark and protect ramp points in the event list; accepted on trial 18 November 2026.
    - [x] **Done** — Shape existing controller values; designed 18 November 2026, each step tried before the next; completed 19 November 2026.
        - [x] **Done** — Step 1: scale, limit, invert and their commands/keys; accepted on trial and published 18 November 2026, with local Linux checks and hosted Linux/Windows CI passing.
        - [x] **Done** — Step 2: smooth and remove repeated values; accepted on trial and published 18 November 2026. See [status.md](status.md) for validation.
            - [x] **Done** — Core smoothing and exact-repeat removal, with multi-PPQN regressions and conservative context after reset/program/SysEx messages.
            - [x] **Done** — Commands, keys, lane/all defaults and Workspace regressions; functional trial accepted 18 November 2026.
            - [x] **Done** — Manual explanations, key/transform references, HTML/PDF builds and PDF review.
            - [x] **Done** — All six Linux configurations pass; application rebuilt for the local trial.
            - [x] **Done** — Functional trial accepted and published 18 November 2026, including repeated smoothing with `.` around a protected ramp; hosted CI passes.
        - [x] **Done** — Step 3: program remapping and controller retrograde; design and implementation plan approved 18 November 2026. See [status.md](status.md).
            - [x] **Done** — Program-change remapping implemented with regressions; clearer prompts accepted on trial.
            - [x] **Done** — Held-contour retrograde implemented; its event-selection span fixed and accepted on trial.
            - [x] **Done** — Lane timing targets and shared ramp ownership guards; `t` / `T` / `:stretch` in a lane (notes untouched) and the active-ramp refusal accepted on trial 19 November 2026.
            - [x] **Done** — Regressions, manual/reference updates, HTML/PDF builds and PDF review; all six Linux configurations pass and the application is rebuilt for trial.
            - [x] **Done** — Event-selection retrograde span: the last value lasts the gap before it, capped by the next event and bar end (revised after a second trial); accepted on trial. See [status.md](status.md).
            - [x] **Done** — Retrograde on `, c x` and `, x x`, `, x R` dropped (agreed 18 November 2026); accepted on trial.
            - [x] **Done** — Remap asks Type, From and To, mapping within one type; accepted on trial 19 November 2026, with its no-notes and ramp-message corrections.
            - [x] **Done** — Follow-up regressions, manual/reference updates and trials; Windows Debug and WSL Clang Debug pass locally, and hosted CI passes all six Linux configurations and Windows Debug/Release.
            - [x] **Done** — Final functional acceptance 19 November 2026 and publication through `a198f31`.
- [x] **Done** — General MIDI and reusable custom drum maps; behaviour and validation in [design.md](design.md#drum-maps) and [status.md](status.md).
    - [x] **Done** — Step 1: map data, shared General MIDI names, song persistence and reusable map files; seven new core tests and GCC/Clang Debug suites pass. See status.md.
    - [x] **Done** — Step 2: choosing maps, file management and names; accepted on trial 19 November 2026. See design.md and status.md.
        - [x] **Done** — Piano-roll labels and inspector names.
        - [x] **Done** — Map chooser, reusable-file load/save and same-name comparison/review actions.
        - [x] **Done** — Manual updates, HTML/PDF builds, dark/light renders and all six Linux configurations; see status.md.
        - [x] **Done** — Functional trial accepted with the SSD test material.
    - [x] **Done** — Step 3: names in navigation, search, selection and the palette. See [design.md](design.md#drum-maps).
        - [x] **Done** — Resolve pitch names from the current track and offer choices for ambiguous names.
        - [x] **Done** — Pitch-row selection and direct navigation by drum name, including search and the palette.
        - [x] **Done** — Trial refinements accepted: note counts and ordering in ambiguous choices, aligned MIDI numbers, and `gp` completion.
        - [x] **Done** — Note counts in the drum palette. Accepted on trial.
        - [x] **Done** — Regressions, manual updates and functional trial. See [status.md](status.md).
- [x] **Done** — In-app file picker, accepted on trial 19 November 2026. See [design.md](design.md#file-picker).
    - [x] **Done** — Folder panel, parent and subfolders, Places, filtering and path completion.
    - [x] **Done** — Song open/save and drum-map load/save, including overwrite confirmation.
    - [x] **Done** — Regressions, manual and accepted functional trial. See [status.md](status.md).
- [x] **Done** — File picker follow-up for `:write-config`, accepted on trial 19 November 2026.
- [x] **Done** — Piano-roll folding, accepted on trial 19 November 2026. See [design.md](design.md#drum-maps).
    - [x] **Done** — Occupied, named and combined rows, with whole-track and current-section scope.
    - [x] **Done** — Toggle, chooser, navigation and selection of displayed pitches.
    - [x] **Done** — Regressions, manual and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Drum-map Always show marks for folding.
    - [x] **Done** — Store the marked pitches in songs and reusable drum maps.
    - [x] **Done** — Toggle and show marks in the piano roll and saved-map review.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Single confirmation for replacing a saved drum map.
    - [x] **Done** — Confirm in the save comparison and keep the chooser's review actions.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Guided event insertion with `, e`. See [design.md](design.md#event-insertion).
    - [x] **Done** — Search by event type and enter its fields at the cursor.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).

Drum maps precede folding by named rows. Settle map storage, lane navigation and folding behaviour before their implementation. Several simultaneous controller lanes are scheduled with the later view work.

## 10. Songs, navigation and copying

- [x] **Done** — Open, select and close songs. See [design.md](design.md#open-songs).
    - [x] **Done** — Independent documents and undo, with open, select, close and save protection.
    - [x] **Done** — Playback on switch, chooser, regressions, manual and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Align locations in the open-song chooser. See [status.md](status.md).
- [x] **Done** — A `, f` Files leader group (agreed 20 November 2026). See [grammar.md](grammar.md#the-leader).
    - [x] **Done** — Bind open, open songs, new, save, save as, close and export; add the save-as command.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Keys for the next and previous open song, without the chooser (asked for 20 November 2026). See [design.md](design.md#the-files-group).
    - [x] **Done** — `]f` / `[f` and Ctrl-Tab / Ctrl-Shift-Tab, going round, with a count.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — `:export` without a filename uses the Folder panel instead of the system dialog. Accepted on trial.
- [x] **Done** — Restore each song's view and places on switching (agreed 20 November 2026). See [design.md](design.md#open-songs).
    - [x] **Done** — Keep each song's views and places, the view shown, its history, `''`, `gv` and the play-from marker.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Copying between songs through the shared registers (agreed 20 November 2026). See [design.md](design.md#copying-between-songs).
    - [x] **Done** — Sections: match track content by name, adding unmatched tracks with their settings. Accepted on trial.
    - [x] **Done** — Whole tracks: lay along time, re-cut at the destination's sections, adding a section for anything past the end, keeping their bars. Accepted on trial.
    - [x] **Done** — Whole bars (`yy`, `ab`, the arrangement's bars) carry their meter; other material lands in the destination's bars. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trials for all three steps. See [status.md](status.md).
- [x] **Done** — Importing tracks from a file (`:track-import`, `:read`, `, f i`), agreed 20 November 2026. See [design.md](design.md#importing-tracks).
    - [x] **Done** — Read a `.modal` or `.mid` file from disk and import the tracks named by typed numbers and ranges.
    - [x] **Done** — The tick chooser with typed ranges, and `, f i`.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Default song folder and picker Places (agreed 20 November 2026). See [design.md](design.md#file-picker).
    - [x] **Done** — Add the `songfolder` setting, used where a song has no file of its own.
    - [x] **Done** — Places: Songs (with `(songfolder)`), This song's folder, Home, then Config, Drum maps and State.
    - [x] **Done** — Picker clarity from trial: the listing on a background of its own, `Folder:` labelled, no cursor while choosing a place.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Recent songs: a list kept between sessions, reached with `, f r` (asked for 13 November 2026, agreed 20 November 2026). See [design.md](design.md#recent-songs).
    - [x] **Done** — Remember songs opened and saved, up to `recentsongs`; the chooser with three aligned columns, Delete to remove, missing files offered for removal.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Song titles (scheduled 20 November 2026, design agreed 23 November 2026). See [design.md](design.md#song-titles).
    - [x] **Done** — `:song-title` and `, f t`, as an undo step. Accepted on trial.
    - [x] **Done** — Title and filename in the window's title bar and in Open songs. Accepted on trial.
    - [x] **Done** — Titles remembered and shown in Recent songs. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Numbered backups and safe save/close behaviour across modified buffers (design agreed 23 November 2026). See [design.md](design.md#backups-and-saving-every-song).
    - [x] **Done** — Backups on save, and the `backups` setting. Accepted on trial.
    - [x] **Done** — `:song-backups` and `, f b`. Accepted on trial.
    - [x] **Done** — `:wa`, `:qa`, `:wqa` and `:xa`. Accepted on trial.
    - [x] **Done** — The window's close question for several unsaved songs. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Jump history across positions, views and buffers (design agreed 23 November 2026). See [design.md](design.md#editing-grammar).
    - [x] **Done** — Within a song: jumps and view changes recorded, `Ctrl-o` / `Ctrl-i`, `:jumps`. Accepted on trial.
    - [x] **Done** — Across songs: switching recorded, `Ctrl-o` switching back, closed songs passed over. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Paste history, including cycling the material just put (design agreed 23 November 2026). See [design.md](design.md#editing-grammar).
    - [x] **Done** — The history: yanks and deletes fill `"1` to `"9`; `"3p`; `:registers` lists them. Accepted on trial.
    - [x] **Done** — `[p` and `]p` swapping straight after a put, one undo step with it; puts name the copy's place. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Vim's other registers (design agreed 23 November 2026; the numbered registers are the paste history's). See [design.md](design.md#editing-grammar).
    - [x] **Done** — The yank register `"0` and the black-hole register `"_`. Accepted on trial.
    - [x] **Done** — The system clipboard, `"+` and `"*`, as Modal's song text. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).
- [x] **Done** — Base16 and base24 schemes as themes (design agreed 24 November 2026). See [design.md](design.md#customisation).
    - [x] **Done** — Schemes as themes: `themes/NAME.yaml` and eight built in; dim text and the panel found by contrast. Accepted on trial.
    - [x] **Done** — `:theme-import FILE [NAME]`, writing a scheme as an ordinary theme. Accepted on trial.
    - [x] **Done** — Regressions, manual updates and accepted functional trial. See [status.md](status.md).

Large-song measurements remain under [Engineering work as needed](#engineering-work-as-needed).

## 11. Loops, punch recording and takes

Deliver in this order, building on linear recording:

- [x] **Done** — Loop playback over a section, selection or range between song labels.
    - [x] **Done** — Schedule repeated playback and MIDI state at the join.
    - [x] **Done** — Section, selection and label controls. Accepted on trial.
    - [x] **Done** — Manual and automated validation. See [status.md](status.md).
- [x] **Done** — Playback count-in and pre-roll. See [design.md](design.md#metronome-and-count-in).
    - [x] **Done** — Save independent song settings and use the lead-in once at playback start.
    - [x] **Done** — Aligned Before playback controls and first-pass lead-in. Accepted on trial.
    - [x] **Done** — Manual and automated validation for first-pass lead-in. See [status.md](status.md).
    - [x] **Done** — Optional lead-in on every playback loop pass. Accepted on trial.
- [x] **Done** — Punch recording using an armed range. See [design.md](design.md#input-and-recording).
    - [x] **Done** — Arm and clear a range from a section, Visual selection or two labels, with ruler and status indicators. Accepted on trial. See [status.md](status.md).
    - [x] **Done** — Record the armed span with `R` (design agreed 24 November 2026). See [design.md](design.md#input-and-recording).
        - [x] **Done** — From stopped: lead-in, punch-in, punch-out with playback carrying on, one undo step. Accepted on trial.
        - [x] **Done** — `R` while playing, before punch-in. Accepted on trial.
        - [x] **Done** — Manual updates and final validation. Accepted on reading.
- [x] **Done** — Arm playback loops separately from starting playback, with the steps before it (agreed 25 November 2026). See [design.md](design.md#input-and-recording) and [decisions.md](decisions.md#loop-and-punch-groups-saved-ranges-and-a-shorter-status-line-25-november-2026).
    - [x] **Done** — The palette finds a key with any modifiers: `<Space>` and `Space` find `<S-Space>` and `<C-Space>`. Accepted on trial.
    - [x] **Done** — Leader groups: punch on `, P P`, `, P l`, `, P d`; loops on `, L` as a group (`, L L`, `, L l`). Accepted on trial.
    - [x] **Done** — The punch range saved with the song, arming and clearing as undo steps. Accepted on trial.
    - [x] **Done** — A shorter status line: the file's name to `Ctrl-g`, `[+]` kept; `IN` as a light, the last message in the Ports view. Accepted on trial, with `+` for `[+]`.
    - [x] **Done** — Armed loops: `, L L`, `, L l`, `, L d` and `, L t`, Space and `Ctrl-Space`, the solid bracket and `LOOP`, saved with the song; changes while playing at the next Space. After trial: `↩ LOOP`, as the font has no `↻`, and `, P t` for punching, as `, L t` (asked for 25 November 2026). Accepted on trial, with the status line's indicators grouped by a dim line.
    - [x] **Done** — Changes to the loop while playing take effect at once, through a new engine command. Accepted on trial.
    - [x] **Done** — Manual updates and final validation. Accepted on reading.
- [x] **Done** — Loop recording, by the song's replace or overdub setting (decided 25 November 2026). See [design.md](design.md#input-and-recording).
    - [x] **Done** — `R` with a loop armed records it, each pass an undo step as the playhead wraps. Accepted on trial.
    - [x] **Done** — `R` while a loop plays, starting at the next pass. Accepted on trial.
    - [x] **Done** — Manual updates and final validation. Accepted on reading.
- [x] **Done** — Basic take management on `main`. See [status.md](status.md) for the existing behaviour and trial.
    - [x] **Done** — Takes per section and track, the take on each event, saved with the song.
    - [x] **Done** — Replace recordings make takes: Before, and each loop pass. Accepted on trial.
    - [x] **Done** — `]t` / `[t` choose a take, stopped or playing. Accepted on trial.
    - [x] **Done** — `, k o` keeps only the take playing; `, k d` discards it. Accepted on the take model's step 3 MIDI trial, 28 November 2026. See [status.md](status.md).
- [x] **Done** — Take stacks and range comping. See [design.md](design.md#take-stacks-and-comping).
    - [x] **Done** — Record the agreed stack, editing, join and Bake design and review mock-ups.
    - [x] **Done** — Settle the file model and compatibility. Accept ordinary songs and refuse the old test take format.
    - [x] **Done** — Stack, resolved playback, chase and export with saved songs. See [status.md](status.md).
    - [x] **Done** — Stack semantics for replace recording and choose, keep and discard, replaced by the take model below; its desktop MIDI trial accepted 28 November 2026. See [status.md](status.md).
    - [x] **Done** — Show active ranges and the take being edited.
        - [x] **Done** — Label ranges in the arrangement and piano roll, and show the edit destination in the piano-roll header.
        - [x] **Done** — Add the section-strip count and event-list take column.
    - [x] **Done** — Take lanes and range comping.
        - [x] **Done** — Review the lanes, range selection and audition mock-ups.
        - [x] **Done** — Show source lanes in both views. The `Tn` labels' contrast is fixed in the take model's step 2, below; the final review passed in the milestone's final trial, 2 December 2026.
        - [x] **Done** — Audition and assign a source over the selected range.
    - [x] **Done** — The take model agreed 27 November 2026: everything is a take. See [design.md](design.md#take-stacks-and-comping).
        - [x] **Done** — Song-wide take numbers that only go up, one per recorded pass across sections, new numbers for copies, and fixed colours. Accepted on trial.
        - [x] **Done** — Every event in a take: implicit takes for entered, imported and read material, a gap extending the take before it, the plain file form, and the take display only for comped time.
            - [x] **Done** — Clearer `Tn` labels on the take lanes, from offscreen renders. Accepted on trial.
            - [x] **Done** — Parts hold only takes; implicit takes and the gap rule in core. Accepted on trial.
            - [x] **Done** — The plain file form and the fixture. Accepted on trial.
            - [x] **Done** — The take display, `]t`, `[t` and `, k c` only for parts with comped time. Accepted on trial.
            - [x] **Done** — Manual, grammar and validation. Accepted on trial.
        - [x] **Done** — New material goes to the take playing, replace makes a take and overdub merges. Accepted on trial.
            - [x] **Done** — Routing, the gap rule and overdub merging, built with step 2; tests of overdub over, past and between takes, under None, and of moving a note into another take.
            - [x] **Done** — An empty replace pass leaves the part as it was, track by track (decided 27 November 2026), and the punch-out message stays through the stop. Accepted on trial.
            - [x] **Done** — Desktop MIDI trial of recording into takes, including the one deferred. See [status.md](status.md).
        - [x] **Done** — None, partial takes and new takes by hand. See [design.md](design.md#take-stacks-and-comping).
            - [x] **Done** — 4a: None in the chooser, hatched in the chooser, a None lane and the comp row; the chooser offering takes covering part of its range, on any part with a take, opened with `, k k`; None's lane first, `K` on any track with a take, and the piano roll's lanes over its notes. Accepted on trial.
            - [x] **Done** — 4b: New take (`, k n`), Duplicate take (`, k N`, with a count) and Create take from comp (`, k C`); commands on a whole take named for the take, those on what plays for the comp (agreed 29 November 2026). Accepted on trial.
            - [x] **Done** — 4c: Manual, grammar and validation. Accepted on reading.
        - [x] **Done** — `, k d` on any take (`N, k d`), Restore take (`, k r`) and Bake comp in place (`, k b`); `, k o` removed (agreed 29 November 2026). Accepted on trial.
        - [x] **Done** — Manual updates and validation. Take figures for the arrangement and piano roll added and the arrangement figures refreshed. Accepted on reading.
    - [x] **Done** — Edit one take from its lane and copy selections between takes (agreed 29 November 2026). See [design.md](design.md#take-stacks-and-comping).
        - [x] **Done** — Lanes as cursor rows in the arrangement; take-wide commands on a lane row's take.
        - [x] **Done** — Choosing from a lane with `, k c`; `c` in the chooser, choices kept by Enter, in place of `p`'s preview; the chooser's highlight the one cursor (agreed 29 November 2026).
        - [x] **Done** — Enter on a lane opens the piano roll on that take: its events alone, outside its span shaded and refused, the header saying which take, auditioning its notes.
            - [x] **Done** — An explicit edit target for the piano roll and the operators, the comp the only target, no behaviour changed.
            - [x] **Done** — The take as a target, and the piano roll on it.
        - [x] **Done** — Fix section identity in commands on the edited take. Accepted on trial. See the [handoff](status.md#section-identity-in-take-commands-30-november-2026).
        - [x] **Done** — Replace the static take-event cache with reads whose lifetime is explicit. Accepted on trial. See the [handoff](status.md#take-event-read-lifetime-30-november-2026).
        - [x] **Done** — Yank and put between takes. Register helpers and take tests separated.
            - [x] **Done** — Move register payload and put helpers out of the drawing helpers. See the [handoff](status.md#register-payload-and-edit-helpers-30-november-2026).
            - [x] **Done** — Give editing-only take tests a focused home. See the [handoff](status.md#take-editing-tests-30-november-2026).
            - [x] **Done** — Atomic undo groups in the document, through the `Document::AtomicGroup` guard: the player told once as the group is kept, nothing when cancelled, the preview following every edit; panels' groups unchanged. See [status.md](status.md#atomic-undo-groups-30-november-2026). See [decisions.md](decisions.md#publishing-grouped-edits-once-30-november-2026).
            - [x] **Done** — One rule for whether a register can be put at an edit target, for keys, the prompt and the palette, fixing whole-track puts bypassing take restrictions; ordinary views' puts unchanged. Accepted on trial. See [status.md](status.md#put-applicability-30-november-2026).
            - [x] **Done** — Ordinary put, Visual replacement and paste-history swaps as atomic groups. Check one undo step and one publication on success, none on refusal, and undo, redo and repeat. Accepted on trial. See [status.md](status.md#puts-on-atomic-groups-1-december-2026).
            - [x] **Done** — Validate ordinary yank and put from one take to another. Workspace tests; no change needed. See [status.md](status.md#yank-and-put-between-takes-1-december-2026).
            - [x] **Done** — Give registers and paste history one owner, with direct tests of register rules, and record completed yanks and deletes explicitly, with Workspace tests for operators, prompts and replay. See [status.md](status.md#registers-and-explicit-takes-1-december-2026).
        - [x] **Done** — Copy to take, by count or from a picker, in the piano roll and its lanes. Accepted on trial.
            - [x] **Done** — Make input ownership explicit for the new picker: `ListChooser`, with the loop label chooser moved onto it.
            - [x] **Done** — Use the shared put validation for count and picker destinations, preserving original ticks: `addedToTake()`.
        - [x] **Done** — Copy to take from the event list's Visual selection, as in the piano roll (asked for 1 December 2026). Accepted on trial. See [status.md](status.md#copy-to-take-from-the-event-list-1-december-2026).
        - [x] **Done** — Copy to take in the arrangement: one track's selection, from the comp or a lane's take, and ramps left out reported in every view (agreed 1 December 2026). Accepted on trial.
        - [x] **Done** — Changes after use (agreed 1 December 2026): clearer refusals for Copy to take across tracks or sections, the cursor's column through take lanes, drawn faintly, and `, k n` not choosing its take. Accepted on trial. See [status.md](status.md#changes-after-use-1-december-2026). See [status.md](status.md#copy-to-take-in-the-arrangement-1-december-2026).
        - [x] **Done** — Manual, grammar and validation. Accepted on reading, 1 December 2026. See [status.md](status.md#take-editing-manual-1-december-2026).
    - [x] **Done** — Review audition and range-choice shortcuts with take lanes visible. Auditioning and choosing were already separate in the chooser; `]t` and `[t` changed below.
        - [x] **Done** — `]t` and `[t` step over the cursor's bar or the selected time, round through how it was, as one undo step (agreed 1 December 2026). Accepted on trial. See [status.md](status.md#take-steps-over-the-cursors-bar-1-december-2026).
    - [x] **Done** — Resolve note overlaps, controller values and program changes in the join inspector, with offscreen previews. Rules and inspector settled 1 December 2026; see [design.md](design.md#take-stacks-and-comping).
        - [x] **Done** — The default rules at joins in the shared resolver: retrigger, pedals, bend and aftertouch at entry, heard by playback, export and Bake, the piano roll drawing them as played. Accepted on trial 1 December 2026. See [status.md](status.md#default-rules-at-joins-1-december-2026).
        - [x] **Done** — The join inspector, `]j` / `[j` and `, k j`, to override them, as in the mock-ups (plan agreed 2 December 2026).
            - [x] **Done** — 2a: choices kept in the part and applied by the resolver, the items at a join listed, saved with `join-rules`. No UI; file format agreed 2 December 2026. See [status.md](status.md#join-choices-2-december-2026).
            - [x] **Done** — 2b: `]j` / `[j`, the join drawn in the piano roll, and joins with choices marked in the arrangement. Accepted on trial 2 December 2026. See [status.md](status.md#finding-joins-2-december-2026).
            - [x] **Done** — 2c: the inspector, `, k j`, with its items, choices, sentence, audition and [Keep] / [Cancel]. Accepted on trial 2 December 2026. See [status.md](status.md#the-join-inspector-2-december-2026).
            - [x] **Done** — 2d: while it's open, the piano roll's and lanes' labels and the temporary lane, then the manual's account of joins (plan agreed 2 December 2026; no search, as a join has few items).
                - [x] **Done** — 2d-1: labels on the notes, a pedal's and a controller's lane, and the program in the ruler. Accepted on trial 2 December 2026.
                - [x] **Done** — 2d-2: a controller's or pedal's lane shown while its item is focused, for the view only. Accepted on trial 2 December 2026.
                - [x] **Done** — 2d-2b: no program or value sent twice at a join, and the program sign showing whether the join sends one. Accepted on trial 2 December 2026.
                - [x] **Done** — 2d-3: the manual's section on joins, with a figure. Accepted on review 2 December 2026.
        - [x] **Done** — Share the core comp resolver and its source information across playback, views and Bake. Internal, no change in behaviour; see [status.md](status.md#shared-comp-resolver-1-december-2026). See the [architecture review](status.md#take-editing-architecture-review-30-november-2026).
        - [x] **Done** — Make preview ownership and the playback source explicit before adding the inspector's audition. Internal, no change in behaviour; see [status.md](status.md#preview-ownership-and-playback-source-1-december-2026). See the [architecture review](status.md#take-editing-architecture-review-30-november-2026).
    - [x] **Done** — Find and move joins (asked for 29 November 2026; plan agreed 2 December 2026). See [design.md](design.md#take-stacks-and-comping).
        - [x] **Done** — 3a: a join as the piano roll's current object where the cursor stands on it, off a note: lit, shown in the inspector, `e` or Enter editing it. Accepted on trial 2 December 2026. See [status.md](status.md#a-join-as-the-current-object-2-december-2026).
        - [x] **Done** — 3b: moving it in the inspector, `Alt-h` / `Alt-l` and `Alt-Shift-h` / `Alt-Shift-l`, kept or cancelled with its rules. Accepted on trial 2 December 2026. See [status.md](status.md#moving-a-join-2-december-2026).
        - [x] **Done** — 3c: grammar and the manual's joins section. Accepted on review 2 December 2026.
    - [x] **Done** — Put as a take: the register put as a new take over its span and chosen, with joins at its ends (agreed 2 December 2026).
        - [x] **Done** — The command, `, k p`: accepted on trial 2 December 2026, after a crash found on trial was fixed. See [status.md](status.md#put-as-a-take-2-december-2026).
        - [x] **Done** — The manual, under Takes and the comp, with a worked example: accepted on review 2 December 2026. See [decisions.md](decisions.md#put-as-a-take-2-december-2026).
    - [x] **Done** — Bake a comp to a chosen new or existing track (plan agreed 2 December 2026).
        - [x] **Done** — The core function, `bakeCompToTrack`, with tests.
        - [x] **Done** — The command, `, k B`, and its list: accepted on trial 2 December 2026. See [status.md](status.md#bake-comp-to-track-2-december-2026).
        - [x] **Done** — The manual, beside baking in place: accepted on review 2 December 2026.
    - [x] **Done** — Palette support, manual updates and final validation (plan agreed 2 December 2026).
        - [x] **Done** — The schedule's finished entries closed; a test that every default key runs a described command in a mode it works in; the takes keys in `modalrc` in order; the manual's reference tables regenerated.
        - [x] **Done** — A review of the manual's takes section for order, repetition and terms, its key reference rows and figures. Accepted on review 2 December 2026.
        - [x] **Done** — Final validation: the full Windows build and tests, CI for Linux, and an end-to-end trial covering the source lanes' final review.
- [x] **Done** — Count-in and pre-roll choices between passes (plan agreed 2 December 2026, done 3 December 2026).
    - [x] **Done** — The setting, saved with the song, and the recording lead-in at each wrap, with timing tests.
    - [x] **Done** — The Metronome page's field under Before recording: built 2 December 2026, trial passed 3 December 2026. See [status.md](status.md#lead-in-between-loop-recording-passes-2-december-2026).
    - [x] **Done** — Grammar, design and decisions.
    - [x] **Done** — The manual beside loop recording: accepted 3 December 2026.
- [x] **Done** — Takes in the palette with `$`. See [design.md](design.md#take-stacks-and-comping).
    - [x] **Done** — Search results, arrangement jump, Workspace tests and Linux checks.
    - [x] **Done** — Manual and key reference, with both formats built.
    - [x] **Done** — Desktop trial accepted 3 December 2026. See [status.md](status.md#takes-in-the-palette-3-december-2026).

## 12. Miscellaneous features

- [x] **Done** — Zen mode in the arrangement and piano roll. See [design.md](design.md#views).
    - [x] **Done** — Session toggle, compact layout and Linux checks.
    - [x] **Done** — Manual and key reference, with both formats built.
    - [x] **Done** — Desktop trial accepted 3 December 2026. See [status.md](status.md#zen-mode-3-december-2026).
- [x] **Done** — Song tabline. See [design.md](design.md#open-songs).
    - [x] **Done** — Open-song display, setting, narrow-window and Zen behaviour, with Linux checks.
    - [x] **Done** — Manual and generated setting reference, with both formats built.
    - [x] **Done** — Desktop trial accepted 3 December 2026. See [status.md](status.md#song-tabline-3-december-2026).
- [x] **Done** — Note names in piano-roll bars. See [design.md](design.md#views).
    - [x] **Done** — Labels, global setting, offscreen renders and Linux checks.
    - [x] **Done** — Manual, piano-roll guide and generated setting reference, with both formats built.
    - [x] **Done** — Short drum labels after the first trial, with Linux checks, offscreen renders and manual update.
    - [x] **Done** — Desktop trial accepted 3 December 2026. See [status.md](status.md#note-names-in-bars-3-december-2026).
- [x] **Done** — Expand-region. See [design.md](design.md#editing-grammar).
    - [x] **Done** — Musical scopes and reversible selection steps, with Linux checks.
    - [x] **Done** — Manual and key reference, with both formats built.
    - [x] **Done** — Desktop trial accepted 3 December 2026. See [status.md](status.md#expand-region-3-december-2026).
- [x] **Done** — Settings panel for settings that can be edited together.
    - [x] **Done** — Initial quantise settings panel, Linux checks, manual and desktop trial. See [status.md](status.md#quantise-settings-panel-3-december-2026).
    - [x] **Done** — Remember kept quantise settings and preserve exact repeat.
    - [x] **Done** — Quantise audition with Preview, Keep and Cancel, Linux checks, manual and desktop trial.
    - [x] **Done** — Try the settings panel for metronome and lead-in settings (plan agreed 3 December 2026; accepted on trial 4 December 2026, the page retired).
        - [x] **Done** — Share the page's field rules as functions on the settings (`metronome_setup.hpp`). Internal.
        - [x] **Done** — One settings draft in the Workspace (`settings_draft.hpp`), quantise its first kind. Internal.
        - [x] **Done** — The inspector strip laid out by groups, fields known by a key, buttons among fields.
        - [x] **Done** — The Metronome settings panel on `, m s` and `:metronome`. See [status.md](status.md#metronome-settings-panel-3-december-2026).
            - [x] **Done** — Test, Preview, Keep and Cancel; Workspace tests, offscreen renders, design, grammar and decisions.
            - [x] **Done** — Desktop trial accepted 4 December 2026, with three changes asked for.
            - [x] **Done** — Named the settings panel, keeping "inspector" for the top panel; `:metronome` reads Metronome settings in the palette.
            - [x] **Done** — The draft in place while open, in place of a Preview button.
            - [x] **Done** — The Metronome page and `:metronome-page` retired, its tests moved to the panel's; README updated.
            - [x] **Done** — The manual and key reference, with the figure redrawn; the changes and the manual accepted 4 December 2026.
    - [x] **Done** — Extend the settings panel to transforms that ask several questions in turn, with live previews and remembered rules (plan agreed 4 December 2026; see [decisions.md](decisions.md#a-command-inspector-3-december-2026)).
        - [x] **Done** — Transforms reach the song through one edit, which a guard sends into a copy for previews. Internal.
        - [x] **Done** — Quantise previewed live from opening, without a Preview button, and a Pedals field in place of its question. Accepted on trial 4 December 2026; manual pending.
        - [x] **Done** — A transform draft made from each transform's settings, for velocity, controller, thin and pedal transforms, each remembering its rules. Accepted on trial 4 December 2026, with stepping kept within what each setting and transform takes, long headings clear of their values, and the pedal's Lift at and Press at timed from each change; manual pending.
        - [x] **Done** — Remap as a list of kinds beside their From and To; Split. Accepted on trial 4 December 2026, with stepping offered values, refused values standing, words in any case and Split starting mid-range; manual pending.
        - [x] **Done** — Design, grammar and the manual, with figures: the settings panel explained once for every transform, Quantise's figure redrawn with a lengths example, a figure of Remap's panel, and pedalling's Lift at and Press at. Written 4 December 2026; accepted on review 7 December 2026.
    - [x] **Done** — Use drop-down fields in single prompts that offer choices (plan agreed 4 December 2026; see [decisions.md](decisions.md)).
        - [x] **Done** — Questions answered from a fixed list open the list at once. Accepted on trial 4 December 2026.
        - [x] **Done** — The drop-down list under a question tinted, as the settings panel is, so it stands out from the page as a menu (asked for on trial, 4 December 2026). Already on the panel's colour; the Windows trial's untinted list was that machine's imported base16 theme, whose panel equals its background (checked 7 December 2026). See [status.md](status.md#current-handoff).
        - [x] **Done** — Questions offering suggestions show them from the start, narrowing as the answer's typed (plan agreed 7 December 2026). Accepted on trial 7 December 2026, with a key's first word matching the suggested keys. See [status.md](status.md#suggestions-from-a-questions-opening-7-december-2026).
- [x] **Done** — Convenient default-note length and velocity controls, including the proposed length menu (plan agreed 7 December 2026: `, n` a Default note group, the length menu on it rather than `, l`, now Labels and marks). See [status.md](status.md#default-note-controls-7-december-2026).
    - [x] **Done** — Step 1: `, n n` takes this note; `, n 1` `2` `4` `8` `6` `3` set the length, `.` and `t` dot it and make it a triplet, `g` follows the grid, `v` asks for the velocity. Accepted on trial 7 December 2026, with the lengths named as fractions.
    - [x] **Done** — Step 2: Length and Velocity in the settings panel on `, n s`. Accepted on trial 7 December 2026.
    - [x] **Done** — Step 3: grammar, design, decisions, README and the manual.
- [x] **Done** — Muting notes, events and bars in the piano roll, event list and arrangement (plan agreed 7 December 2026; see [design.md](design.md#playback-and-recording-behaviour) and [decisions.md](decisions.md#muted-events-7-december-2026)).
    - [x] **Done** — Step 1: a muted flag on events, saved with the song, left out of playback, chasing and MIDI export. Internal. See [status.md](status.md#muted-events-7-december-2026).
    - [x] **Done** — Step 2: the piano roll, accepted on trial 7 December 2026, with no tails after muted notes: `M` on the cursor's note, Visual `M`, `.`, notes drawn in outline, the inspector's Muted; the flag kept through yanking, putting and every transform (the piano roll's yank copies only an event's data today).
    - [x] **Done** — Step 3a: the event list: `M` and Visual `M`, muted rows dimmed and marked. Accepted on trial 8 December 2026.
    - [x] **Done** — Step 3b, accepted on trial 8 December 2026: grey in place of outlines for muted notes; muted controller events grey in the lane and left out of the value in effect; `M` in the lane, a pedal by its whole region.
    - [x] **Done** — Step 3c, accepted on trial 8 December 2026: muting ramps: a ramp's own flag, its points muted with it; `M` on a ramp in the lane, and on its points in the event list.
    - [x] **Done** — Step 4, accepted on trial 8 December 2026, the band below the bar: the arrangement: Visual `M` on bars (`v` and `Ctrl-v`), the shade counting what plays, muted bars and tracks grey, a band on partly muted bars.
    - [x] **Done** — Step 5: grammar, README and the manual, with a figure of muted bars. Accepted on review 8 December 2026. See [status.md](status.md#muted-events-7-december-2026).
- [x] **Done** — Merging tracks: combining several tracks' events into one, as Sequencer Plus Gold's Merge (compared 15 November 2026; plan agreed 8 December 2026, see [design.md](design.md#views) and [decisions.md](decisions.md#merging-tracks-8-december-2026)).
    - [x] **Done** — Step 1: the core merge, with what each source plays merged into the target's playing takes, the source's settings made into its events when asked, and tests. Internal. See [status.md](status.md#merging-tracks-8-december-2026).
    - [x] **Done** — Step 2: `, t g` and `:track-merge`, the list of targets, the question on differing settings and drum maps, and Workspace tests. Accepted on trial 8 December 2026, with "track settings", **Process Bass's track settings before merging** and numbered tracks asked for and made.
    - [x] **Done** — Step 3: grammar, README and the manual. Accepted on review 8 December 2026.
- [x] **Done** — Moving a label to the cursor with `, l v`, choosing which (asked for and agreed 25 November 2026; details agreed 8 December 2026). See [design.md](design.md#data-model) and [decisions.md](decisions.md#moving-a-label-8-december-2026).
    - [x] **Done** — Step 1: `moveLabel` in the core, ranges following; `, l v` and `:label-move`, with the list. Accepted on trial 8 December 2026, with the list's positions lined up after it.
    - [x] **Done** — Step 2: grammar, README and the manual. Accepted on review 8 December 2026.
- [x] **Done** — Tempo shaping, after Sequencer Plus Gold's tempo transforms (compared 15 November 2026; plan agreed 8 December 2026, the tempo lane brought forward from milestone 15). See [design.md](design.md#views) (Tempo shaping) and [decisions.md](decisions.md#tempo-shaping-8-december-2026).
    - [x] **Done** — Editable tempo ramps for accelerando and ritardando, edited in a tempo lane.
        - [x] **Done** — Step 1: the tempo ramp in the core: the conductor's, per section, saved with the song, holding its end tempo, hiding the tempo changes in its span, played, chased, exported and baked; a tempo edit while playing taking effect from the playhead. Tests. Internal. See [status.md](status.md#tempo-ramps-core-8-december-2026).
        - [x] **Done** — Step 2: the lane reading and writing through a source, the track's events or the conductor's tempo, with no change in behaviour, checked with renders before and after. Internal; a slice of milestone 15's lane extraction. See [status.md](status.md#tempo-ramps-the-lanes-source-8-december-2026).
        - [x] **Done** — Step 3a: the tempo lane with plain tempo changes: Tempo second in `, c c` and in `]c` / `[c`, a 0–200 BPM scale growing as needed, tempo changes edited with the lane's keys in BPM, decimals allowed; tempo changes kept as written, a repeat too. Accepted on trial 8 December 2026. See [status.md](status.md#tempo-ramps-the-tempo-lane-8-december-2026).
        - [x] **Done** — Step 3b: tempo ramps in the lane: `, c r` (over the Visual selection, or the cursor's bar), `, c R`, their keys and inspector; the rulers showing a ramp as one mark; the conductor's list marking a ramp's changes. Accepted on trial 9 December 2026. See [status.md](status.md#tempo-ramps-in-the-lane-9-december-2026).
        - [x] **Done** — Step 3c: muting tempo changes and tempo ramps with `M`, in the lane and the conductor's list, as muting a controller disables it (decided after trial, 8 December 2026); a section's own tempo at its start can't be muted. Accepted on trial 9 December 2026. See [status.md](status.md#muting-tempo-9-december-2026).
        - [x] **Done** — Step 3d: the tempo strip in the rulers, in place of their tempo marks (chosen from renders 9 December 2026). See [design.md](design.md#views) (The tempo strip) and [decisions.md](decisions.md#tempo-shaping-8-december-2026) (The tempo strip).
            - [x] **Done** — 3d-1: extract the lane's drawing of values (held line, stems, dots) with explicit inputs, brought forward in part from milestone 15; renders identical before and after. Internal. See [status.md](status.md#tempo-strip-the-lanes-drawing-9-december-2026).
            - [x] **Done** — 3d-2: the small strip in both rulers, the ▲ tempo marks gone; small where the tempo's heard to change, else hidden. Accepted on trial 9 December 2026. See [status.md](status.md#tempo-strip-the-small-strip-9-december-2026).
            - [x] **Done** — 3d-2b: the rulers' rows in one order in both views, from sections down to bar numbers, meters above the tempo; the arrangement's song title dropped (asked for on trial, 9 December 2026). Accepted on trial 9 December 2026. See [status.md](status.md#the-rulers-order-9-december-2026).
            - [x] **Done** — 3d-2c: marks' letters on tiles in the rulers, chosen from renders (asked about on trial, 9 December 2026). Accepted on trial 9 December 2026. See [status.md](status.md#marks-on-tiles-9-december-2026).
            - [x] **Done** — 3d-3: the large strip with values, `, a l` cycling each view's strip, the states saved with the song. Accepted on trial 9 December 2026. See [status.md](status.md#tempo-strip-large-the-key-and-saving-9-december-2026).
        - [x] **Done** — Step 4: the rest of the `, a` Tempo group, from any view with time (plan agreed 9 December 2026). Accepted on trial 9 December 2026. See [status.md](status.md#tempo-ramps-from-any-view-9-december-2026).
            - [x] **Done** — 4a: a ramp's field rules shared by the lane and the settings panel. Internal.
            - [x] **Done** — 4b: `, a r` making or changing a ramp in the settings panel.
            - [x] **Done** — 4c: `, a R` baking the ramp here, and refusals naming both keys.
            - [x] **Done** — 4d: editable ramps in the accent colour in the tempo strip, and `, a r` with a selection inside a ramp opening it (asked for after trial, 9 December 2026). Accepted on trial 9 December 2026.
        - [x] **Done** — Step 5: grammar, README and the manual, with its figures redrawn. Accepted on review 9 December 2026.
    - [x] **Done** — Scale and shift the tempo map over a range, and thin or remove repeated tempo changes, in the `, a` group (plan agreed 9 December 2026). See [status.md](status.md#scaling-and-thinning-the-tempo-the-plan-9-december-2026).
        - [x] **Done** — Step 0: the transform menu's groups: `, x v` velocity, `, x c` controllers, with `d` dedupe and `t` thin there and in `, c`. Accepted on trial 10 December 2026.
        - [x] **Done** — Step 1: scaling and shifting, thinning and removing repeats in the core, with tests. Internal.
        - [x] **Done** — Step 2: `, a s`, scale or shift, in the settings panel. Accepted on trial 10 December 2026.
        - [x] **Done** — Step 3: `, a t` thin and `, a d` dedupe. Accepted on trial 10 December 2026.
        - [x] **Done** — Step 4: grammar, README and the manual's tempo chapter. Accepted on review 10 December 2026.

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
- [ ] **Doing** — Pedalling that follows chord changes over a range. Adjust the lift and re-pedal gap, hear it follow changes to the music, and bake the result into explicit sustain events (plan agreed 31 December 2026, to be dropped if it proves impractical). See [design.md](design.md#midi-transforms) and [decisions.md](decisions.md#followed-pedalling-31-december-2026).
    - [x] **Done** — Step 1: in the core: the span, the changes it follows and the sustain it makes, compared with pedalling as played in recorded songs, and timed. Tests. Internal.
    - [ ] **Doing** — Step 1b: Follow, `struck` or `harmony`, in `, x P r`, to hear whether following the harmony is musical before building the rest. Awaiting trial; its manual to follow.
    - [ ] **To do** — Step 2: in the song: section edits, copying, saving (format 5, only for songs with one), playback, MIDI export, Freeze and merging. Tests. Internal.
    - [ ] **To do** — Step 3: its look in the sustain lane, chosen from renders.
    - [ ] **To do** — Step 4: `, x P f` and `, x P F`, the settings, and editing it in the lane. Trial.
    - [ ] **To do** — Step 5: grammar, README and the manual. Review.
- [ ] **To do** — Polyrhythm spans: fill a range with n evenly spaced notes against the bar, e.g. 5 against 4 or 7 over two bars, as a starting rhythm.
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
