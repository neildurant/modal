// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/document.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

// Eight bars of 4/4 in sections A (bars 1-2), B (3-5) and C (6-8), and two tracks, Bass and
// Lead, each with a note starting each bar.
core::Song sectioned(core::Ppqn ppqn)
{
    const auto bar = ppqn.whole();
    core::Song song{ppqn};
    for (const auto& [name, low] : {std::pair{"Bass", 40}, std::pair{"Lead", 60}})
    {
        const auto id = song.addTrack(name);
        song.updateEvents(id,
                          [&](core::EventList& events)
                          {
                              for (int i = 0; i < 8; ++i)
                              {
                                  events.insert(
                                      {i * bar, core::Note{static_cast<std::uint8_t>(low + i), 100,
                                                           ppqn.quarter()}});
                              }
                          });
    }
    song.renameSection(0, "A");
    song.splitSection(2 * bar, "B");
    song.splitSection(5 * bar, "C");
    return song;
}

// The song in a workspace of 120 by 30 cells, in the arrangement.
struct Selecting
{
    explicit Selecting(core::Ppqn ppqn = core::kPpqn)
        : bar{ppqn.whole()}
        , document{sectioned(ppqn)}
    {
        registry.add(windowCommands());
        ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
    }

    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            ws.handle(Key::typed(key), 0);
        }
    }
    void press(NamedKey key) { ws.handle(Key::of(key), 0); }

    // The selection as the status line has it, or empty if there's none.
    std::string selected() const { return ws.arrangement().selectionStatus().value_or(""); }
    std::string bars(int first, int last) const
    {
        return barsText(document.song().meter(), (first - 1) * bar, last * bar) + " on every track";
    }

    core::Tick bar;
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("v in the arrangement selects bars on every track, following the cursor")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"lv");
    CHECK(s.ws.mode() == Mode::Visual);
    CHECK(s.selected() == s.bars(2, 2));
    s.type(U"2l");
    CHECK(s.selected() == s.bars(2, 4));
    s.type(U"j"); // onto the lead: still every track
    CHECK(s.selected() == s.bars(2, 4));
    s.type(U"3h"); // back past where it started
    CHECK(s.selected() == s.bars(1, 2));

    // o goes to the other end.
    s.type(U"o");
    CHECK(s.ws.arrangement().page().bar() == 2);
    CHECK(s.selected() == s.bars(1, 2));

    // The status line says so.
    const auto frame = s.ws.frame();
    std::u32string status;
    for (const auto& run : frame.back().text)
    {
        status += run.text;
    }
    CHECK(status.find(U" VISUAL ") != std::u32string::npos);

    // Escape, or v again, ends it; gv selects it again, the cursor where it was.
    s.press(NamedKey::Escape);
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.selected().empty());
    s.type(U"G");
    s.type(U"gv");
    CHECK(s.ws.mode() == Mode::Visual);
    CHECK(s.selected() == s.bars(1, 2));
    CHECK(s.ws.arrangement().page().bar() == 2);
    s.type(U"v");
    CHECK(s.ws.mode() == Mode::Normal);
}

TEST_CASE("Expand-region in the piano roll grows by musical scope and restores exact objects")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto beat = ppqn.quarter();
    const auto bass = s.document.song().tracks()[0]->id();
    s.document.edit("Add notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(bass,
                                          [&](core::EventList& events)
                                          {
                                              events.insert({0, core::Note{43, 90, 2 * beat}});
                                              events.insert({beat / 2, core::Note{45, 90, beat}});
                                              events.insert({2 * beat, core::Note{46, 90, beat}});
                                          });
                    });
    s.ws.refresh();
    s.type(U"gr");
    const SongCursor start{bass, 0, 40};
    s.ws.pianoRoll().setCursor(start);
    const auto span = [&] { return s.ws.pianoRoll().selectionSpan(); };

    s.type(U"]v");
    CHECK(s.ws.message() == "Selected note");
    CHECK(s.ws.mode() == Mode::Visual);
    s.type(U"]v");
    CHECK(s.ws.message() == "Selected chord");
    CHECK(span() == std::pair{core::Tick{0}, 2 * beat});
    s.type(U"zi]v");
    CHECK(s.ws.message() == "Selected beat");
    CHECK(span() == std::pair{core::Tick{0}, beat});
    s.type(U"]v]v]v");
    CHECK(s.ws.message() == "Selected track");
    CHECK(span() == std::pair{core::Tick{0}, s.document.song().end()});
    s.type(U"[v[v[v");
    CHECK(span() == std::pair{core::Tick{0}, beat});
    s.type(U"y");
    CHECK(s.ws.registerEvents().size() == 3);

    s.ws.pianoRoll().setCursor(start);
    s.type(U"]v]v]v[vy");
    REQUIRE(s.ws.registerEvents().size() == 2);
    CHECK(std::get<core::Note>(s.ws.registerEvents().back().data).pitch == 43);
    s.ws.pianoRoll().setCursor(start);
    s.type(U"]v]v[v[v");
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.ws.pianoRoll().cursor() == start);

    // An arpeggiated chord can start either side of a beat line.
    const auto beforeBeat = beat - beat / 32;
    s.document.edit("Cross the beat", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(bass,
                                          [&](core::EventList& events)
                                          {
                                              events.insert({beforeBeat, core::Note{50, 90, beat}});
                                              events.insert({beat, core::Note{52, 90, beat}});
                                          });
                    });
    s.ws.refresh();
    s.ws.pianoRoll().setCursor({bass, beforeBeat, 50});
    s.type(U"]v]v");
    REQUIRE(s.ws.message() == "Selected chord");
    s.type(U"]v");
    CHECK(s.ws.message() == "Selected bar");
    s.type(U"[vy");
    CHECK(s.ws.registerEvents().size() == 2);
}

TEST_CASE("Expand-region keeps the arrangement selection's tracks and skips a section it crosses")
{
    Selecting s;
    s.type(U"3l]v");
    CHECK(s.selected() == "bar 4 of Bass");
    s.type(U"]v");
    CHECK(s.selected() == "bars 3–5 of Bass");
    s.type(U"]v[v[v");
    CHECK(s.selected() == "bar 4 of Bass");
    s.type(U"[v");
    CHECK(s.ws.arrangement().page().bar() == 4);
    CHECK(s.ws.mode() == Mode::Normal);

    s.type(U"gglvl]v"); // bars 2–3, across a section boundary, on every track
    CHECK(s.selected() == s.bars(1, 8));
    s.type(U"[v");
    CHECK(s.selected() == s.bars(2, 3));
    s.type(U"]vh[v");
    CHECK(s.ws.message() == "No earlier selection to restore");
    CHECK(s.selected() == s.bars(1, 7));

    s.press(NamedKey::Escape);
    s.type(U"gsgg]v]v");
    CHECK(s.ws.message() == "Selected whole song");
    s.type(U"y");
    REQUIRE(s.ws.registerArea().tracks.size() == 2);
    CHECK(s.ws.registerArea().tracks[0].size() == 8);
    CHECK(s.ws.registerArea().tracks[1].size() == 8);
}

TEST_CASE("Expand-region in the event list skips empty or identical scopes")
{
    Selecting s;
    s.type(U"gegg");
    const auto& rows = s.ws.eventList().list().rows();
    const auto first = std::ranges::find(rows, RowKind::Event, &EventRow::kind);
    REQUIRE(first != rows.end());
    if (first != rows.begin())
        s.type(decodeUtf8(std::to_string(first - rows.begin())) + U"j");
    s.type(U"]v");
    CHECK(s.ws.message() == "Selected event");
    s.type(U"]v");
    CHECK(s.ws.message() == "Selected section");
    s.type(U"[vy");
    CHECK(s.ws.registerEvents().size() == 1);
}

TEST_CASE("an object in Visual mode selects what an operator takes with it, on this track")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"3lv"); // bar 4, in B
    s.type(U"is");
    CHECK(s.selected() == "bars 3–5 of Bass");
    s.type(U"l"); // and on from its end
    CHECK(s.selected() == "bars 3–6 of Bass");
    s.type(U"ib");
    CHECK(s.selected() == "bar 6 of Bass");
    s.type(U"in");
    CHECK(s.ws.message() == "There's no single note or chord here to select");
    CHECK(s.selected() == "bar 6 of Bass");
}

TEST_CASE("the selection is drawn across every track, in place of the cursor's bar")
{
    Selecting s;
    const auto widest = [&]
    {
        int width = 0;
        int height = 0;
        for (const auto& region : s.ws.frame())
        {
            for (const auto& shape : region.under)
            {
                if (shape.role == Role::Selection && shape.rect.width > width)
                {
                    width = shape.rect.width;
                    height = shape.rect.height;
                }
            }
        }
        return std::pair{width, height};
    };
    const auto [barWidth, tracksHeight] = widest(); // the cursor's bar
    s.type(U"v2l");
    const auto [width, height] = widest();
    CHECK(width > 2 * barWidth);
    CHECK(height == tracksHeight);
}

TEST_CASE("keys bound to nothing in Visual mode say so, and it goes on")
{
    Selecting s;
    s.type(U"vZ");
    CHECK(s.ws.message() == "Z isn't a key here");
    CHECK(s.ws.mode() == Mode::Visual);
}

