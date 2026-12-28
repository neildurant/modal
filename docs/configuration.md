# Configuration

Modal is configured with a plain-text command file, `modalrc`, in the style of a Vim `vimrc`. It holds the same commands as the `:` command line will, one a line.

## Where the files go

| System  | Config directory |
|---------|------------------|
| Linux   | `$XDG_CONFIG_HOME/modal`, or `~/.config/modal` |
| Windows | `%APPDATA%\Modal` |

At startup Modal runs its built-in command file (the default key bindings), then `modalrc` in the config directory, if there is one. Your own themes go in `themes/` in the same directory. Reusable `.drum-map` files go in `drum-maps/` there; each song keeps its own copies. The Drum map chooser (`, t k`) compares copies by their internal map name, independently of the filename. Choosing, loading, saving and reviewing maps are described in the [manual](manual/tracks-recording.qmd#sec-drum-maps).

What Modal writes for itself goes in the state directory: `%LOCALAPPDATA%\Modal` on Windows, `$XDG_STATE_HOME/modal` (or `~/.local/state/modal`) on Linux. `remembered` holds what it remembers between sessions without being told: how often and how lately each command was run from the command palette, which ranks it there (`:palette-forget` forgets that), the meters you've chosen that aren't built in, which are offered from then on, the macros you've recorded (`Qa` … `Q`), in key notation, and the last settings kept in the Quantise inspector. It's plain text, and safe to delete. `ports` holds this machine's MIDI ports as the Ports view (`, v m`) sets them: each input and output Modal has seen, its alias, whether it's enabled, and the default input and output. Ports are set there rather than in `modalrc`, being the machine's; a port seen for the first time starts disabled, so nothing plays or listens until you enable some. Deleting `ports` starts afresh, every port disabled. If Modal ever stops on an error it didn't expect, it adds a line saying what it was to `crash.log` there, with the time and Modal's version. Including that line in a bug report helps find the cause. If the song had unsaved changes then, Modal saves it there too, as `recovered-` and the time, `.modal`, and says so when it next starts; open it with `:e`, save it where it belongs, and delete the recovered copy.

To start a `modalrc`, have Modal write one with everything in it: at the `:` prompt, `:write-config` alone opens Modal's file picker in the config directory with `modalrc` suggested, and `:write-config modalrc` writes it straight there (`:write-config!` to overwrite one that's there); or from a terminal:

```
modal --write-config modalrc
```

which won't overwrite a file unless you add `--force`. Whatever you've changed from the defaults (in your `modalrc`, or since starting) is written as commands; everything else is there commented out at its default, with what it does. Uncomment and change only the lines you want, and the rest keep following Modal's defaults as they improve.

If a command fails, the first error shows on the message row, above the status line, until you press a key, as `modalrc:12: unknown setting "fontsiz"`, and the rest of the file still runs. On Linux all errors are also printed to stderr.

## The : prompt

`:` opens a prompt in the bottom bar, as in Vim, where any of the commands below can be typed, and Enter runs them. They take effect at once: a new theme, font size or key binding applies straight away. Escape closes the prompt, Up and Down recall the lines run before (for the session), and Backspace, Delete, the arrow keys, Home, End and `Ctrl-U` edit the line.

Tab completes the word under the cursor: a command's name, or its argument, such as a setting and its value (`set theme=<Tab>`; a value with spaces comes in quotes, `set ownportname="My Modal"`), a theme colour's role, an output port, a file or folder, a section, a meter or a note length. The first Tab completes as far as the matches agree, listing them in a small popup above the word, the first nearest the line; Tab after that goes round them and Shift-Tab back; Up and Down go through them as they look, Down starting from the top one shown, and Page Up and Down a popup's worth, the list scrolling to keep the one chosen in view. Typing or deleting while they show narrows or widens them to what's typed. Only the commands that do something where the cursor is are offered. One match is completed with a space after it, ready for the next word. A word matches a name it starts, or else the start of a word in it, so `strip<Tab>` gives `section-strip`.

