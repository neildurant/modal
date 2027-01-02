// SPDX-License-Identifier: GPL-3.0-or-later

// The transforms, each defined once (decided November 2026, after a code review): its command,
// how it asks and what it asks for, and the function that does it. The menu's keys are the
// modalrc's; the commands are made from this table (see Workspace::commands), in every view.

#include <modal/core/polyrhythm.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <cctype>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::ui
{

std::span<const Workspace::TransformSpec> Workspace::transformSpecs()
{
    // Made once, the settings they share with it (found allocating on every lookup in a code
    // review, November 2026).
    static const std::vector<TransformSpec> specs = []
    {
        using Asks = TransformSpec::Asks;
        const TransformSetting window{.name = "window",
                                      .question = "over a window of",
                                      .answer = "1bar",
                                      .form = "1bar|2bars|1/2",
                                      .values = {"1bar", "2bars", "4bars"},
                                      .lengths = true,
                                      .heading = "Window"};
        const TransformSetting threshold{.name = "threshold",
                                         .question = "only those",
                                         .answer = "all",
                                         .form = "all|>N|<N",
                                         .values = {"all"},
                                         .heading = "Only"};
        // The pedalling tools' times, in milliseconds, the lift and press from their settings.
        const TransformSetting lift{.name = "lift",
                                    .question = "lifting it, in ms from each change",
                                    .answer = "{lift}",
                                    .form = "ms",
                                    .heading = "Lift at",
                                    .least = -10000,
                                    .most = 10000};
        const TransformSetting press{.name = "down",
                                     .question = "and pressing it again at",
                                     .answer = "{press}",
                                     .form = "ms",
                                     .heading = "Press at",
                                     .least = -10000,
                                     .most = 10000};
        return std::vector<TransformSpec>{
            {.name = "transform-transpose",
             .aliases = "transpose",
             .usage = "[SEMITONES] [harmony=yes|no]",
             .description = "Transpose the notes a range or object takes by a number of "
                            "semitones, asking how many (+12, -3); :transpose N those of the "
                            "selection, or else of the cursor's bar; asking whether the key "
                            "moves too where every pitched track's notes do, or as harmony= says",
             .asks = Asks::Once,
             .label = "Transpose {} by how many semitones",
             .examples = "+12, -3",
             .answer = "",
             .apply = &Workspace::applyTranspose},
            {.name = "transform-transpose-key",
             .aliases = "transpose-key",
             .usage = "[DEGREES] [key=KEY]",
             .description = "Transpose the notes a range or object takes by degrees of a key's "
                            "scale, asking for the "
                            "key (the last used, at Enter) and how many (+2, -3); notes "
                            "outside the scale keep their distance above its note below",
             .asks = Asks::Key,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyKeyLine},
            {.name = "transform-invert",
             .aliases = "invert",
             .usage = "[PIVOT]",
             .description =
                 "Invert the notes a range or object takes, mirroring their pitches about a pivot, "
                 "chromatically, asking which (the first note, at Enter)",
             .asks = Asks::Once,
             .label = "Invert {} about",
             .examples = "",
             .answer = "{first}",
             .apply = &Workspace::applyInvert},
            {.name = "transform-invert-key",
             .aliases = "invert-key",
             .usage = "[PIVOT] [key=KEY]",
             .description = "Invert the notes a range or object takes within a key's scale, "
                            "mirroring them by its "
                            "degrees about a pivot, asking for the key and the pivot",
             .asks = Asks::Key,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyKeyLine},
            {.name = "transform-mode",
             .aliases = "mode",
             .usage = "[SCALE] [key=KEY] [harmony=yes|no]",
             .description = "Change the mode of the notes a range or object takes, keeping each "
                            "note's degree on the same tonic, asking for the key they're in and "
                            "the scale to change to (C major to dorian makes each E an Eb and "
                            "each B a Bb); asking whether the song's key changes too where every "
                            "pitched track's notes do, or as harmony= says",
             .asks = Asks::Key,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyKeyLine,
             .first = Choices::Scale},
            {.name = "transform-retrograde",
             .aliases = "retrograde",
             .usage = "",
             .description =
                 "Reverse the order in time of the notes a range or object takes, mirroring their "
                 "rhythm; in a continuous controller lane reverse its held-value contour over "
                 "the target span, refusing unknown values, partial selections and ramp crossings",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyRetrograde},
            {.name = "transform-velocity-lift",
             .aliases = "vel-lift",
             .usage = "[PERCENT]",
             .description = "Lift the velocities of the notes a range or object takes a "
                            "percentage of the way towards 127, keeping their order and "
                            "proportions, asking how far (25%); :vel-lift N% those of the "
                            "selection, or else of the cursor's bar",
             .asks = Asks::Once,
             .label = "Lift the velocities of {} towards 127 by",
             .examples = "",
             .answer = "25%",
             .apply = &Workspace::applyLift},
            {.name = "transform-velocity-lower",
             .aliases = "vel-lower",
             .usage = "[PERCENT]",
             .description = "Lower the velocities of the notes a range or object takes a "
                            "percentage of the way towards the floor (velfloor), keeping "
                            "their order and proportions, asking how far (25%)",
             .asks = Asks::Once,
             .label = "Lower the velocities of {} towards the floor by",
             .examples = "",
             .answer = "25%",
             .apply = &Workspace::applyLift},
            {.name = "transform-velocity-limit",
             .aliases = "vel-limit",
             .usage = "[LOW-HIGH]",
             .description = "Keep the velocities of the notes a range or object takes "
                            "between two values, asking which (20-110)",
             .asks = Asks::Once,
             .label = "Keep the velocities of {} between",
             .examples = "20-110",
             .answer = "",
             .apply = &Workspace::applyLimit},
            {.name = "transform-velocity-ramp",
             .aliases = "vel-ramp",
             .usage = "[FROM-TO]",
             .description = "A crescendo or diminuendo over the notes a range or object "
                            "takes, by time: velocities set from one value to another "
                            "(60-100), or their own scaled from one percentage to another "
                            "(80%-120%)",
             .asks = Asks::Once,
             .label = "Ramp the velocities of {}",
             .examples = "60-100, 80%-120%",
             .answer = "",
             .apply = &Workspace::applyRamp},
            {.name = "transform-velocity-compress",
             .aliases = "vel-compress",
             .usage = "[PERCENT] [window=1bar] [centre=local] [threshold=>N]",
             .description =
                 "Compress the velocities of the notes a range or object takes, pulling each a "
                 "percentage of the way towards the average of those around it "
                 "(50%): evens out the playing, keeping its swells; window= how "
                 "far around (1bar, 2bars, 1/2), centre= local, average or a "
                 "velocity, threshold= only those above (>90) or below (<30)",
             .asks = Asks::InTurn,
             .label = "Compress the velocities of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "by how much",
                           .answer = "50%",
                           .heading = "Amount",
                           .least = 0,
                           .most = 100},
                          window,
                          {.name = "centre",
                           .question = "towards",
                           .answer = "local",
                           .form = "local|average|N",
                           .values = {"local", "average"},
                           .heading = "Centre",
                           .least = 0,
                           .most = 127},
                          threshold},
             .apply = &Workspace::velocityOverTime},
            {.name = "transform-velocity-expand",
             .aliases = "vel-expand",
             .usage = "[PERCENT] [window=1bar] [centre=local] [threshold=>N]",
             .description =
                 "Expand the velocities of the notes a range or object takes, pushing each a "
                 "percentage further from the average of those around it (50%): "
                 "sharpens accents; takes compress's options",
             .asks = Asks::InTurn,
             .label = "Expand the velocities of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "by how much",
                           .answer = "50%",
                           .heading = "Amount",
                           .least = 0,
                           .most = 1000},
                          window,
                          {.name = "centre",
                           .question = "away from",
                           .answer = "local",
                           .form = "local|average|N",
                           .values = {"local", "average"},
                           .heading = "Centre",
                           .least = 0,
                           .most = 127},
                          threshold},
             .apply = &Workspace::velocityOverTime},
            {.name = "transform-velocity-phrase",
             .aliases = "vel-phrase",
             .usage = "[PERCENT] [window=1bar]",
             .description =
                 "Scale the phrase dynamics of the notes a range or object takes: the contour of "
                 "their velocities' averages over a window (130% bigger swells, 70% flatter), each "
                 "note keeping its place on it; asking how much and the window",
             .asks = Asks::InTurn,
             .label = "Scale the phrase dynamics of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "by how much",
                           .answer = "130%",
                           .heading = "Amount",
                           .least = 0,
                           .most = 1000},
                          window},
             .apply = &Workspace::velocityOverTime},
            {.name = "transform-chord-accent",
             .aliases = "chord-accent",
             .usage = "[AMOUNT]",
             .description = "Accent the top note of each chord a range or object takes, up by an "
                            "amount and the "
                            "others down by it (10), to bring out a melody",
             .asks = Asks::Once,
             .label = "Accent the top notes of the chords in {} by",
             .examples = "",
             .answer = "10",
             .apply = &Workspace::velocityInChords},
            {.name = "transform-chord-balance",
             .aliases = "chord-balance",
             .usage = "[BOTTOM-TOP]",
             .description =
                 "Balance each chord a range or object takes by pitch: a straight slope of "
                 "velocities from its lowest note to its highest (70-95), or "
                 "reversed to bring out the bass (95-70)",
             .asks = Asks::Once,
             .label = "Balance the chords in {} from bottom to top",
             .examples = "",
             .answer = "70-95",
             .apply = &Workspace::velocityInChords},
            {.name = "transform-chord-compress",
             .aliases = "chord-compress",
             .usage = "[PERCENT]",
             .description = "Compress each chord a range or object takes, pulling its velocities a "
                            "percentage of "
                            "the way together about their average (50%)",
             .asks = Asks::Once,
             .label = "Compress the chords in {}",
             .examples = "",
             .answer = "50%",
             .apply = &Workspace::velocityInChords},
            {.name = "transform-chord-expand",
             .aliases = "chord-expand",
             .usage = "[PERCENT]",
             .description =
                 "Expand each chord a range or object takes, pushing its velocities a percentage "
                 "further apart about their average (50%)",
             .asks = Asks::Once,
             .label = "Expand the chords in {}",
             .examples = "",
             .answer = "50%",
             .apply = &Workspace::velocityInChords},
            {.name = "transform-voice-invert",
             .aliases = "voice-invert",
             .usage = "[TIMES]",
             .description =
                 "Invert each chord a range or object takes up, its lowest note moved above its "
                 "highest, a number of times (1), or down for a negative number",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-invert-down",
             .aliases = "voice-invert-down",
             .usage = "[TIMES]",
             .description = "Invert each chord a range or object takes down, its highest note "
                            "moved below its lowest, a number of times (1)",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-drop",
             .aliases = "voice-drop",
             .usage = "[2|3]",
             .description = "Drop-2 each chord a range or object takes, its second note from the "
                            "top down an octave, or drop-3 its third",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-drop-3",
             .aliases = "voice-drop-3",
             .usage = "",
             .description = "Drop-3 each chord a range or object takes, its third note from the "
                            "top down an octave",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-close",
             .aliases = "voice-close",
             .usage = "",
             .description = "Close each chord a range or object takes, keeping its lowest note and "
                            "packing the others into the octave above it",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-spread",
             .aliases = "voice-spread",
             .usage = "",
             .description = "Spread each chord a range or object takes, every other note from the "
                            "second lowest up an octave, keeping the bass",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-nearest",
             .aliases = "voice-nearest",
             .usage = "",
             .description = "Voice each chord a range or object takes nearest the chord before "
                            "it, by inversion and octave, starting from the chord before them",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyVoicing},
            {.name = "transform-voice-tensions",
             .aliases = "voice-tensions",
             .usage = "",
             .description = "Choose the tensions of each altered dominant chord object (G7alt) a "
                            "range or object takes, those moving least from the chord before it; "
                            "chosen once, and then kept",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyTensions},
            // Every setting starts afresh each time, from the notes as played, so stepping
            // through voicings while the music plays always comes back to where it began
            // (decided 11 December 2026).
            {.name = "transform-voice",
             .aliases = "voice",
             .usage = "[INVERSIONS] [shape=none|close|spread|drop-2|drop-3] [leading=off|nearest]",
             .description =
                 "Voice each chord a range or object takes: inverted a number of times, up or "
                 "down for a negative number, then shaped, or each led nearest the chord before; "
                 "asking in the settings panel, heard as they change",
             .asks = Asks::InTurn,
             .label = "Voice the chords of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "inverted",
                           .answer = "0",
                           .form = "times, -1 down",
                           .heading = "Inversion",
                           .least = -3,
                           .most = 3,
                           .remembered = false,
                           .asideWhen = "leading=nearest",
                           .asideText = "by chord"},
                          {.name = "shape",
                           .question = "shaped",
                           .answer = "none",
                           .form = "none|close|spread|drop-2|drop-3",
                           .values = {"none", "close", "spread", "drop-2", "drop-3"},
                           .heading = "Shape",
                           .remembered = false},
                          {.name = "leading",
                           .question = "voice leading",
                           .answer = "off",
                           .form = "off|nearest",
                           .values = {"off", "nearest"},
                           .heading = "Leading",
                           .remembered = false,
                           .prompted = false}},
             .apply = &Workspace::applyVoicing},
            {.name = "transform-quantize",
             .aliases = "quantize quantise",
             .usage = "[GRID] [strength=100%] [swing=50%] [move=starts]",
             .description = "Quantise the notes a range or object takes, with a choice of "
                            "grid, strength, swing and what moves (starts, ends, both or lengths)",
             .asks = Asks::InTurn,
             .label = "Quantise {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "to a grid of",
                           .answer = "{grid}",
                           .form = "1/16|1/8t|grid",
                           .values = {"grid"},
                           .lengths = true,
                           .heading = "Grid"},
                          {.name = "strength",
                           .question = "how far onto it",
                           .answer = "100%",
                           .form = "0%-100%",
                           .values = {"100%", "75%", "50%", "25%"},
                           .heading = "Strength"},
                          {.name = "swing",
                           .question = "with a swing of",
                           .answer = "50%",
                           .form = "25%-75%, 50% straight",
                           .values = {"50%", "55%", "60%", "66%"},
                           .heading = "Swing"},
                          {.name = "move",
                           .question = "moving",
                           .answer = "starts",
                           .form = "starts|ends|both|lengths",
                           .values = {"starts", "ends", "both", "lengths"},
                           .heading = "Move"}},
             .apply = &Workspace::quantizeAsked},
            {.name = "transform-stretch",
             .aliases = "stretch",
             .usage = "[RATIO]",
             .description = "Stretch the time of the events a range or object takes about the "
                            "first, asking by "
                            "how much: 2 for half time, 1/2 for double time, or a percentage "
                            "(150%); in the piano roll the notes and chord objects, "
                            "with their pedalling",
             .asks = Asks::Once,
             .label = "Stretch {} by",
             .examples = "2 half time, 1/2 double time, 150%",
             .answer = "",
             .apply = &Workspace::applyStretch},
            {.name = "transform-length",
             .aliases = "length",
             .usage = "[LENGTH]",
             .description = "Set the lengths of the notes and chord objects a range or object "
                            "takes, asking how: "
                            "legato, each held "
                            "until the next but for the last, a length (1/8) or a "
                            "percentage of their own (80%)",
             .asks = Asks::Once,
             .label = "Set the lengths of {} to",
             .examples = "legato, 1/8, 80%",
             .answer = "",
             .apply = &Workspace::applyLength},
            {.name = "transform-legato",
             .aliases = "legato",
             .usage = "",
             .description =
                 "Make the notes a range or object takes legato, each note or chord held until the "
                 "next starts, but for the last, which keeps its length; chord objects likewise, "
                 "each until the next chord object",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::applyLength},
            {.name = "transform-controller-scale",
             .aliases = "ctl-scale",
             .usage = "[ccN|bend|aftertouch] [by=80%|+10|20-100]",
             .description =
                 "Scale continuous controller values by a percentage about their centre, "
                 "an offset or into a new range; resets kept, values clipped; "
                 "pan and balance centred on 64, bend on 0",
             .asks = Asks::InTurn,
             .label = "Scale the controller values of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which",
                           .answer = "{lane}",
                           .form = "cc1|bend|aftertouch",
                           .controls = true,
                           .heading = "Controller",
                           .target = true},
                          {.name = "by",
                           .question = "by how much, about {centre}",
                           .answer = "",
                           .form = "80%|+10|20-100",
                           .heading = "By"}},
             .apply = &Workspace::shapeControlsAsked},
            {.name = "transform-controller-limit",
             .aliases = "ctl-limit",
             .usage = "[ccN|bend|aftertouch] [range=30-110]",
             .description = "Clip continuous controller values to a range, preserving resets; "
                            "defaults to the controller lane's stream when in the lane",
             .asks = Asks::InTurn,
             .label = "Limit the controller values of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which",
                           .answer = "{lane}",
                           .form = "cc1|bend|aftertouch",
                           .controls = true,
                           .heading = "Controller",
                           .target = true},
                          {.name = "range",
                           .question = "between",
                           .answer = "",
                           .form = "30-110|-4096-4096",
                           .heading = "Range"}},
             .apply = &Workspace::shapeControlsAsked},
            {.name = "transform-controller-invert",
             .aliases = "ctl-invert",
             .usage = "[ccN|bend|aftertouch]",
             .description = "Invert continuous controller values: 127 less each, bend negated, "
                            "pan and balance mirrored about 64; includes zero values",
             .asks = Asks::InTurn,
             .label = "Invert the controller values of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which",
                           .answer = "{lane}",
                           .form = "cc1|bend|aftertouch",
                           .controls = true,
                           .heading = "Controller",
                           .target = true}},
             .apply = &Workspace::shapeControlsAsked},
            {.name = "transform-controller-smooth",
             .aliases = "ctl-smooth",
             .usage = "[all|ccN|bend|aftertouch] [strength=50%] [window=1/16]",
             .description = "Smooth existing continuous values towards their stream's mean in a "
                            "centred musical window, keeping times, each gesture's ends and "
                            "every zero reset; no points added, ramps left alone",
             .asks = Asks::InTurn,
             .label = "Smooth the controller values of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which",
                           .answer = "{lane-all}",
                           .form = "all|cc1|bend|aftertouch",
                           .values = {"all"},
                           .controls = true,
                           .heading = "Controller",
                           .target = true},
                          {.name = "strength",
                           .question = "by how much",
                           .answer = "50%",
                           .form = "0-100%",
                           .heading = "Strength",
                           .least = 0,
                           .most = 100},
                          {.name = "window",
                           .question = "over a centred window of",
                           .answer = "1/16",
                           .form = "1/16|1bar|2bars",
                           .values = {"1bar", "2bars"},
                           .lengths = true,
                           .heading = "Window"}},
             .apply = &Workspace::cleanControlsAsked},
            {.name = "transform-controller-dedupe",
             .aliases = "ctl-dedupe",
             .usage = "[all|ccN|bend|aftertouch]",
             .description =
                 "Remove selected continuous values that exactly repeat the known "
                 "held value, including before the selection; keep the first value "
                 "after Reset All Controllers, a program change or SysEx; ramps left alone",
             .asks = Asks::InTurn,
             .label = "Remove repeated controller values from {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which",
                           .answer = "{lane-all}",
                           .form = "all|cc1|bend|aftertouch",
                           .values = {"all"},
                           .controls = true,
                           .heading = "Controller",
                           .target = true}},
             .apply = &Workspace::cleanControlsAsked},
            {.name = "transform-thin",
             .aliases = "thin",
             .usage = "[all|ccN|bend|aftertouch] [per=16] [step=2]",
             .description =
                 "Thin out dense controller, pitch bend and aftertouch data in a range or object, "
                 "asking which, the most to keep a quarter note (16) and the "
                 "smallest change kept (2); each gesture's first and last and every zero "
                 "(including pitch bend centre) kept, "
                 "and never the pedals or other switches",
             .asks = Asks::InTurn,
             .label = "Thin the controllers, bends and aftertouch of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which",
                           .answer = "all",
                           .form = "all|cc1|bend|aftertouch",
                           .values = {"all", "bend", "aftertouch", "cc1", "cc2", "cc7", "cc10",
                                      "cc11"},
                           .heading = "Data",
                           .target = true},
                          {.name = "per",
                           .question = "keeping at most this many a quarter note",
                           .answer = "16",
                           .form = "1-96",
                           .heading = "Per quarter",
                           .least = 1,
                           .most = 96},
                          {.name = "step",
                           .question = "and changes of at least",
                           .answer = "2",
                           .form = "0-64, in value",
                           .heading = "Least change",
                           .least = 0,
                           .most = 64}},
             .apply = &Workspace::thinAsked},
            {.name = "transform-filter",
             .aliases = "filter",
             .usage = "[QUERY]",
             .description =
                 "Delete the events a range or object takes that match a query, as / writes them "
                 "(vel<20, cc7); given none, a panel's fields say which, the search's to "
                 "start with",
             .asks = Asks::Once,
             .label = "Delete the events of {} matching",
             .examples = "vel<20, cc7",
             .answer = "{search}",
             .apply = &Workspace::applyFilter},
            {.name = "transform-polyrhythm",
             .aliases = "polyrhythm",
             .usage = "[NOTES] [over=range|each bar|each beat] [length=full]",
             .description =
                 "Fill a range or object with evenly spaced notes at the cursor's pitch, as 5 "
                 "against 4 or 7 over two bars, adding to what's there; asking how many, whether "
                 "over the range, each bar or each beat of it, and how long (full, up to the "
                 "next, or a note length)",
             .asks = Asks::InTurn,
             .label = "Polyrhythm over {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "how many notes",
                           .answer = "5",
                           .form = "1 to 128",
                           .heading = "Notes",
                           .least = 1,
                           .most = core::Polyrhythm::kMaxNotes},
                          {.name = "over",
                           .question = "spread over",
                           .answer = "range",
                           .form = "range|each bar|each beat",
                           .values = {"range", "each bar", "each beat"},
                           .heading = "Over"},
                          {.name = "length",
                           .question = "each lasting",
                           .answer = "full",
                           .form = "full|1/16",
                           .values = {"full"},
                           .lengths = true,
                           .heading = "Length"}},
             .apply = &Workspace::applyPolyrhythm},
            {.name = "transform-split",
             .aliases = "split",
             .usage = "[NOTE] [side=above] [to=TRACK]",
             .description =
                 "Split the notes a range or object takes at a note, moving it and those above, or "
                 "those below, to another track, asking at which note, which side "
                 "and which track; a new name makes a new track",
             .asks = Asks::InTurn,
             .label = "Split {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "at",
                           .answer = "{split-at}",
                           .form = "a note",
                           .heading = "At",
                           .remembered = false},
                          {.name = "side",
                           .question = "moving",
                           .answer = "above",
                           .form = "above|below",
                           .values = {"above", "below"},
                           .heading = "Side"},
                          {.name = "to",
                           .question = "to the track",
                           .answer = "{track}",
                           .form = "a track, or a new one's name",
                           .tracks = true,
                           .heading = "To track",
                           .target = true}},
             .apply = &Workspace::splitAsked},
            {.name = "transform-remap",
             .aliases = "remap",
             .usage = "[type=program|controller|note] [ccN|NOTE|program N] "
                      "[to=ccN|NOTE|program N]",
             .description =
                 "Remap a controller (cc1 to cc11), a note (C1 to D1) or program-change events "
                 "(program 5 to program 12, 0 to 127) in a range or object, asking the type, "
                 "then from and to which of that type; bank messages and track setup left alone",
             .asks = Asks::InTurn,
             .label = "Remap {}",
             .examples = "",
             .answer = "",
             // The forms of from and to follow the type (remapForm); those typed in full, as
             // cc1 or program 5, say their type, which isn't then asked.
             .settings = {{.name = "type",
                           .question = "type",
                           .answer = "{remap-type}",
                           .form = "controller|note|program",
                           .values = {"controller", "note", "program"},
                           .heading = "Type",
                           .listed = true},
                          {.name = "",
                           .question = "from {type}",
                           .answer = "{remap-from}",
                           .form = "cc1|C1|5",
                           .heading = "From",
                           .target = true},
                          {.name = "to",
                           .question = "to {type}",
                           .answer = "",
                           .form = "cc11|D1|12",
                           .heading = "To",
                           .target = true}},
             .apply = &Workspace::remapAsked},
            {.name = "transform-pedal-repedal",
             .aliases = "repedal",
             .usage = "[follow=struck|harmony] [lift=-10ms] [down=60ms]",
             .description = "Re-pedal the range: its sustain replaced by a pedal down just after "
                            "its first chord, "
                            "lifted and pressed again around each chord change, and lifted as "
                            "its last notes end; asking whether a change is anything struck or the "
                            "harmony changing, and how long before and after",
             .asks = Asks::InTurn,
             .label = "Re-pedal {} at its chord changes",
             .examples = "",
             .answer = "",
             .settings = {{.name = "follow",
                           .question = "following",
                           .answer = "struck",
                           .form = "struck|harmony",
                           .values = {"struck", "harmony"},
                           .heading = "Follow"},
                          lift,
                          press},
             .apply = &Workspace::pedalAsked},
            {.name = "transform-pedal-each",
             .aliases = "pedal-each",
             .usage = "[bar|beat] [lift=-10ms] [down=60ms]",
             .description = "Pedal the range afresh on each bar or beat, its sustain replaced; "
                            "asking which, and how "
                            "long before and after each line",
             .asks = Asks::InTurn,
             .label = "Pedal {} afresh",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "on each",
                           .answer = "bar",
                           .form = "bar|beat",
                           .values = {"bar", "beat"},
                           .heading = "Each"},
                          lift,
                          press},
             .apply = &Workspace::pedalAsked},
            {.name = "transform-pedal-retime",
             .aliases = "retime",
             .usage = "[lift=-10ms] [down=60ms] [near=200ms]",
             .description = "Re-time the range's performed sustain: each lift and press near a "
                            "chord change moved to "
                            "just before and after it, the rest left as played",
             .asks = Asks::InTurn,
             .label = "Re-time the pedalling of {}",
             .examples = "",
             .answer = "",
             .settings = {lift,
                          press,
                          {.name = "near",
                           .question = "moving those within",
                           .answer = "200ms",
                           .form = "ms of a change",
                           .heading = "Near",
                           .least = 0,
                           .most = 10000}},
             .apply = &Workspace::pedalAsked},
            {.name = "transform-pedal-clean",
             .aliases = "pedal-clean",
             .usage = "[flicker=30ms]",
             .description =
                 "Clean up the range's pedalling: exact repeats removed and flicker, a lift "
                 "and a press "
                 "again within a few milliseconds, merged; the first and last "
                 "events kept",
             .asks = Asks::InTurn,
             .label = "Clean up the pedalling of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "flicker",
                           .question = "merging flicker within",
                           .answer = "30ms",
                           .form = "ms between a lift and a press",
                           .heading = "Flicker",
                           .least = 0,
                           .most = 10000}},
             .apply = &Workspace::pedalAsked},
            {.name = "transform-pedal-clear",
             .aliases = "pedal-clear",
             .usage = "[sustain|sostenuto|soft|all]",
             .description = "Clear a pedal from the range, lifting it at the start if it's down "
                            "there and pressing it "
                            "again at the end if it was down there",
             .asks = Asks::InTurn,
             .label = "Clear the pedalling of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "which pedal",
                           .answer = "sustain",
                           .form = "sustain|sostenuto|soft|all",
                           .values = {"sustain", "sostenuto", "soft", "all"},
                           .heading = "Pedal"}},
             .apply = &Workspace::pedalAsked},
            {.name = "transform-pedal-offset",
             .aliases = "pedal-offset",
             .usage = "[MS]",
             .description = "Move every pedal change in the range later by some milliseconds, or "
                            "earlier (-20ms)",
             .asks = Asks::InTurn,
             .label = "Offset the pedalling of {}",
             .examples = "",
             .answer = "",
             .settings = {{.name = "",
                           .question = "by",
                           .answer = "20ms",
                           .form = "ms, -20ms earlier",
                           .heading = "By",
                           .least = -10000,
                           .most = 10000}},
             .apply = &Workspace::pedalAsked},
            {.name = "transform-pedal-bake",
             .aliases = "pedal-bake",
             .usage = "",
             .description = "Bake the range's sustain into its notes: each note held by the "
                            "pedal lengthened to where it "
                            "lifts, and the sustain then cleared",
             .asks = Asks::Nothing,
             .label = "",
             .examples = "",
             .answer = "",
             .apply = &Workspace::pedalAsked},
        };
    }();
    return specs;
}

const Workspace::TransformSpec* Workspace::findTransform(std::string_view name)
{
    const auto specs = transformSpecs();
    const auto found = std::ranges::find(specs, name, &TransformSpec::name);
    return found != specs.end() ? &*found : nullptr;
}

std::span<const TransformSetting> transformSettings(std::string_view command)
{
    const auto* spec = Workspace::findTransform(command);
    return spec != nullptr ? std::span<const TransformSetting>{spec->settings}
                           : std::span<const TransformSetting>{};
}

bool settingSetAside(const TransformSetting& setting,
                     std::span<const std::pair<std::string, std::string>> answers)
{
    const auto equals = setting.asideWhen.find('=');
    if (equals == std::string_view::npos)
        return false;
    const auto name = setting.asideWhen.substr(0, equals);
    const auto value = setting.asideWhen.substr(equals + 1);
    const auto same = [](char a, char b)
    {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    };
    return std::ranges::any_of(
        answers, [&](const auto& answer)
        { return answer.first == name && std::ranges::equal(answer.second, value, same); });
}

} // namespace modal::ui