namespace
{

// A track's notes' pitches, in order, counting tracks from 0.
std::vector<int> pitches(const core::Document& document, std::size_t track)
{
    std::vector<int> found;
    const auto& song = document.song();
    for (const auto& event : song.events(song.tracks()[track]->id()).all())
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
        {
            found.push_back(note->pitch);
        }
    }
    return found;
}

std::vector<std::string> sections(const core::Document& document)
{
    std::vector<std::string> names;
    for (const auto& section : document.song().sections())
    {
        names.push_back(section->name());
    }
    return names;
}

using Pitches = std::vector<int>;

} // namespace

TEST_CASE("d, y and the other operators act on the selection at once, ending Visual mode")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"lvld"); // bars 2-3
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(pitches(s.document, 0) == Pitches{40, 43, 44, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{60, 63, 64, 65, 66, 67});
    CHECK(s.document.song().end() == 8 * s.bar); // contents only
    s.type(U"u");
    CHECK(s.ws.message() == "Undid: Delete " + s.bars(2, 3));
    s.type(U"gglvlx"); // x as d
    CHECK(pitches(s.document, 0) == Pitches{40, 43, 44, 45, 46, 47});
    s.type(U"u");

    // The count before an operator is how far, as in Normal mode.
    s.type(U"ggv2l2>");
    CHECK(pitches(s.document, 0) == Pitches{42, 43, 44, 43, 44, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{62, 63, 64, 63, 64, 65, 66, 67});
    CHECK(s.ws.mode() == Mode::Normal);
    s.type(U"u");

    // y yanks it, as bars on every track.
    s.type(U"ggvly");
    CHECK(s.ws.registerArea().tracks.size() == 2);
    CHECK(s.ws.mode() == Mode::Normal);
}

TEST_CASE("D closes up within each section whatever made the selection; :bar-delete takes bars "
          "out of the song")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
    s.type(U"lvlD"); // bars 2-3, across A's end and B's start, on every track
    CHECK(pitches(s.document, 0) == Pitches{40, 43, 44, 45, 46, 47});
    CHECK(s.document.song().end() == 8 * s.bar); // the song as long as it was
    CHECK(sections(s.document) == std::vector<std::string>{"A", "B", "C"});
    s.type(U"u");

    // Out of the song: the bars go, and it's two shorter.
    s.type(U"gglvl:bar-delete");
    s.press(NamedKey::Enter);
    CHECK(pitches(s.document, 0) == Pitches{40, 43, 44, 45, 46, 47});
    CHECK(s.document.song().end() == 6 * s.bar);
    s.type(U"u");
    CHECK(s.document.song().end() == 8 * s.bar);
}

TEST_CASE("p puts the register in the selection's place, as one undo step")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"yy");    // bar 1 of the bass
    s.type(U"3lvlp"); // over bars 4-5
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 42, 40, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{60, 61, 62, 65, 66, 67});
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.ws.registerArea().tracks.front().size() == 1); // it keeps what it had
    s.type(U"u");
    CHECK(s.ws.message() == "Undid: Put over " + s.bars(4, 5));
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 42, 43, 44, 45, 46, 47});
}

TEST_CASE("A refused Visual put preserves notes, registers and undo history")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto put = GENERATE(as<std::u32string>{}, U"p", U"P");
    const bool cut = GENERATE(false, true);
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto track = song.addTrack("Piano");
    song.updateEvents(track,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{60, 100, q / 2}});
                          events.insert({q, core::Note{60, 100, q}});
                          events.insert({q, core::Note{62, 100, q}});
                      });
    Selecting s{ppqn};
    s.document.replace(song, std::nullopt);
    s.ws.showSong();
    s.type(U"gr");
    s.ws.pianoRoll().setCursor({.track = track, .tick = 0, .pitch = 60});
    s.type(U"Y>>");
    const auto redone = s.document.song();
    s.type(U"u");
    REQUIRE(s.document.canRedo());
    REQUIRE_FALSE(s.document.modified());
    const auto reg = s.ws.registerArea();

    s.ws.pianoRoll().setCursor({.track = track, .tick = cut ? q + q / 4 : q, .pitch = 62});
    if (cut)
    {
        s.ws.handle(Key::typed(U'v', kCtrl), 0);
        s.type(U"|"); // cutting D4 must also be undone when C4 cannot be put
    }
    else
    {
        s.type(U"vin");
    }
    const auto at = s.ws.pianoRoll().place();
    int heard = 0;
    s.document.setListener([&](const core::Song&) { ++heard; });
    s.type(put);
    CHECK(s.ws.refused());
    CHECK(heard == 0); // neither the deletion nor putting it back
    CHECK(s.ws.message().find("C4") != std::string::npos);
    CHECK_FALSE(s.ws.message().starts_with("Put "));
    CHECK(s.document.song() == song);
    CHECK(s.ws.registerArea() == reg);
    CHECK(s.ws.pianoRoll().place() == at);
    CHECK_FALSE(s.document.modified());
    CHECK_FALSE(s.document.canUndo());
    REQUIRE(s.document.canRedo());
    s.document.redo();
    CHECK(s.document.song() == redone);
}

TEST_CASE("A Visual put is heard once, and a refused one not at all")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    {
        // Over bars on the tracks, and over a section on the strip: a delete then a put.
        const auto keys = GENERATE(as<std::u32string>{}, U"yy3lvlp", U"yy3lvlP", U"gsYlvp");
        Selecting s{ppqn};
        int heard = 0;
        s.document.setListener([&](const core::Song&) { ++heard; });
        s.type(keys);
        CHECK(s.ws.message().starts_with("Put "));
        CHECK(heard == 1);
        REQUIRE(s.document.undo());
        CHECK_FALSE(s.document.canUndo());
    }
}

TEST_CASE("A Visual put stops if its deletion is refused")
{
    Selecting s;
    const auto before = s.document.song();
    s.type(U"gsY");
    const auto reg = s.ws.registerArea();
    int heard = 0;
    s.document.setListener([&](const core::Song&) { ++heard; });
    s.type(U"viep"); // deleting every section would leave no section
    CHECK(s.ws.refused());
    CHECK(heard == 0);
    CHECK(s.ws.message() == "A song keeps at least one section");
    CHECK(s.document.song() == before);
    CHECK(s.ws.registerArea() == reg);
    CHECK_FALSE(s.document.canUndo());
    CHECK_FALSE(s.document.modified());
}

TEST_CASE("v in the piano roll selects time at every pitch, on the cursor's track")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"grv}"); // bar 1's start to bar 2's first grid step
    REQUIRE(s.ws.mode() == Mode::Visual);
    CHECK(s.ws.pianoRoll().selectionStatus().value_or("").ends_with(" in Bass"));
    s.type(U"d");
    CHECK(pitches(s.document, 0) == Pitches{42, 43, 44, 45, 46, 47});
    CHECK(pitches(s.document, 1).size() == 8); // only the cursor's track
    s.type(U"u");

    // The other operators.
    s.type(U"ggv}>");
    CHECK(pitches(s.document, 0) == Pitches{41, 42, 42, 43, 44, 45, 46, 47});
    s.type(U"u");

    // An object selects exactly what it takes: vin the note, vis the section.
    s.ws.pianoRoll().setCursor(
        {.track = s.document.song().tracks()[0]->id(), .tick = 0, .pitch = 40});
    s.type(U"vin");
    CHECK(s.ws.pianoRoll().selectionSpan() == std::pair{core::Tick{0}, ppqn.quarter()});
    s.press(NamedKey::Escape);

    // D takes the time out of this track, closing the gap as far as the section's end.
    s.type(U"3}vis");
    CHECK(s.ws.pianoRoll().selectionSpan() == std::pair{2 * s.bar, 5 * s.bar});
    s.type(U"D");
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 45, 46, 47});
    CHECK(pitches(s.document, 1).size() == 8);
    CHECK(s.document.song().end() == 8 * s.bar);
}

TEST_CASE("v in the event list selects rows of events")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto bass = s.document.song().tracks()[0]->id();
    const auto at = [&](core::Tick tick)
    { s.ws.eventList().setCursor({.track = bass, .tick = tick, .pitch = std::nullopt}); };
    s.type(U"ge");
    const auto& list = s.ws.eventList();
    while (list.list().rows()[list.row()].kind != RowKind::Event) // past the section's rows
    {
        s.type(U"j");
    }
    s.type(U"vj");
    CHECK(s.ws.eventList().selectionStatus() == "2 events in Bass");
    s.type(U"d");
    CHECK(pitches(s.document, 0) == Pitches{42, 43, 44, 45, 46, 47});
    s.type(U"u");

    // An object selects its rows; D, taking time out, isn't for the event list.
    at(3 * s.bar); // the note in bar 4, in B
    s.type(U"vis");
    CHECK(s.ws.eventList().selectionStatus() == "3 events in Bass");
    s.type(U"D");
    CHECK(s.ws.message().starts_with("D takes time out"));
    CHECK(pitches(s.document, 0).size() == 8);
    at(3 * s.bar);
    s.type(U"vis>");
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 43, 44, 45, 45, 46, 47});
}