Files complete from the folder a relative path starts from, which the popup names on its top line (`In C:\Users\you\Music`): the song's folder for `:e`, `:w` and `:export` (your home folder for a song not saved yet), and the config directory for `:write-config`, `:source` and `:theme-import`. A path can also be absolute, or start from `~`, your home folder; on Windows `\` separates folders as well as `/`, and folders complete with the one you typed last. A name with a space in it completes in quotes, a folder's left open so Tab goes on into it (`:e "My Songs/`).

As well as the commands below, the prompt takes:

- `set NAME?` shows a setting's value, such as `fontsize=12`. Several can be asked for at once.
- `source` with no file runs your `modalrc` again, after you've edited it. It runs over what's set already, so a line you've deleted keeps its effect until Modal restarts.
- `theme-import FILE [NAME]` makes a base16 or base24 scheme a theme of your own: it writes `themes/NAME` in the config directory, a `highlight` line for each role to change as you like, and makes it the theme. NAME is the file's name without `.yaml`, spaces made hyphens, unless given. A relative FILE is in the config directory; one with spaces goes in quotes. `theme-import!` overwrites a theme of that name.
- `write-config FILE` writes the config, as above. A relative FILE is in the config directory; one with spaces goes in quotes. `write-config!` overwrites; a FILE ending in `!` is refused, as the `!` goes after the command. With no FILE, the picker opens in the config directory and asks before overwriting.
- `section-split NAME` starts a new section at the bar line of the cursor's bar, splitting the section it's in; with no name it's called Section and a number. If the bar line is in the middle of a bar on the conductor or a track with its own meter, that bar ends short, and the message says so.
- `label NAME` puts a label at the cursor's time, or renames the one there; alone, it asks for the name, with the one there to edit. `label-delete` deletes the label at the cursor's time, or on a Visual selection every label in it, as one undo step.
- `label-to-section` starts a section at the label at or before the cursor, at the bar line of its bar, named after it, and the label goes; it asks first unless the cursor is on a label on a bar line. On a Visual selection (`:` from Visual mode) it does it for every label in the selection, asking about each label that isn't on a bar line (Escape stops, with nothing done), and makes the sections as one undo step; from the section strip (`gs`), `vie:label-to-section` does it for the whole song.
- `bar-delete` deletes the cursor's bar on every track, in the conductor's bars, with the tempo and meter changes and labels in it, and what's after it in the song moves up; `bar-delete 3` deletes three bars from it. The section it was in stays one section, and the bars go in the register as a section named after the one they came from ("From Verse"), so `p` on the section strip puts them back as one. `bar-insert` puts an empty bar in before the cursor's bar on every track, in the section there; `bar-insert 2 3/4` puts in two bars of 3/4, the meter after them going on as before. Both are refused, saying which track, where a track with a meter of its own has bars that wouldn't line up.
- `port NAME` sets the current track's output port, by its full name or any part of it that matches only one port, ignoring case; `port` alone says which port the track plays to and lists the output ports.
- The file commands, as in Vim: `e FILE` (or `edit`) opens a song or imports a MIDI file, `w` (or `write`) saves, `w FILE` saves as FILE, `export FILE` writes a Standard MIDI File, `new` starts a new song, `song-save-as` (or `saveas`) saves as another file, choosing it in the picker with no FILE, `q` (or `quit`) quits and `wq` saves and quits. `song-next` and `song-previous` switch to the next and previous open song. `track-import` (or `read`, `r`) imports tracks from a song or MIDI file, choosing them in a list, or taking them after the filename as `1,3-5,7` or `all`. All but `wq` can be bound to keys; the built-in bindings are the leader's `, f` group, with `]f` and `[f` for the next and previous song. With no FILE, `e`, `w` (for a song never saved), `song-save-as` and `export` show [Modal's file picker](design.md#file-picker). `e`, `new` and `q` refuse while there are changes not saved, and `w FILE` and `export FILE` refuse to write over a file; add `!` to go ahead anyway (`q!`, `w! FILE`). A FILE with no extension gets `.modal` (or `.mid` for `export`).

File commands also accept paths typed directly at the prompt. `set songfolder=~/Music/Songs` names the folder songs are usually kept in: a song without a file starts its file picker and typed paths there, and Places offers it as Songs. Empty, the default, means the home folder. A song with a file keeps to its own folder. `set recentsongs=20` keeps more songs in the recent list (`, f r`, 12 by default), and `0` keeps none. `set backups=10` keeps more earlier versions of each song file, in the state directory (5 by default; `, f b` lists them), and `0` keeps none.

`set showtabline=auto` shows the open-song strip when several songs are open. Use `always` to include a single open song, or `off` to hide the strip. Zen mode hides the strip while it is active in a view.

Any command keys can be bound to can be run at the prompt too, by name, such as `:track-next`; one that takes a count takes it after its name, so `:cursor-down 3` moves down three rows. `write-config` and `quit` can't go in `modalrc`, and the movement and window commands can't either, since there's nothing to move when it runs; the file says so if they're there.

## Commands

A line starting with `"` is a comment.

```
" Bigger text, and a shorter wait for key sequences
set fontsize=14 timeoutlen=400
set font="C:/My Fonts/Iosevka.ttf"

" Q to go to the top, with a hint for the leader menu
nmap Q go-first "Top"
nunmap <PageUp>

set theme=light
highlight cursor #ff9e64

source more-keys
```

- `set NAME=VALUE ...` sets settings. Several can go on one line. A setting that's on or off can also be set as in Vim: `set rewind` turns it on, `set norewind` off, and `set rewind!` the other way.
- `nmap KEYS COMMAND ["HINT"]` binds keys in Normal mode to a command, with an optional hint. `vmap`, `imap`, `omap` and `cmap` do the same for Visual, Insert, operator-pending and command-line mode. Keys can be bound to several commands, each doing something in places of its own (the built-in `J` is `section-join` on the section strip and `octave-down` in the piano roll): they mean the one that does something where the cursor is, the latest bound where more than one does, so your binding of keys to a command that works where a built-in one does takes its place. `nunmap KEYS` (and `vunmap` and so on) removes every binding of the keys.
- `ngroup KEYS "TITLE"` gives keys that start longer bindings a title for the hint menu, such as `ngroup <leader>T "Toggles"`; `vgroup` and the rest are for the other modes.
- `keysection "TITLE"` starts a group of keys in the list of keys (`, ?`): the bindings after it in the same file are listed under it.
- `highlight ROLE #rrggbb` sets the colour of a theme role.
- `chordname NAME DEGREES` names a chord of your own by its notes from the root up, exactly, as `chordname 8 1 3 5 8` or `chordname sus 1 4 b7`. The name is what follows the root, so `C8` and `Fsus` are typed and shown; it can't start with `b` or `#`, or hold a slash, brackets or a space. Degrees start at 1 and rise, up to 15, with `b` and `#`. An 8 goes with whichever note is lowest, so `C8/E` is E G C E. Your names are tried before the standard ones, which ignore octaves, and of two for the same notes the first defined is shown; defining a name again changes it in its place. `, h f` finds those of three notes or more, exactly as played. A song keeps only the notes, as `C(1 3 5 8)`, so it plays the same anywhere and is shown by whichever names the machine has. None is built in; the supplied `modalrc` has examples to copy.
- `source FILE` runs another command file, found relative to the file running it.

Arguments are separated by spaces. As in a shell, double quotes keep spaces in an argument, with `\"` for a quote and `\\` for a backslash. A map command's keys are taken as they are, since `"` is itself a key.

### Keys

Keys are written as in Vim. A typed character stands for itself (`j`, `G`, `$`); `<` is written `<lt>` and space `<Space>`. Other keys go in angle brackets: `<Esc>`, `<Tab>`, `<CR>`, `<BS>`, `<Del>`, `<Insert>`, `<Up>`, `<Down>`, `<Left>`, `<Right>`, `<Home>`, `<End>`, `<PageUp>`, `<PageDown>`, `<F1>` to `<F12>`, and the keypad's `<kPlus>`, `<kMinus>` and `<k0>` to `<k9>`, which arrive only with Ctrl or Alt (otherwise the keypad types its characters). Modifiers come first: `C-` for Ctrl, `A-` (or `M-`) for Alt, `S-` for Shift, as in `<C-d>`, `<S-Tab>` and `<C-S-d>`. With Ctrl or Alt, a letter is the same in either case, so Ctrl-Shift-d is written `<C-S-d>`. A sequence of keys is written one after another: `gg`, `<C-w>j`. `<leader>` is the leader key, comma unless the `leader` setting names another: `nmap <leader>n note-default`. It's matched to the setting as you type, so changing `leader` moves every leader binding, the built-in ones too.

When a sequence is bound as well as a longer one starting with it (such as `z` and `zz`), Modal waits up to `timeoutlen` milliseconds for the next key before running the shorter.

After keys that start longer bindings, such as `g`, `z`, `]` or the leader, and after an operator such as `d`, a pause of `hintdelay` milliseconds shows the hint menu above the message row: each key that can come next and what it does, keys that start more marked `+` with their group's title. After an operator it lists what each range and object would take in the view you're in: the objects, the operator's own key first (`d` for `dd`), under "Objects", and the motions under "Motions", side by side with a faint rule between them, or one under the other in a narrow window. Keep typing to go on, or Escape to give the keys up. `set nohints` turns it off.

`, ?` lists every key that does something where the cursor is, in groups (Moving the cursor, Editing fields and so on), each command once with all its keys. Each group is kept whole in one column: one that doesn't fit below the last starts the next column, and only a group longer than a whole column goes on in the next, its title repeated as continued. A binding without a hint isn't listed beside one of the same command that has one, so giving only one of several keys a hint lists that one. `q`, Escape or `?` closes it, and `j` and `k` turn its pages when it needs more than one.

## Text size

`Ctrl-+` and `Ctrl--` make the text a point bigger or smaller, on the main keyboard or the keypad, and `Ctrl-0` goes back to the size your config sets. The window keeps its size and shows more or fewer cells. The new size shows in the status line until the next key. To start at another size, set `fontsize`.

## Settings

| Setting      | Default | Meaning |
|--------------|---------|---------|
| `theme`      | `darker` | The colour theme: `themes/NAME`, or a base16 scheme `themes/NAME.yaml`, in the config directory, or a built-in theme: `darker`, `dark`, `light` or a base16 scheme |
| `font`       | (empty) | A TrueType or OpenType font file, or empty for the built-in JetBrains Mono |
| `fontsize`   | `12`    | The font size in points (4 to 72), before the display's own scaling |
| `minsize`    | `120x30` | The smallest the window can be made, in cells |
| `timeoutlen` | `500`   | How long to wait, in milliseconds, for the rest of a key sequence (0 to 10000) |
| `leader` | `,` | The leader key, which `<leader>` stands for in key bindings: one key, such as `,` or `<Space>` |
| `hints` | `on` | Whether the hint menu shows, after a pause, the keys that can follow those typed |
| `palettelines` | `10` | How many matches the command palette (`Ctrl-p`) shows below what's typed (3 to 40); it's always this high, so the line stays put |
| `hintdelay` | `400` | How long to wait, in milliseconds, before the hint menu shows (0 to 10000; 0 shows it at once) |
| `timingunit` | `grid` | Note-inspector coarse timing units: follow each track’s grid, or a fixed fraction such as `1/16` (1/128 to 8/1); display only |
| `chordwindow` | `30`  | How far apart, in milliseconds, events can start and still be one chord, for `(` and `)` (0 to 1000) |
| `gridadvance` | `off` | Whether `O` in the piano roll moves the cursor on by the grid step (on) or by the note's length (off); `, T g` turns it on and off |
| `audition` | `on` | Whether the piano roll plays a note as the cursor lands on it, and as one is added or moved to a new pitch, for its length but from 150 ms to a second, on the track's port and channel; `, T a` turns it on and off, the status line saying `Audition off` while it is |
| `nudge` | `5` | How far, in milliseconds, `Alt-H` / `Alt-L` nudge a note in the piano roll and `+` / `_` lengthen or shorten it (1 to 1000) |
| `humanizetime` | `10` | How far, in milliseconds, `~` moves a note in time at most, either way (0 to 1000) |
| `humanizevel` | `8` | How far `~` changes a note's velocity at most, either way (0 to 127) |
| `velclip` | `soft` | How velocity changes keep within their limits: `soft`, a relative change (`^ +10`, `^ 120%`, a ramp in percentages) easing off near the limit it goes towards, or `hard`, clipping |
| `pedallift` | `-10` | When the pedalling tools lift the sustain pedal, in milliseconds from a change: negative before it, positive held into it (-1000 to 1000) |
| `pedaldown` | `60` | When the pedalling tools press the sustain pedal again, in milliseconds from a change, after the lift (-1000 to 1000) |
| `quantizepedal` | `follow` | What `q` does with the pedalling of the notes it quantises: `follow` moves it with them, as far from each as it was; `keep` leaves it where it is; `ask` asks each time. Quantise from the transform menu (`, x q`) always asks |
| `velfloor` | `1` | The lowest velocity a change makes a note (1 to 127) |
| `undolevels` | `1000`  | How many changes can be undone (0 to 100000) |
| `ownports`   | `1`     | How many MIDI output ports of its own Modal makes, for other programs such as a plugin host to connect to (0 to 16; Linux only, since Windows can't) |
| `ownportname` | `Modal` | The name of Modal's own ports: one is `Modal`, several are `Modal 1`, `Modal 2` and so on |
| `importch10asdrums` | `on` | Make tracks on channel 10 of an imported MIDI file percussion tracks, as they're read, whether the file is opened or its tracks brought into a song. Nothing else goes by the channel: a track made percussion or not keeps to that whatever channel it's given |
| `thru`       | `on` | Send MIDI input through to armed tracks whose own Thru is on; `, T t` switches it. Held notes and pedals still finish when switched off. This is a machine setting, independent of the song |
| `quantizemarks` | `on` | Whether the piano roll marks where a note of a track quantised as it plays will be heard, when that's far from where it's stored; `, T m` turns it on or off |
| `sustaintails` | `on` | Whether the piano roll draws a thin tail after each note the sustain pedal holds past its end, to where the pedal lifts; `, T s` turns it on or off |
| `sustaintint` | `off` | Whether the piano roll tints its notes faintly wherever the sustain pedal is down; `, T S` turns it on or off |
| `ownmeter` | `on` | Whether the arrangement tints a track's bars where it has a meter of its own, rather than following the song's; `, T b` turns it on or off |
| `notenames` | `on` | Show the pitch or drum name inside piano-roll notes when it fits. `, T n` toggles it |
| `scalerows` | `off` | Tint the piano roll's rows in the key's scale, its tonic's more, rather than shading the black keys'. `zs` or `, T k` toggles it |
| `ghosts` | `on` | Show the ghosts chosen for each track behind the piano roll's notes. `, T G` toggles it, and choosing a ghost turns it on |
| `ghostdrums` | `6` | The most drums shown in the band percussion ghosts have in the piano roll, those played most in the song first (1 to 24). The band takes no more than a third of the space, so a small window can show fewer |
| `chordnames` | `off` | Name the cursor's track's chords in a row of the piano roll's and arrangement's rulers, the chord-name lane. `, T c` toggles it |
| `rewind`     | `on`    | Whether the play-from marker, which Space plays from, stays put when playback stops (`on`), or moves to where it stopped (`off`) |

## Themes

A theme is a command file of `highlight` lines, one for each role. `set theme=NAME` starts again from the default theme, `darker`, then runs `themes/NAME` from the config directory, or else the built-in theme of that name. So a theme of your own only needs the colours it changes, and `highlight` lines after `set theme` change single colours on top of a theme.

A base16 or base24 colour scheme, as YAML in tinted-theming's form or the older one, is a theme too: put it in `themes/` as `NAME.yaml` and `set theme=NAME` gives each role one of its colours (a plain `themes/NAME` comes first if there's both). Eight schemes are built in: `gruvbox-dark-medium`, `gruvbox-light-medium`, `nord`, `dracula`, `solarized-dark`, `solarized-light`, `catppuccin-mocha` and `catppuccin-latte`, from [Tinted Theming](https://github.com/tinted-theming/schemes).

To adjust a scheme in Modal, use [`:theme-import FILE [NAME]`](#the--prompt) to write and select an editable `themes/NAME` file. For example, `:theme-import themes/my-scheme.yaml my-edit` writes `themes/my-edit` with a `highlight` line for every role. After editing that file, run `:set theme=my-edit` to reload it. Tab after `:set theme=` completes theme names without the `.yaml` suffix.

The roles are:

| Role | For |
|------|-----|
| `background`, `text`, `dim`, `accent`, `warning` | the window and its text |
| `message` | a message on the message row, such as the new text size |
| `cursor`, `cursor-text` | the cursor and the text on it |
| `selection` | the background of what's selected |
| `playhead` | the background of what's playing, such as the event list's row |
| `bar`, `bar-text` | the status line and other bars |
| `panel` | the background of the inspector |
| `chrome` | the window around the view (the event list, piano roll or arrangement) and the gaps between bars; the view itself is on `background` |
| `mode`, `mode-text` | the mode indicator, such as NORMAL |
| `track-mute`, `track-solo`, `track-chase`, `track-percussion`, `track-quantize`, `track-arm`, `track-thru`, `toggle-text` | active Mute/Solo/Chase/Percussion/Quant/Arm/Thru button backgrounds and their text |
| `event-sign` | a sign in a ruler for a program change, and the tempo strip |
| `indicator`, `indicator-text` | a status line indicator that's off, and its text |
| `indicator-lit-text` | the text of an indicator that's lit |
| `message-line` | the row above the status line for messages, hints and the `:` prompt (the bar's colour in the built-in themes) |
| `indicator-arm`, `indicator-record-mode`, `indicator-count`, `indicator-click`, `indicator-thru`, `indicator-audition`, `indicator-rewind`, `indicator-input` | each indicator's colour when lit: ARM, REPLACE or OVERDUB, the count-in, CLICK, THRU, AUDITION, REWIND and IN; one in the warning colour uses `warning` |
| `field` | the background of a field free text is typed into, such as a track's name or a port's alias, so it shows as one even when empty, and of a field chosen from a drop-down list |
| `grid-line`, `beat-line`, `bar-line` | lines in timelines |
| `note`, `label` | notes, and labels |
| `note-text` | the name shown inside a piano-roll note |
| `density-1` to `density-4` | how busy a stretch of a track is in the arrangement, from sparse to dense |
| `own-meter` | laid over a track's bars in the arrangement, partly transparent, where it has a meter of its own |
| `track-rows` | behind the arrangement's track rows, across the names, buttons and bars |
| `hint-key`, `hint-group` | a key in the hint menu, and a group of keys that leads to more |
| `note-selected` | in the piano roll, the note under the cursor and the notes a selection takes |
| `take-1` through `take-4` | repeating colours for take ranges and event-list take labels |

`:write-config` lists the colours of every role in the theme you've chosen.