TEST_CASE("Chord selections show and transform only their notes through keys or the colon line")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto count = GENERATE(as<std::u32string>{}, U"", U"2");
    const auto query = GENERATE(as<std::u32string>{}, U"cc1", U"vel>0");
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto track = song.addTrack("Chords");
    song.updateEvents(track,
                      [&](core::EventList& events)
                      {
                          for (const auto at : {core::Tick{0}, q})
                          {
                              events.insert({at, core::Note{60, 100, q / 4}});
                              events.insert({at + q / 96, core::ControlChange{1, 127}});
                              events.insert({at + q / 48, core::Note{64, 100, q / 4}});
                          }
                      });
    const auto run = [&](bool colon)
    {
        Selecting s{ppqn};
        s.document.replace(song, std::nullopt);
        s.ws.showSong();
        s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
        s.type(U"ge");
        auto& list = s.ws.eventList();
        list.setCursor({.track = track, .tick = 0, .pitch = 60});
        s.type(U"v" + count + U"ic");
        CHECK(list.selectionStatus() ==
              (count.empty() ? "2 events in Chords" : "4 events in Chords"));

        Frame frame;
        list.addRegions(frame);
        const auto rows = list.list().rows();
        for (auto row = list.top(); row < rows.size(); ++row)
        {
            if (rows[row].kind != RowKind::Event)
            {
                continue;
            }
            const int y = static_cast<int>(row - list.top() + 1) * kCell.height;
            const bool selected = std::ranges::any_of(
                frame.front().text, [y](const TextRun& text)
                { return text.y == y && text.style.background == Role::Selection; });
            const auto& event = song.events(track)[rows[row].index];
            CHECK(selected == (event.isNote() && (!count.empty() || event.tick < q)));
        }

        const bool panel = !colon; // which the keys open, on notes' Pitch
        s.type(panel ? U"!f" : U":filter ");
        if (panel && query == U"cc1")
        {
            s.ws.handle(Key::of(NamedKey::Tab, kShift), 0); // back to Type
            s.press(NamedKey::Down);
        }
        if (panel)
            s.press(NamedKey::Tab); // to Velocity, or Number
        s.type(query);
        s.ws.handle(panel ? Key::of(NamedKey::Enter, kCtrl) : Key::of(NamedKey::Enter), 0);
        const std::size_t expected = query == U"cc1" ? 6 : count.empty() ? 4 : 2;
        CHECK(s.document.song().events(track).size() == expected);
        return s.document.song();
    };
    CHECK(run(true) == run(false));
}

TEST_CASE("v on the section strip selects sections, and the operators take them")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"gsvl");
    CHECK(s.ws.arrangement().selectionStatus() == "2 sections from A");
    s.type(U"d");
    CHECK(sections(s.document) == std::vector<std::string>{"C"});
    s.type(U"u");

    // The other operators change their events on every track.
    s.type(U"ggvl>");
    CHECK(pitches(s.document, 0) == Pitches{41, 42, 43, 44, 45, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{61, 62, 63, 64, 65, 65, 66, 67});
    s.type(U"u");

    // p puts the register's sections in their place.
    s.type(U"$Y"); // C
    s.type(U"ggvlp");
    CHECK(sections(s.document).size() == 2);
    CHECK(s.document.song().end() == 6 * s.bar);
    CHECK(pitches(s.document, 0) == Pitches{45, 46, 47, 45, 46, 47});
    s.type(U"u");
    CHECK(sections(s.document) == std::vector<std::string>{"A", "B", "C"});
}

TEST_CASE("^ on a selection asks how to change the velocity, then changes it")
{
    Selecting s;
    s.type(U"grv}^");
    REQUIRE(s.ws.mode() == Mode::CommandLine);
    CHECK(s.ws.pianoRoll().selectionSpan()); // still shown while it asks
    s.type(U"80");
    s.press(NamedKey::Enter);
    const auto& song = s.document.song();
    const auto& events = song.events(song.tracks()[0]->id());
    CHECK(std::get<core::Note>(events[0].data).velocity == 80);
    CHECK(std::get<core::Note>(events[1].data).velocity == 80);
    CHECK(std::get<core::Note>(events[2].data).velocity == 100);
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK_FALSE(s.ws.pianoRoll().selectionSpan());

    // Escape at the prompt ends it too, changing nothing.
    s.type(U"ggv}^");
    CHECK(s.ws.pianoRoll().selectionSpan());
    s.press(NamedKey::Escape);
    CHECK_FALSE(s.ws.pianoRoll().selectionSpan());
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(std::get<core::Note>(events[0].data).velocity == 80);
}

TEST_CASE("in the piano roll the notes a selection takes, and the current one, stand out")
{
    Selecting s;
    const auto standing = [&]
    {
        int count = 0;
        for (const auto& region : s.ws.frame())
        {
            for (const auto& shape : region.under)
            {
                count += shape.role == Role::NoteSelected ? 1 : 0;
            }
        }
        return count;
    };
    s.type(U"gr");
    s.ws.pianoRoll().setCursor(
        {.track = s.document.song().tracks()[0]->id(), .tick = 0, .pitch = 40});
    const auto one = standing(); // the current note: its start, body and lane bar
    CHECK(one > 0);
    s.type(U"v}");
    CHECK(standing() == 2 * one); // and the note in bar 2
    s.press(NamedKey::Escape);

    // Selecting leftwards, the cursor on a note starting before the selection: only the
    // notes it takes stand out, not that one.
    s.ws.pianoRoll().setCursor(
        {.track = s.document.song().tracks()[0]->id(), .tick = s.bar + s.bar / 4, .pitch = 41});
    s.type(U"v");
    s.ws.pianoRoll().setCursor(
        {.track = s.document.song().tracks()[0]->id(), .tick = s.bar / 16, .pitch = 40});
    REQUIRE(s.ws.pianoRoll().currentNote()); // on bar 1's note, which starts before it
    CHECK(standing() == one);                // only bar 2's note
}

TEST_CASE("a selection stays shown while an operator asks about it, as q does about pedals")
{
    Selecting s;
    const auto bass = s.document.song().tracks()[0]->id();
    s.document.edit("Pedal", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            bass, [&](core::EventList& events)
                            { events.insert({s.bar / 8, core::ControlChange{64, 127}}); });
                    });
    s.ws.setQuantizePedal(Workspace::QuantizePedal::Ask);
    s.type(U"grv}q");
    CHECK(s.ws.message().starts_with("Move the pedalling with its notes?"));
    CHECK(s.ws.pianoRoll().selectionSpan());
    s.type(U"n");
    CHECK_FALSE(s.ws.pianoRoll().selectionSpan());
    CHECK(s.ws.mode() == Mode::Normal);
}

TEST_CASE("V in the arrangement selects whole tracks, an object setting their time")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const Pitches lead{60, 61, 62, 63, 64, 65, 66, 67};
    s.type(U"3lV"); // bar 4 of the bass
    CHECK(s.selected() == barsText(s.document.song().meter(), 0, 8 * s.bar) + " of Bass");
    s.type(U"l"); // moving in time changes nothing
    CHECK(s.selected() == barsText(s.document.song().meter(), 0, 8 * s.bar) + " of Bass");
    s.type(U"d");
    CHECK(pitches(s.document, 0).empty());
    CHECK(pitches(s.document, 1) == lead);
    s.type(U"u");

    // j takes the next track too; an object sets the time.
    s.type(U"gg3lVjis");
    CHECK(s.selected() ==
          barsText(s.document.song().meter(), 2 * s.bar, 5 * s.bar) + " of Bass and Lead");
    s.type(U">");
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 43, 44, 45, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{60, 61, 63, 64, 65, 65, 66, 67});
    s.type(U"u");

    // v and V change one to the other.
    s.type(U"ggVv");
    CHECK(s.selected() == s.bars(1, 1));
    s.press(NamedKey::Escape);
}

TEST_CASE("D on whole rows closes up within each section the selection crosses")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"lV3ib"); // bars 2-4 of the bass, across A's end and B's start
    s.type(U"D");
    // Out of A, bar 2, A closing up: silence at its end. Out of B, bars 3-4, bar 5's note
    // moving up to bar 3: silence at B's end. C as it was, and the song as long.
    CHECK(pitches(s.document, 0) == Pitches{40, 44, 45, 46, 47});
    const auto& song = s.document.song();
    const auto& events = song.events(song.tracks()[0]->id());
    CHECK(events[1].tick == 2 * s.bar);
    CHECK(pitches(s.document, 1).size() == 8);
    CHECK(song.end() == 8 * s.bar);
    CHECK(s.ws.registerArea().tracks.front().size() == 3);
    s.type(U"u");
    CHECK(pitches(s.document, 0).size() == 8);
}

TEST_CASE("V in the piano roll selects pitch rows across the whole track, saying so")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto bass = s.document.song().tracks()[0]->id();
    s.type(U"gr");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    const std::pair whole{core::Tick{0}, s.document.song().end()};
    s.type(U"V");
    CHECK(s.ws.message() == "These pitches across the whole track: is or ib narrows the time");
    CHECK(s.ws.pianoRoll().selectionStatus().value_or("").starts_with("E2, "));
    CHECK(s.ws.pianoRoll().selectionSpan() == whole);
    s.type(U"k"); // and F2
    CHECK(s.ws.pianoRoll().selectionStatus().value_or("").starts_with("E2 to F2, "));
    // The time stays the track's as the cursor moves on, whatever the page.
    s.type(U"4}");
    CHECK(s.ws.pianoRoll().selectionSpan() == whole);
    s.type(U"d");
    CHECK(pitches(s.document, 0) == Pitches{42, 43, 44, 45, 46, 47});
    s.type(U"u");

    // An object sets the time: these rows across the whole track.
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"Vkkit>");
    CHECK(pitches(s.document, 0) == Pitches{41, 42, 43, 43, 44, 45, 46, 47});
    s.type(U"u");

    // D takes time out of whole tracks, not some pitches.
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"VD");
    CHECK(s.ws.message().starts_with("D takes time out of the whole track"));
    CHECK(pitches(s.document, 0).size() == 8);
}

TEST_CASE("V in the event list and on the strip selects as v does there")
{
    Selecting s;
    s.type(U"ge");
    const auto& list = s.ws.eventList();
    while (list.list().rows()[list.row()].kind != RowKind::Event)
    {
        s.type(U"j");
    }
    s.type(U"Vj");
    CHECK(s.ws.eventList().selectionStatus() == "2 events in Bass");
    s.type(U"d");
    CHECK(pitches(s.document, 0) == Pitches{42, 43, 44, 45, 46, 47});
    s.type(U"u");

    s.type(U"gagsVl");
    CHECK(s.ws.arrangement().selectionStatus() == "2 sections from A");
    s.type(U"d");
    CHECK(sections(s.document) == std::vector<std::string>{"C"});
}

TEST_CASE("ie takes the whole song on the section strip, every track; on a track it's refused")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"3ldie");
    CHECK(s.ws.message() == "ie takes every track: use it on the section strip");
    CHECK(pitches(s.document, 0).size() == 8);
    s.type(U"gsdie");
    CHECK(pitches(s.document, 0).empty());
    CHECK(pitches(s.document, 1).empty());
    s.type(U"u");
    CHECK(s.ws.message() == "Undid: Delete the whole song");

    // vie selects it all.
    s.type(U"vie");
    CHECK(s.selected() == "events in 3 sections from A on every track");
    s.press(NamedKey::Escape);

    // Not in the piano roll, which shows one track: it takes it.
    s.type(U"gr>ie");
    CHECK(s.ws.message() == "ie takes every track: use it on the section strip");
    s.type(U">it");
    CHECK(pitches(s.document, 0) == Pitches{41, 42, 43, 44, 45, 46, 47, 48});
    CHECK(pitches(s.document, 1).front() == 60);
}

namespace
{

// The two rows along the bottom, the message row and the status line.
std::u32string statusLine(const Selecting& s)
{
    std::u32string text;
    const auto frame = s.ws.frame();
    for (const auto& region : frame)
        if (region.bounds.y >= frame.back().bounds.y - frame.back().bounds.height)
            for (const auto& run : region.text)
                text += run.text;
    return text;
}

} // namespace

TEST_CASE("Ctrl-v in the arrangement selects a box of tracks by bars")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto box = [&] { s.ws.handle(Key::typed(U'v', kCtrl), 0); };
    s.type(U"l");
    box();
    s.type(U"l"); // bars 2-3 of the bass, across B's start
    CHECK(s.selected() == barsText(s.document.song().meter(), s.bar, 3 * s.bar) + " of Bass");
    CHECK(statusLine(s).find(U"D closes up within each section") != std::u32string::npos);
    s.type(U"d");
    CHECK(pitches(s.document, 0) == Pitches{40, 43, 44, 45, 46, 47});
    CHECK(pitches(s.document, 1).size() == 8);
    s.type(U"u");

    // Within a section, no warning; j takes the next track.
    s.type(U"gg");
    box();
    s.type(U"lj");
    CHECK(s.selected() == barsText(s.document.song().meter(), 0, 2 * s.bar) + " of Bass and Lead");
    CHECK(statusLine(s).find(U"D closes up") == std::u32string::npos);
    s.press(NamedKey::Escape);

    // An object sets its time, keeping its tracks.
    s.type(U"gg3lk"); // bar 4 of the bass
    box();
    s.type(U"jis");
    CHECK(s.selected() ==
          barsText(s.document.song().meter(), 2 * s.bar, 5 * s.bar) + " of Bass and Lead");
    s.type(U"D");
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{60, 61, 65, 66, 67});
    CHECK(s.document.song().end() == 8 * s.bar);
}

TEST_CASE("Ctrl-v in the piano roll selects a box of pitches by grid steps")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto bass = s.document.song().tracks()[0]->id();
    s.type(U"gr");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 41});
    s.ws.handle(Key::typed(U'v', kCtrl), 0);
    s.type(U"j}"); // E2 to F2, bar 1 to bar 2's first step
    CHECK(s.ws.pianoRoll().selectionStatus().value_or("").starts_with("E2 to F2, "));
    s.type(U">");
    CHECK(pitches(s.document, 0) == Pitches{41, 42, 42, 43, 44, 45, 46, 47});
    s.type(U"u");

    // Not in the event list.
    s.type(U"ge");
    s.ws.handle(Key::typed(U'v', kCtrl), 0);
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.ws.message().find("is for") != std::string::npos);
}

namespace
{

// A three-bar C3 on the bass from the start, a D3 a quarter long in bar 2, and nothing else.
core::Song sustained(core::Ppqn ppqn)
{
    const auto bar = ppqn.whole();
    core::Song song{ppqn};
    const auto bass = song.addTrack("Bass");
    song.addTrack("Lead");
    song.updateEvents(bass,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{48, 100, 3 * bar, 90}});
                          events.insert({bar, core::Note{50, 100, ppqn.quarter()}});
                      });
    song.fitToContent();
    return song;
}

// The bass's notes as start, pitch and length.
std::vector<std::tuple<core::Tick, int, core::Tick>> notesOf(const core::Document& document)
{
    std::vector<std::tuple<core::Tick, int, core::Tick>> found;
    const auto& song = document.song();
    for (const auto& event : song.events(song.tracks()[0]->id()).all())
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
        {
            found.emplace_back(event.tick, note->pitch, note->duration);
        }
    }
    return found;
}

using Notes = std::vector<std::tuple<core::Tick, int, core::Tick>>;

} // namespace

TEST_CASE("| cuts the notes crossing a selection's edges, so operators take what's inside")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto bar = ppqn.whole();
    core::Document document{sustained(ppqn)};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace ws{registry, document};
    ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
    ws.show(ViewKind::Arrangement);
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            ws.handle(Key::typed(key), 0);
        }
    };
    const Notes before{{0, 48, 3 * bar}, {bar, 50, ppqn.quarter()}};

    // Without cutting, bar 2 takes the D3 alone, the C3 starting before it.
    type(U"lvd");
    CHECK(notesOf(document) == Notes{{0, 48, 3 * bar}});
    type(U"u");

    // Cutting, the C3's part in bar 2 goes too, as one step.
    type(U"v|");
    CHECK(ws.mode() == Mode::Visual);
    type(U"d");
    CHECK(notesOf(document) == Notes{{0, 48, bar}, {2 * bar, 48, bar}});
    const auto& events = document.song().events(document.song().tracks()[0]->id());
    CHECK(std::get<core::Note>(events[0].data).releaseVelocity == core::Note{}.releaseVelocity);
    CHECK(std::get<core::Note>(events[1].data).releaseVelocity == 90);
    type(U"u");
    CHECK(ws.message() == "Undid: Delete bar 2 on every track");
    CHECK(notesOf(document) == before);

    // The other operators change only the part inside.
    type(U"v|>");
    CHECK(notesOf(document) ==
          Notes{{0, 48, bar}, {bar, 49, bar}, {bar, 51, ppqn.quarter()}, {2 * bar, 48, bar}});
    type(U"u");
    CHECK(notesOf(document) == before);

    // y takes the part inside, leaving the song as it is.
    type(U"v|y");
    CHECK(notesOf(document) == before);
    const auto& taken = ws.registerArea().tracks.front();
    REQUIRE(taken.size() == 2);
    CHECK(taken[0].tick == 0);
    CHECK(std::get<core::Note>(taken[0].data).duration == bar);

    // Before an operator, for it alone: |dd is bar 2's, cut.
    type(U"|");
    CHECK(ws.pending() == "|");
    type(U"dd");
    CHECK(notesOf(document) == Notes{{0, 48, bar}, {2 * bar, 48, bar}});
    type(U"u");
    type(U"dd"); // and then not
    CHECK(notesOf(document) == Notes{{0, 48, 3 * bar}});
    type(U"u");

    // ^ cuts in its own change: cancelled, nothing's cut.
    type(U"v|^");
    REQUIRE(ws.mode() == Mode::CommandLine);
    ws.handle(Key::of(NamedKey::Escape), 0);
    CHECK(notesOf(document) == before);

    // Not in the event list, whose ranges are rows.
    type(U"ge|");
    CHECK(ws.message() == "Cut at edges is for the arrangement's tracks and the piano roll");
    CHECK(ws.pending().empty());
}

TEST_CASE("cutting in the piano roll, the parts of notes outside the selection are dimmed")
{
    const auto ppqn = core::kPpqn;
    core::Document document{sustained(ppqn)};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace ws{registry, document};
    ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
    ws.show(ViewKind::PianoRoll);
    const auto dimmed = [&]
    {
        int count = 0;
        for (const auto& region : ws.frame())
        {
            for (const auto& shape : region.under)
            {
                count += shape.role == Role::Background && shape.alpha == 150 ? 1 : 0;
            }
        }
        return count;
    };
    ws.pianoRoll().setCursor(
        {.track = document.song().tracks()[0]->id(), .tick = ppqn.whole(), .pitch = 48});
    // Bar 2's first step: the C3 sounds across both its edges, and the D3 starts in it and
    // runs on past its end, taken whole, its part past the end dimmed.
    ws.handle(Key::typed(U'v'), 0);
    CHECK(dimmed() == 1);
    ws.handle(Key::typed(U'|'), 0);
    CHECK(dimmed() == 3); // and the C3's parts before and after
}

TEST_CASE("Enter on a selection of bars opens exactly those in the piano roll")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"lvl"); // bars 2-3
    s.press(NamedKey::Enter);
    REQUIRE(s.ws.mode() == Mode::Normal);
    const auto& roll = s.ws.pianoRoll();
    CHECK(roll.page().start == s.bar);
    CHECK(roll.page().end == 3 * s.bar);
    CHECK(roll.time() == s.bar);
    // Turning moves on by as many bars.
    s.type(U"2}");
    CHECK(roll.page().start == 3 * s.bar);
    CHECK(roll.page().end == 5 * s.bar);
    // Until zooming, when pages fall back into line.
    s.type(U"zo"); // the default 4 bars' next, 8
    CHECK(roll.pageBars() == 8);

    // Whole tracks open as Enter does.
    s.type(U"ga");
    s.type(U"ggV");
    s.press(NamedKey::Enter);
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(roll.page().start == 0);
    CHECK(roll.pageBars() == 8); // the track's own page size, as it was left
}

TEST_CASE("Named registers: \"a for a yank, a delete or a put, \"A adding to it")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    // In the arrangement, on the bass: bar 1 into a, bar 2 into the unnamed register.
    s.type(U"\"ayy");
    CHECK(s.ws.pending().empty());
    s.type(U"lyy");
    s.type(U"4l\"ap"); // bar 6: a's, bar 1's E2 (40), after bar 6's own
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 42, 43, 44, 45, 40, 46, 47});
    s.type(U"u");
    s.type(U"p"); // the unnamed: bar 2's
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 42, 43, 44, 45, 41, 46, 47});
    s.type(U"u");

    // A capital adds, laid end to end: bars 1 and 3 into a, put as two bars.
    s.type(U"gg\"ayy");
    CHECK(s.ws.message().ends_with(", into register a"));
    s.type(U"2l\"Ayy");
    CHECK(s.ws.message() == "Added to register a, which now holds 2 events on 1 track");
    s.type(U"gg5l\"ap"); // bar 6
    const auto& song = s.document.song();
    const auto& events = song.events(song.tracks()[0]->id());
    std::vector<std::pair<core::Tick, int>> found;
    for (const auto& event : events.all())
    {
        found.emplace_back(event.tick, std::get<core::Note>(event.data).pitch);
    }
    CHECK(std::ranges::count(found, std::pair{5 * s.bar, 40}) == 1);
    CHECK(std::ranges::count(found, std::pair{6 * s.bar, 42}) == 1);
    s.type(U"u");

    // From Visual mode too.
    s.type(U"ggvl\"by");
    s.type(U":registers");
    s.ws.handle(Key::of(NamedKey::Enter), 0);

    // An empty one says so; one not a letter or a digit is refused.
    s.type(U"\"zp");
    CHECK(s.ws.message() == "Register z is empty");
    s.type(U"\"!");
    CHECK(s.ws.message().starts_with("Registers are named by letters"));
}

TEST_CASE("Yanks and deletes fill the paste history, \"1 the newest, to put from")
{
    Selecting s;
    const auto count = [&](int pitch) { return std::ranges::count(pitches(s.document, 0), pitch); };
    // In the arrangement, on the bass, each bar a pitch of its own: 40, 41, 42 and so on.
    s.type(U"yy");     // bar 1: 40
    s.type(U"lyy");    // bar 2: 41
    s.type(U"l\"ayy"); // bar 3, into a as well: 42
    s.type(U"ldd");    // bar 4, deleted: 43
    REQUIRE(count(43) == 0);

    // "1 is the newest, the delete; "3 two before it.
    s.type(U"\"1p");
    CHECK(count(43) == 1);
    s.type(U"u");
    s.type(U"\"3p");
    CHECK(count(41) == 2);
    s.type(U"u");
    // A put puts from the history without adding to it, and the unnamed register is as it was.
    s.type(U"p");
    CHECK(count(43) == 1);
    s.type(U"u");

    // Only as far as it goes; yanks and deletes can't be named into it.
    s.type(U"\"9p");
    CHECK(s.ws.message() == "Register 9 is empty: the paste history holds 4");
    s.type(U"\"1y");
    CHECK(s.ws.message().starts_with("\"1 to \"9 are the paste history"));
    CHECK(s.ws.mode() == Mode::Normal);

    // The same taken twice running is kept once; nine at most, the oldest going.
    s.type(U"ggyyyy");
    s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
    const auto numbered = [&]
    {
        s.type(U":registers");
        s.press(NamedKey::Enter);
        const auto lines = std::ranges::count_if(s.ws.listing(),
                                                 [](const auto& line)
                                                 {
                                                     return line.first.size() >= 2 &&
                                                            line.first.back() >= '1' &&
                                                            line.first.back() <= '9';
                                                 });
        s.press(NamedKey::Escape);
        return lines;
    };
    CHECK(numbered() == 5);
    for (int i = 0; i < 6; ++i)
        s.type(U"lyy");
    CHECK(numbered() == 9);
}

TEST_CASE("Register 0 keeps the last yank through deletes, and _ deletes keeping nothing")
{
    Selecting s;
    const auto count = [&](int pitch) { return std::ranges::count(pitches(s.document, 0), pitch); };
    s.type(U"\"0p");
    CHECK(s.ws.message() == "Register 0 is empty: it holds the last yank");
    s.type(U"yy");  // bar 1: 40
    s.type(U"ldd"); // bar 2, deleted: 41
    REQUIRE(count(41) == 0);
    // p puts the delete; "0p the yank before it.
    s.type(U"\"0p");
    CHECK(count(40) == 2);
    s.type(U"u");
    s.type(U"p");
    CHECK(count(41) == 1);
    s.type(U"u");
    s.type(U"\"0y");
    CHECK(s.ws.message().starts_with("\"0 holds the last yank"));
    CHECK(s.ws.mode() == Mode::Normal);

    // "_ deletes without the unnamed register, the history or "0 knowing.
    s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
    const auto registers = [&]
    {
        s.type(U":registers");
        s.press(NamedKey::Enter);
        auto lines = s.ws.listing();
        s.press(NamedKey::Escape);
        return lines;
    };
    const auto before = registers();
    s.type(U"l\"_dd"); // bar 3: 42
    CHECK(count(42) == 0);
    CHECK(registers() == before);
    s.type(U"\"_dib"); // an operator and its object
    CHECK(registers() == before);
    s.type(U"p");
    CHECK(count(41) == 1); // still the delete before
    s.type(U"u");
    s.type(U"\"_p");
    CHECK(s.ws.message() == "\"_ is the black hole, which keeps nothing to put");
    // :registers shows "0 after the unnamed register.
    const auto lines = registers();
    REQUIRE(lines.size() >= 2);
    CHECK(lines[1].first == "\"0");
}

TEST_CASE("Register + is the system clipboard, carrying a copy between songs at any resolution")
{
    // Two songs in two windows, perhaps two programs, at different resolutions.
    Selecting s;
    Selecting other{core::Ppqn{96}};
    std::string clipboard = "some text from elsewhere";
    for (auto* each : {&s, &other})
    {
        each->ws.setClipboard({.write = [&](const std::string& text) { clipboard = text; },
                               .read = [&] { return std::optional{clipboard}; }});
    }
    const auto count = [](Selecting& in, int pitch)
    { return std::ranges::count(pitches(in.document, 0), pitch); };

    s.type(U"\"+p");
    CHECK(s.ws.message() == "The clipboard doesn't hold a copy from Modal");
    CHECK(s.ws.mode() == Mode::Normal);

    // A yank onto the clipboard goes to the unnamed register as ever.
    s.type(U"l\"+yy"); // bar 2: 41
    CHECK(s.ws.message().ends_with(", onto the clipboard"));
    CHECK(clipboard.starts_with("modal-clip 1 events"));
    s.type(U"lp");
    CHECK(count(s, 41) == 2);
    s.type(U"u");

    // Put in the other song, its notes at its own resolution.
    other.type(U"3l\"+p");
    CHECK(count(other, 41) == 2);
    const auto& song = other.document.song();
    CHECK(std::ranges::any_of(song.events(song.tracks()[0]->id()).all(),
                              [](const core::Event& event)
                              {
                                  const auto* note = std::get_if<core::Note>(&event.data);
                                  return event.tick == 3 * 4 * 96 && note && note->pitch == 41;
                              }));

    // A delete onto it, and :registers showing what it holds.
    s.type(U"l\"+dd");
    CHECK(s.ws.message().ends_with(", onto the clipboard"));
    s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
    s.type(U":registers");
    s.press(NamedKey::Enter);
    const auto lines = s.ws.listing();
    s.press(NamedKey::Escape);
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.back().first == "\"+");

    // Whole tracks too.
    s.type(U"\"+,ty");
    CHECK(clipboard.starts_with("modal-clip 1 tracks\n"));

    // "* is the same; a broken copy says why.
    s.type(U"\"*p");
    CHECK(count(s, 42) == 1);
    clipboard = "modal-clip 1 events ppqn=960 span=0\nnot a song\n";
    s.type(U"\"+p");
    CHECK(s.ws.message().starts_with("The clipboard's copy from Modal can't be read: "));
}

TEST_CASE("[p and ]p swap what was just put for an older or newer copy, as one undo step")
{
    Selecting s;
    const auto count = [&](int pitch) { return std::ranges::count(pitches(s.document, 0), pitch); };
    // Bars 1, 2 and 3 yanked: 40, 41 and 42, "1 the newest.
    s.type(U"yylyylyy");
    s.type(U"3lp"); // bar 6: 42
    REQUIRE(count(42) == 2);

    s.type(U"[p");
    CHECK(count(42) == 1);
    CHECK(count(41) == 2);
    CHECK(s.ws.message().ends_with(" · \"2 of 3 ([p older, ]p newer)"));
    s.type(U"[p");
    CHECK(count(41) == 1);
    CHECK(count(40) == 2);
    s.type(U"[p");
    CHECK(s.ws.message() == "No older copy in the paste history, which holds 3");
    CHECK(count(40) == 2);
    s.type(U"]p");
    CHECK(count(41) == 2);
    CHECK(count(40) == 1);
    s.type(U"2]p");
    CHECK(s.ws.message() == "No newer copy in the paste history");
    s.type(U"2[p"); // a count goes further
    CHECK(count(40) == 1);
    CHECK(s.ws.message() == "No older copy in the paste history, which holds 3");
    s.type(U"[p");
    CHECK(count(40) == 2);

    // One undo step with the put: the song as before it.
    s.type(U"u");
    CHECK(count(40) == 1);
    CHECK(count(41) == 1);
    CHECK(count(42) == 1);
    // The history as it was; the unnamed register holding what ended up there, for . and p.
    s.type(U"p");
    CHECK(count(40) == 2);
    s.type(U"u");

    // :registers says which copy p puts, and marks it among the history.
    s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
    s.type(U":registers");
    s.press(NamedKey::Enter);
    using Line = std::pair<std::string, std::string>;
    CHECK(s.ws.listing()[0] == Line{"\"\"", "1 event on 1 track, as \"3"});
    CHECK(std::ranges::count(s.ws.listing(), Line{">\"3", "1 event on 1 track"}) == 1);
    s.press(NamedKey::Escape);

    // Only straight after a put.
    s.type(U"p");
    s.type(U"l[p");
    CHECK(s.ws.message().starts_with("[p and ]p swap what was just put"));
}

TEST_CASE("A swap with [p is heard once, and a refused one leaves the put as it was")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    int heard = 0;
    s.document.setListener([&](const core::Song&) { ++heard; });
    s.type(U"gr");
    const auto bass = s.document.song().tracks()[0]->id();
    // E2 at the start, then F2 in bar 2, yanked: "1 F2, "2 E2.
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"Y");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = s.bar, .pitch = 41});
    s.type(U"Y");
    // F2 put an eighth into bar 1, where E2 would run into the E2 there.
    s.ws.pianoRoll().setCursor({.track = bass, .tick = s.bar / 8, .pitch = 41});
    s.type(U"p");
    REQUIRE(s.ws.message().starts_with("Put "));
    const auto put = s.document.song();
    const auto reg = s.ws.registerArea();
    const auto cursor = s.ws.pianoRoll().cursor();
    heard = 0;

    s.type(U"[p");
    CHECK(s.ws.refused());
    CHECK(s.ws.message().starts_with("Would overlap the E2 at 1:1:0"));
    CHECK(heard == 0);
    CHECK(s.document.song() == put);
    CHECK(s.ws.registerArea() == reg);
    CHECK(s.ws.pianoRoll().cursor() == cursor);
    CHECK_FALSE(s.document.canRedo());
    // Still straight after the put, so the swap can go the other way, or the put be undone
    // in one step.
    s.type(U"]p");
    CHECK(s.ws.message() == "No newer copy in the paste history");
    s.type(U"u");
    CHECK(s.ws.message().starts_with("Undid: Put "));
    CHECK_FALSE(s.document.canUndo()); // yanks are no steps: the song as it began

    // A swap that succeeds is heard once, the put and the swap one step.
    Selecting t{ppqn};
    t.type(U"yylyy3lp");
    heard = 0;
    t.document.setListener([&](const core::Song&) { ++heard; });
    t.type(U"[p");
    CHECK(t.ws.message().starts_with("Put "));
    CHECK(heard == 1);
    t.type(U"u");
    CHECK_FALSE(t.document.canUndo());
}

TEST_CASE(":registers says what each holds")
{
    Selecting s;
    s.ws.setLineHandler([&](const std::string& line) { s.registry.runLine(line); });
    s.type(U":registers");
    s.ws.handle(Key::of(NamedKey::Enter), 0);
    CHECK(s.ws.message() == "The registers are empty");
    s.type(U"\"ayyjvl\"by");
    s.type(U":registers");
    s.ws.handle(Key::of(NamedKey::Enter), 0);
    using Lines = std::vector<std::pair<std::string, std::string>>;
    CHECK(s.ws.listing() == Lines{{"\"\"", "4 events on 2 tracks, as \"1"},
                                  {"\"0", "4 events on 2 tracks"},
                                  {"\"a", "1 event on 1 track"},
                                  {"\"b", "4 events on 2 tracks"},
                                  {">\"1", "4 events on 2 tracks"},
                                  {"\"2", "1 event on 1 track"}});
    // One a line, over the view; the next key closes it and does nothing else.
    const auto frame = s.ws.frame();
    CHECK(std::ranges::any_of(
        frame, [](const Region& region)
        { return region.background == Role::Panel && region.text.size() == 18; }));
    const auto bar = s.ws.arrangement().page().bar();
    s.type(U"l");
    CHECK(s.ws.listing().empty());
    CHECK(s.ws.arrangement().page().bar() == bar);
}

TEST_CASE("The leader's groups in Visual mode have Normal mode's titles where they have none")
{
    core::Document document{core::Song{core::kPpqn}};
    CommandRegistry registry;
    Workspace ws{registry, document};
    ws.resize(120 * 10, 30 * 20, CellSize{10, 20});
    ws.setHints(true, 0);
    ws.show(ViewKind::PianoRoll);
    for (const char32_t key : std::u32string_view{U"v,"})
    {
        ws.handle(Key::typed(key), 0);
    }
    const auto hints = ws.hints();
    REQUIRE(hints);
    const auto toggles = std::ranges::find(*hints, std::string{"T"}, &Workspace::Hint::keys);
    REQUIRE(toggles != hints->end());
    CHECK(toggles->title == "Toggles");
}

TEST_CASE("Selecting with an object and then an operator takes what the operator and object do")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"3ldis"); // bar 4, in B, on Bass
    const auto bass = pitches(s.document, 0);
    const auto lead = pitches(s.document, 1);
    s.type(U"u");
    s.type(U"gg3lvisd");
    CHECK(pitches(s.document, 0) == bass);
    CHECK(pitches(s.document, 1) == lead);
}

TEST_CASE("In the piano roll, vin then d takes the note din takes, and no other")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.type(U"gr");
    const auto bass = s.document.song().tracks()[0]->id();
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"din");
    const auto after = pitches(s.document, 0);
    s.type(U"u");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"vind");
    CHECK(pitches(s.document, 0) == after);
}

namespace
{

// Selecting first is looking first (decided November 2026): for each object and count at a
// place, v{count}{object}d leaves the song as d{count}{object} does; where the operator refuses
// the object, saying why, so does Visual mode, keeping v's selection, so that d then deletes
// what v alone would. Each view is its own test, so they can run side by side.
void checkVisualObjectsAsOperators(core::Ppqn ppqn, std::u32string_view place)
{
    const auto run = [&](std::u32string_view keys)
    {
        Selecting s{ppqn};
        std::u32string typed{place};
        if (const auto tab = typed.find(U"<Tab>"); tab != std::u32string::npos)
        {
            typed.erase(tab);
            s.type(typed);
            s.press(NamedKey::Tab);
        }
        else
        {
            s.type(typed);
        }
        s.type(keys);
        return std::pair{s.document.song(), s.ws.message()};
    };
    const auto ascii = [](std::u32string_view keys)
    {
        std::string text;
        for (const char32_t key : keys)
        {
            text += static_cast<char>(key);
        }
        return text;
    };
    // What the place alone leaves, and v then d there, are the same for every object.
    const auto before = run(U"").first;
    const auto visualAlone = run(U"vd").first;
    for (const std::u32string_view object :
         {U"ib", U"ab", U"in", U"ic", U"it", U"ie", U"is", U"as"})
    {
        for (const std::u32string_view count : {U"", U"2"})
        {
            const auto [operated, operatorSaid] =
                run(U"d" + std::u32string{count} + std::u32string{object});
            const auto [selected, visualSaid] =
                run(U"v" + std::u32string{count} + std::u32string{object} + U"d");
            const bool refused = operated == before && !operatorSaid.empty();
            INFO("place " << ascii(place) << ", d" << ascii(count) << ascii(object) << " | op "
                          << (operated == before ? "same" : "changed") << " [" << operatorSaid
                          << "] | visual " << (selected == before ? "same" : "changed") << " ["
                          << visualSaid << "]");
            if (refused)
            {
                CHECK_FALSE(
                    run(U"v" + std::u32string{count} + std::u32string{object}).second.empty());
                CHECK(selected == visualAlone);
            }
            else
            {
                CHECK(selected == operated);
            }
        }
    }
}

} // namespace

TEST_CASE("Visual mode with an object then an operator does as the operator with it, on the tracks")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto place = GENERATE(as<std::u32string>{}, U"]b]b", U"j]b]b]b");
    checkVisualObjectsAsOperators(ppqn, place);
}

TEST_CASE("Visual mode with an object then an operator does as the operator with it, on the strip")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto place = GENERATE(as<std::u32string>{}, U"gsl", U"gsll");
    checkVisualObjectsAsOperators(ppqn, place);
}

TEST_CASE(
    "Visual mode with an object then an operator does as the operator with it, in the piano roll")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto place = GENERATE(as<std::u32string>{}, U"gr]b]b", U"gr]b]b]b<Tab>");
    checkVisualObjectsAsOperators(ppqn, place);
}

TEST_CASE(
    "Visual mode with an object then an operator does as the operator with it, in the event list")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto place = GENERATE(as<std::u32string>{}, U"ge]b]b");
    checkVisualObjectsAsOperators(ppqn, place);
}

TEST_CASE("After an object in Visual mode, moving or V or another object lets go of what it chose")
{
    // After vin, ib takes the bar and V the note's pitch across the track, not just the note
    // (decided November 2026, after a review).
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto bass = s.document.song().tracks()[0]->id();
    const auto q = ppqn.quarter();
    s.document.edit("Add notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            bass,
                            [&](core::EventList& events)
                            {
                                events.insert({2 * s.bar + q, core::Note{42, 100, q}});
                                events.insert({6 * s.bar + q, core::Note{42, 100, q}});
                            });
                    });
    const auto count42 = [&] { return std::ranges::count(pitches(s.document, 0), 42); };
    REQUIRE(count42() == 3);
    s.type(U"gr");
    const auto onNote = [&]
    { s.ws.pianoRoll().setCursor({.track = bass, .tick = 2 * s.bar, .pitch = 42}); };

    onNote();
    s.type(U"vinibd"); // bar 3's notes: both 42s there
    CHECK(count42() == 1);
    CHECK(pitches(s.document, 0).size() == 8);
    s.type(U"u");

    onNote();
    s.type(U"vinVd"); // the 42s across the whole track
    CHECK(count42() == 0);
    s.type(U"u");

    onNote();
    s.type(U"vinld"); // moved on: from the note to the cursor, as v
    CHECK(count42() == 2);
}

TEST_CASE("A count with an object in Visual mode takes as many as with an operator")
{
    Selecting s;
    s.type(U"v2it");
    CHECK(s.selected() == "bars 1–8 of Bass and Lead");
    s.type(U"d");
    CHECK(pitches(s.document, 0).empty());
    CHECK(pitches(s.document, 1).empty());

    // On the strip, is selects the sections' events, which d deletes, keeping the sections.
    Selecting t;
    t.type(U"gslv2is");
    CHECK(t.selected() == "events in 2 sections from B on every track");
    t.type(U"d");
    CHECK(t.document.song().sections().size() == 3);
    CHECK(pitches(t.document, 0) == Pitches{40, 41});
}

TEST_CASE("gv restores an object selection so another object replaces it")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto object = GENERATE(as<std::u32string>{}, U"vit", U"v2it");
    const bool yank = GENERATE(false, true);
    Selecting s{ppqn};
    const auto before = s.document.song();
    s.type(object);
    if (yank)
    {
        s.type(U"y");
    }
    else
    {
        s.press(NamedKey::Escape);
    }
    s.type(U"lgvib");
    CHECK(s.selected() == "bar 1 of Bass");
    s.type(U"d");
    CHECK(pitches(s.document, 0) == Pitches{41, 42, 43, 44, 45, 46, 47});
    CHECK(pitches(s.document, 1) == Pitches{60, 61, 62, 63, 64, 65, 66, 67});
    s.type(U"u");
    CHECK(s.document.song() == before);
}

TEST_CASE("After an operator the hint menu shows the objects and the motions apart")
{
    // Objects (the operator's own key first) left of a faint rule and motions right of it,
    // each under its heading (decided November 2026); one column in a narrow window.
    for (const int width : {120, 60})
    {
        Selecting s;
        s.ws.resize(width * kCell.width, 40 * kCell.height, kCell);
        s.ws.setHints(true, 0);
        s.type(U"d");
        const auto frame = s.ws.frame();
        const auto menu = std::ranges::find_if(
            frame, [](const Region& region)
            { return region.text.size() > 0 && region.text.front().text == U"d  Delete"; });
        REQUIRE(menu != frame.end());
        const auto at = [&](std::u32string_view text) -> std::optional<std::pair<int, int>>
        {
            for (const auto& run : menu->text)
            {
                if (run.text == text)
                {
                    return std::pair{run.x, run.y};
                }
            }
            return std::nullopt;
        };
        const auto objects = at(U"Objects");
        const auto motions = at(U"Motions");
        const auto own = at(U"this bar's events");
        const auto next = at(U"to the next bar line");
        REQUIRE(objects);
        REQUIRE(motions);
        REQUIRE(own);
        REQUIRE(next);
        const bool rule = at(U"│").has_value();
        if (width == 120)
        {
            CHECK(rule);
            CHECK(objects->second == motions->second); // side by side
            CHECK(own->first < motions->first);
            CHECK(next->first > motions->first);
        }
        else
        {
            CHECK_FALSE(rule);
            CHECK(objects->first == motions->first); // one column
            CHECK(objects->second < own->second);
            CHECK(own->second < motions->second);
            CHECK(motions->second < next->second);
        }
    }
}

TEST_CASE("Each put is a command named for what it does, and says what it put and where")
{
    // Decided November 2026: put-merge and put-insert on tracks, put-after and put-before on
    // the strip, and put-replace in Visual mode, p and P keeping their places.
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    for (const auto* name : {"put-merge", "put-insert", "put-after", "put-before", "put-replace"})
    {
        CHECK(s.registry.find(name) != nullptr);
    }
    CHECK(s.registry.find("register-put") == nullptr);

    s.type(U"yylp"); // bar 1's bass note over bar 2
    CHECK(s.ws.message() == "Put 1 event in Bass at bar 2, over what's there");
    s.type(U"u");
    s.type(U"Gyy4hP"); // bar 8's into bar 4, in B, which has room to its end
    CHECK(s.ws.message().starts_with("Lengthen B by a bar to make room?"));
    s.type(U"y");
    CHECK(s.ws.message() == "Put 1 event in Bass at bar 4, moving the rest of B later");
    s.type(U"u");

    // In the piano roll, at the cursor's bar, as taken.
    s.type(U"gggryy]bp");
    // Where the copy is in the paste history follows; see the [p test.
    CHECK(s.ws.message().starts_with("Put 1 event in Bass at bar 2, over what's there · \""));
    s.type(U"u");

    // In Visual mode, in place of what's selected.
    s.type(U"gaggyylvp");
    CHECK(s.ws.message().starts_with("Put 1 event in place of bar 2 on every track"));
    s.type(U"u");

    // On the strip, sections after or before this one.
    s.type(U"gsYlp");
    CHECK(s.ws.message().starts_with("Put A after B"));
    s.type(U"uP");
    CHECK(s.ws.message().starts_with("Put A before B"));
}

TEST_CASE("put-ending puts the register so it ends at the cursor, or its bar line when bars")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto bass = s.document.song().tracks()[0]->id();
    const auto starting = [&](core::Tick tick)
    {
        std::vector<int> found;
        for (const auto& event : s.document.song().events(bass).all())
        {
            if (event.isNote() && event.tick == tick)
            {
                found.push_back(std::get<core::Note>(event.data).pitch);
            }
        }
        std::ranges::sort(found);
        return found;
    };
    // Bar 1's bass note, taken as a bar, ending at bar 5's line: in bar 4.
    s.type(U"yy4l");
    s.registry.runLine("put-ending");
    CHECK(s.ws.message() == "Put 1 event in Bass, ending at bar 5, over what's there");
    CHECK(starting(3 * s.bar) == std::vector{40, 43});
    s.type(U"u");
    // Not before the song's start.
    s.type(U"gg");
    s.registry.runLine("put-ending");
    CHECK(s.ws.message() == "Ending at bar 1, it would start before the song");
    CHECK(s.ws.refused());

    // In the piano roll a note yanked alone, a quarter long, ends at the cursor.
    s.type(U"gr");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"Y]b]b");
    s.registry.runLine("put-ending");
    CHECK(s.ws.message() == "Put 1 event in Bass, ending at " +
                                positionText(s.document.song().meter(), 2 * s.bar) +
                                ", over what's there");
    CHECK(starting(2 * s.bar - ppqn.quarter()) == std::vector{40});
}

TEST_CASE("Alt-p and Alt-P put at the cursor's pitch too, keeping the notes' intervals")
{
    // To the pitch the cursor was on when they were taken (decided November 2026), in the piano
    // roll only.
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    const auto bass = s.document.song().tracks()[0]->id();
    const auto alt = [&](char32_t key, Modifiers more = kNoModifiers)
    { s.ws.handle(Key::typed(key, kAlt | more), 0); };
    s.type(U"gr");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"Y"); // E2, taken at E2
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 2 * s.bar, .pitch = 47});
    alt(U'p');
    CHECK(s.ws.message() == "Put 1 event in Bass at " +
                                positionText(s.document.song().meter(), 2 * s.bar) +
                                ", from B2, over what's there");
    CHECK(pitches(s.document, 0) == Pitches{40, 41, 42, 47, 43, 44, 45, 46, 47});
    s.type(U"u");

    // Taken a fifth below the cursor's pitch: put a fifth above the cursor.
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 33});
    s.type(U"yy");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 4 * s.bar, .pitch = 50});
    alt(U'p', kShift);
    CHECK(s.ws.message() == "Lengthen B by a bar to make room? (y/n)");
    s.type(U"y");
    CHECK(s.ws.message().starts_with("Put 1 event in Bass at bar 5, from D3, moving the rest of"));
    CHECK(std::ranges::count(pitches(s.document, 0), 57) == 1);
    s.type(U"u");

    // Out of range, refused, naming the note.
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 4 * s.bar, .pitch = 127});
    alt(U'p');
    CHECK(s.ws.message() == "E2 would go out of range, above G9");
    CHECK(s.ws.refused());

    // Not in the arrangement.
    s.type(U"ga");
    alt(U'p');
    CHECK(s.ws.refused());
    CHECK(pitches(s.document, 0).size() == 8);
}

TEST_CASE("A selection's notes go to the cursor's pitch by the pitch it was started on")
{
    // Decided November 2026, after use: the start of a selection being the point chosen, not
    // where the cursor stopped.
    Selecting s;
    const auto bass = s.document.song().tracks()[0]->id();
    s.type(U"gr");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40}); // on E2
    s.ws.handle(Key::typed(U'v', kCtrl), 0);
    s.type(U"kkkkky"); // a box from E2 up to A2, the cursor at its top
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 4 * s.bar, .pitch = 50});
    s.ws.handle(Key::typed(U'p', kAlt), 0);
    CHECK(std::ranges::count(pitches(s.document, 0), 50) == 1); // E2 to D3, not A2's place
}

TEST_CASE("The hint menu says what a key waiting for a letter wants")
{
    // Noted November 2026, as f does: Q, @, ", m, ' and `.
    using Hints = std::vector<Workspace::Hint>;
    const auto after = [](std::u32string_view keys)
    {
        Selecting s;
        s.ws.setHints(true, 0);
        s.type(keys);
        return s.ws.hints().value_or(Hints{});
    };
    CHECK(after(U"Q") ==
          Hints{{"a–z", "the macro to record into", false}, {"A–Z", "the macro to add to", false}});
    CHECK(after(U"@") ==
          Hints{{"a–z", "the macro to play", false}, {"@", "the last again", false}});
    CHECK(after(U"\"") == Hints{{"a–z", "the register for the next yank, delete or put", false},
                                {"A–Z", "the register to add to", false},
                                {"1–9", "the paste history to put from, 1 the newest", false},
                                {"0", "the last yank, which deletes leave alone", false},
                                {"_", "the black hole, for a delete that keeps nothing", false},
                                {"+ *", "the system clipboard", false}});
    // m starts m Space too, so both.
    CHECK(after(U"m") ==
          Hints{{"a–z", "the mark to set here", false}, {"<Space>", "Play from here", false}});
    CHECK(after(U"'") == Hints{{"a–z", "the mark to go to", false},
                               {"' `", "back to before the last jump", false}});
    CHECK(after(U"`") == after(U"'"));
}

TEST_CASE("The leader's Sections group works on the cursor's section from any view")
{
    // , s (decided November 2026), Select moving to , S.
    Selecting s;
    const auto& song = s.document.song();
    s.type(U"gr]b]b"); // bar 3, in B, in the piano roll
    s.type(U",sj");
    CHECK(song.sections().size() == 2); // B and C, one
    s.type(U"u");
    // A new section at bar 4, its name asked first, so Enter starts it named, as one step.
    s.type(U"},ss");
    CHECK(s.ws.commandLine().text() == U"Section 1");
    s.press(NamedKey::Escape);
    CHECK(song.sections().size() == 3);
    s.type(U",ss");
    s.ws.commandLine().text();
    s.press(NamedKey::Enter);
    REQUIRE(song.sections().size() == 4);
    s.type(U"u");
    CHECK(song.sections().size() == 3);
    s.type(U",sr");
    CHECK(s.ws.commandLine().text() == U"section-rename B");
    s.press(NamedKey::Escape);
    // Inserting names the new one, not this one (found after use), as one step, the cursor
    // going to it.
    s.type(U",sa");
    for (int i = 0; i < 9; ++i)
    {
        s.ws.handle(Key::of(NamedKey::Backspace), 0);
    }
    s.type(U"Bridge");
    s.press(NamedKey::Enter);
    REQUIRE(song.sections().size() == 4);
    CHECK(song.sections()[1]->name() == "B");
    CHECK(song.sections()[2]->name() == "Bridge");
    CHECK(song.sectionAt(s.ws.pianoRoll().cursor().tick) == 2);
    s.type(U"u");
    CHECK(song.sections().size() == 3);
    CHECK(song.sections()[1]->name() == "B");
    // And Select is on , S.
    s.type(U",Sb");
    CHECK(s.ws.mode() == Mode::Visual);
}

TEST_CASE("A put is heard once, as one undo step, and a refused put not at all")
{
    // Playback is handed each song the document's listener hears, so it never hears a put
    // half made.
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    // Bars on the tracks, in the piano roll and the event list; sections; whole tracks.
    const auto keys =
        GENERATE(as<std::u32string>{}, U"yylp", U"gryy]bp", U"geyy4jp", U"gsYp", U",typ");
    Selecting s{ppqn};
    int heard = 0;
    s.document.setListener([&](const core::Song&) { ++heard; });
    s.type(keys);
    CHECK(s.ws.message().starts_with("Put "));
    CHECK(heard == 1);
    REQUIRE(s.document.undo());
    CHECK_FALSE(s.document.canUndo());

    // Running into a note of its pitch, refused.
    s.type(U"gr");
    const auto bass = s.document.song().tracks()[0]->id();
    s.ws.pianoRoll().setCursor({.track = bass, .tick = 0, .pitch = 40});
    s.type(U"Y");
    s.ws.pianoRoll().setCursor({.track = bass, .tick = s.bar / 8, .pitch = 40});
    heard = 0;
    s.type(U"p");
    CHECK(s.ws.refused());
    CHECK(heard == 0);
    CHECK_FALSE(s.document.canUndo());
}

TEST_CASE("What's taken reaches the registers by any route: a later key, the prompt, a macro, .")
{
    // The registers are filled once a yank or delete is done, however it was asked for.
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Selecting s{ppqn};
    s.ws.setLineHandler(
        [&](const std::string& line)
        {
            const auto result = s.registry.runLine(line);
            if (!result.message.empty())
                s.ws.setMessage(result.message,
                                result.warning ? MessageKind::Warning : MessageKind::Information);
        });
    const auto count = [&](int pitch) { return std::ranges::count(pitches(s.document, 0), pitch); };
    const auto putBack = [&](std::u32string_view name, int pitch)
    {
        s.type(name);
        s.type(U"p");
        const auto found = count(pitch);
        s.type(U"u");
        return found;
    };

    // An operator named into a, its object on a later key: a, the history, not "0.
    s.type(U"\"ad");
    s.type(U"ib"); // bar 1 of the bass: 40
    CHECK(s.ws.message().ends_with(", into register a"));
    REQUIRE(count(40) == 0);
    CHECK(putBack(U"\"a", 40) == 1);
    CHECK(putBack(U"\"1", 40) == 1);
    s.type(U"\"0p");
    CHECK(s.ws.message() == "Register 0 is empty: it holds the last yank");

    // A yank at the prompt, of the whole bass: "0 and the history.
    const auto tracks = [&] { return s.document.song().tracks().size(); };
    s.type(U":track-yank");
    s.press(NamedKey::Enter);
    s.type(U"\"0p");
    CHECK(tracks() == 3);
    s.type(U"u");
    s.type(U"\"1p");
    CHECK(tracks() == 3);
    s.type(U"u");

    // A macro's delete as it's played, and . after it: each in the history, newest first.
    s.type(U"QqlddQ"); // bar 2: 41
    s.type(U"@q");     // bar 3: 42
    s.type(U"l.");     // . repeating the macro's change, its move too: bar 5, 44
    REQUIRE(count(41) + count(42) + count(44) == 0);
    CHECK(putBack(U"\"1", 44) == 1);
    CHECK(putBack(U"\"2", 42) == 1);
    CHECK(putBack(U"\"3", 41) == 1);
    CHECK(putBack(U"", 44) == 1); // the unnamed register, the newest

    // A Visual yank, bars 6 and 7: "0, and the history.
    s.type(U"gg5lvly");
    CHECK(putBack(U"\"0", 45) == 2);
    CHECK(putBack(U"\"1", 46) == 2);
}
