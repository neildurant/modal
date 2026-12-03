// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/punch_song.hpp"

#include <modal/core/document.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/demo_song.hpp>
#include <modal/ui/palette.hpp>
#include <modal/ui/settings.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

std::vector<std::string> titles(const std::vector<PaletteItem>& items, std::string_view query)
{
    std::vector<std::string> found;
    for (const auto i : paletteMatches(items, query))
    {
        found.push_back(items[i].title);
    }
    return found;
}

} // namespace

TEST_CASE("the palette matches titles, then words, then letters in order, then descriptions")
{
    const std::vector<PaletteItem> items{
        {.name = "velocity-compress",
         .title = "Velocity compress",
         .description = "Bring velocities nearer their average",
         .aliases = "",
         .offered = true},
        {.name = "zoom-in",
         .title = "Zoom in",
         .description = "Fewer bars",
         .aliases = "",
         .offered = true},
        {.name = "velocity-ramp",
         .title = "Velocity ramp",
         .description = "Change velocity across a range",
         .aliases = "crescendo diminuendo",
         .offered = true},
        {.name = "grid",
         .title = "Grid",
         .description = "The track's grid",
         .aliases = "",
         .offered = false},
        {.name = "section-rename",
         .title = "Section rename",
         .description = "Rename the section",
         .aliases = "",
         .offered = true},
    };
    // Starting the title, ignoring case.
    CHECK(titles(items, "vel") == std::vector<std::string>{"Velocity compress", "Velocity ramp"});
    CHECK(titles(items, "ZOOM") == std::vector<std::string>{"Zoom in"});
    // A word of it, after the titles that start with it.
    CHECK(titles(items, "ren") == std::vector<std::string>{"Section rename"});
    // Its letters in order.
    CHECK(titles(items, "vcomp") == std::vector<std::string>{"Velocity compress"});
    // In the description or other names.
    CHECK(titles(items, "crescendo") == std::vector<std::string>{"Velocity ramp"});
    CHECK(titles(items, "bars") == std::vector<std::string>{"Zoom in"});
    // What does nothing here comes last; with nothing typed, everything.
    CHECK(titles(items, "") == std::vector<std::string>{"Section rename", "Velocity compress",
                                                        "Velocity ramp", "Zoom in", "Grid"});
    CHECK(titles(items, "qqq").empty());
}

TEST_CASE("the palette matches keys too, as typed: exactly first, then starting with it")
{
    const auto item = [](std::string name, std::string title, std::vector<std::string> keys)
    {
        return PaletteItem{.name = std::move(name),
                           .title = std::move(title),
                           .description = "",
                           .aliases = "",
                           .offered = true,
                           .keys = std::move(keys)};
    };
    const std::vector<PaletteItem> items{
        item("zoom-in", "Zoom in", {"zi"}), item("grid-finer", "Grid finer", {"zh"}),
        item("join", "Join", {"J"}),        item("cursor-down", "Cursor down", {"j", "<Down>"}),
        item("zebra", "Zebra", {}),
    };
    CHECK(titles(items, "zh").front() == "Grid finer");
    CHECK(titles(items, "J").front() == "Join");
    CHECK(titles(items, "j").front() == "Cursor down");
    CHECK(titles(items, "<Down>").front() == "Cursor down");
    // The title starting with it, then keys starting with it.
    CHECK(titles(items, "z") == std::vector<std::string>{"Zebra", "Zoom in", "Grid finer"});
    // < alone is the key <, not the start of every key written in <>.
    CHECK(titles(items, "<").empty());
    CHECK(titles(items, "<D").front() == "Cursor down");
}

TEST_CASE("the palette finds a key typed without modifiers bound with them, to look a key up")
{
    const auto item = [](std::string name, std::vector<std::string> keys)
    {
        return PaletteItem{.name = name,
                           .title = std::move(name),
                           .description = "",
                           .aliases = "",
                           .offered = true,
                           .keys = std::move(keys)};
    };
    const std::vector<PaletteItem> items{
        item("Play", {"<Space>"}),     item("Back", {"<S-Space>"}), item("Cursor", {"<C-Space>"}),
        item("Rewind", {",T<Space>"}), item("Delete", {"<C-S-d>"}), item("Down", {"j", "<Down>"}),
    };
    using List = std::vector<std::string>;
    // The exact key first, then the same key with modifiers.
    CHECK(titles(items, "<Space>") == List{"Play", "Back", "Cursor"});
    CHECK(titles(items, "<space>") == List{"Back", "Cursor", "Play"});
    CHECK(titles(items, "<Spa") == List{"Back", "Cursor", "Play"});
    // Its name alone finds it anywhere in the keys, with or without modifiers.
    CHECK(titles(items, "Space") == List{"Back", "Cursor", "Play", "Rewind"});
    CHECK(titles(items, "<d>") == List{"Delete"});
    // Modifiers typed are kept to.
    CHECK(titles(items, "<C-Space>") == List{"Cursor"});
    CHECK(titles(items, "<C-") == List{"Cursor", "Delete"});
}

namespace
{

struct Paletting
{
    explicit Paletting(core::Song song = demoSong())
        : document(std::move(song))
    {
        registry.add(windowCommands());
        ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
        ws.setLineHandler(
            [this](const std::string& line)
            {
                const auto result = registry.runLine(line);
                if (!result.message.empty())
                {
                    ws.setMessage(result.message,
                                  result.warning ? MessageKind::Warning : MessageKind::Information);
                }
            });
    }

    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            ws.handle(Key::typed(key), 0);
        }
    }
    void press(const Key& key) { ws.handle(key, 0); }
    void open() { press(Key::typed(U'p', kCtrl)); }

    // The palette's rows, from the top, under the line: best first, or in song order.
    std::vector<std::u32string> rows() const
    {
        std::vector<std::pair<int, std::u32string>> found;
        const auto frame = ws.frame();
        const auto& status =
            std::ranges::find(frame, Role::MessageLine, &Region::background)->bounds;
        for (const auto& region : frame)
        {
            // The panel just above the message row, its first run each row's title.
            if (region.background != Role::Panel || region.text.empty() ||
                region.bounds.y + region.bounds.height != status.y)
            {
                continue;
            }
            for (const auto& run : region.text)
            {
                if (run.x == region.text.front().x)
                {
                    found.emplace_back(run.y, run.text);
                }
            }
        }
        std::ranges::sort(found); // from the top
        std::vector<std::u32string> result;
        for (const auto& [y, text] : found)
        {
            result.push_back(text);
        }
        return result;
    }

    // The prompt's line, on its row above the palette or the status line.
    std::u32string prompt() const
    {
        std::u32string text;
        const auto frame = ws.frame();
        for (const auto& run : frame[frame.size() - 2].text)
        {
            text += run.text;
        }
        return text;
    }

    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("Ctrl-p opens the palette at the prompt, and Enter runs the command chosen")
{
    Paletting p;
    p.open();
    CHECK(p.ws.mode() == Mode::CommandLine);
    CHECK(p.prompt().starts_with(U"Command: "));
    CHECK_FALSE(p.rows().empty());
    p.type(U"zoom in");
    REQUIRE_FALSE(p.rows().empty());
    CHECK(p.rows().front() == U"Zoom in");
    const auto zoom = p.ws.arrangement().page().zoom();
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(p.ws.arrangement().page().zoom() == zoom - 1);
    CHECK(p.ws.message() == "Also: zi"); // its keys, to learn

    // By its keys, as remembered.
    p.open();
    p.type(U"zo");
    REQUIRE_FALSE(p.rows().empty());
    CHECK(p.rows().front() == U"Zoom out");
}

TEST_CASE("typing Space in the palette finds every command on a key with Space")
{
    Paletting p;
    for (const auto* typed : {U"Space", U"<Space>"})
    {
        p.open();
        p.type(typed);
        const auto rows = p.rows();
        for (const auto* title : {U"Play toggle", U"Play stop back", U"Play cursor"})
        {
            CHECK(std::ranges::find(rows, title) != rows.end());
        }
        p.press(Key::of(NamedKey::Escape));
    }
}

TEST_CASE("in the palette, Up and Down choose, Tab puts the command on the prompt")
{
    Paletting p;
    p.open();
    p.type(U"zoom");
    const auto rows = p.rows();
    REQUIRE(rows.size() >= 2);
    p.press(Key::of(NamedKey::Down)); // away from the line, to the next match
    p.press(Key::typed(U'p', kCtrl));
    p.press(Key::typed(U'n', kCtrl));
    p.press(Key::of(NamedKey::Tab));
    CHECK(p.ws.mode() == Mode::CommandLine);
    CHECK(p.ws.commandLine().text().ends_with(U" "));
    CHECK(p.prompt().starts_with(U":"));
    p.press(Key::of(NamedKey::Escape));

    // A command that must have an argument goes to the prompt, its choices showing.
    static constexpr std::array kNeeding{CommandInfo{
        .name = "needs-a-name", .description = "Takes a name", .usage = "NAME", .keys = false}};
    p.registry.add(kNeeding);
    p.open();
    p.type(U"needs");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::CommandLine);
    CHECK(p.ws.commandLine().text() == U"needs-a-name ");
    p.press(Key::of(NamedKey::Escape));

    // Escape closes it.
    p.open();
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.mode() == Mode::Normal);
}

TEST_CASE("the palette from Visual mode runs commands as their keys would there")
{
    Paletting p;
    const auto statusOf = [&]
    {
        std::u32string text;
        const auto frame = p.ws.frame();
        for (const auto* region :
             {&*std::ranges::find(frame, Role::MessageLine, &Region::background), &frame.back()})
            for (const auto& run : region->text)
                text += run.text;
        return text;
    };
    p.type(U"vl");
    p.open();
    CHECK(p.prompt().starts_with(U"Command on bars 1–2 on every track: "));
    // Escape goes back to the selection.
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.mode() == Mode::Visual);

    // Cutting at the edges, on for the selection.
    p.open();
    p.type(U"cut at");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::Visual);
    CHECK(p.ws.message() == "Also: |");
    p.type(U"oo"); // the message gone, the selection's said
    CHECK(statusOf().find(U"cutting at the edges") != std::u32string::npos);

    // An operator, on the selection.
    p.open();
    p.type(U"operator delete");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(p.document.modified());
}

TEST_CASE("the palette chooses nothing until something's typed or moved to")
{
    Paletting p;
    p.open();
    const auto zoom = p.ws.arrangement().page().zoom();
    p.press(Key::of(NamedKey::Enter)); // nothing chosen: nothing runs
    CHECK(p.ws.mode() == Mode::CommandLine);
    p.press(Key::of(NamedKey::Down)); // the best
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.arrangement().page().zoom() == zoom);
    // Typing chooses the best of what matches; deleting it all, none again.
    p.open();
    p.type(U"z");
    p.press(Key::of(NamedKey::Backspace));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::CommandLine);
}

TEST_CASE("the palette leaves out the commands for config files")
{
    Paletting p;
    p.registry.add(configCommands());
    p.open();
    p.type(U"cgroup");
    CHECK((p.rows().empty() || p.rows().front() != U"Cgroup"));
    p.press(Key::of(NamedKey::Escape));
    p.open();
    p.type(U"set");
    REQUIRE_FALSE(p.rows().empty());
    CHECK(p.rows().front() == U"Set"); // set stays
}

TEST_CASE("the palette ranks commands by how often and how lately they're run from it")
{
    Paletting p;
    std::int64_t now = 1'800'000'000;
    p.ws.setClock([&] { return now; });
    int written = 0;
    p.ws.setRemembered({}, [&](const Remembered&) { ++written; });

    // Run Zoom out twice from the palette.
    for (int i = 0; i < 2; ++i)
    {
        p.open();
        p.type(U"zoom out");
        p.press(Key::of(NamedKey::Enter));
    }
    CHECK(written == 2);
    CHECK(p.ws.remembered().rank("zoom-out", now) > 0);

    // Now it's chosen as the palette opens, so Enter runs it again.
    const auto zoom = p.ws.arrangement().page().zoom();
    p.open();
    CHECK(p.rows().front() == U"Zoom out");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.arrangement().page().zoom() == zoom + 1);

    // And first among what matches: zoom finds Zoom out before Zoom in.
    p.open();
    p.type(U"zoom");
    CHECK(p.rows().front() == U"Zoom out");
    p.press(Key::of(NamedKey::Escape));

    // Forgotten, nothing's chosen at first again.
    p.ws.setLineHandler([&](const std::string& line) { p.registry.runLine(line); });
    p.type(U":palette-forget");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.remembered().rank("zoom-out", now) == 0);
    p.open();
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::CommandLine);
}

TEST_CASE("a first character searches other things: @ sections, # tracks, ' labels, ? settings")
{
    Paletting p;
    const auto& song = p.document.song();
    p.document.edit("Label", {},
                    [](core::Song& s) { s.setLabel(4 * core::kPpqn.whole(), "Fill"); });

    // @ goes to a section.
    REQUIRE(song.sections().size() > 1);
    const auto& second = song.sections()[1]->name();
    p.open();
    p.type(U"@");
    CHECK(p.rows().size() == song.sections().size());
    p.type(decodeUtf8(second));
    REQUIRE_FALSE(p.rows().empty());
    CHECK(p.rows().front() == decodeUtf8(second));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(p.ws.arrangement().page().time() == song.sectionStart(1));

    // # goes to a track.
    const auto last = song.tracks().size() - 1;
    p.open();
    p.type(U"#");
    CHECK(p.rows().size() == std::min<std::size_t>(song.tracks().size(), 10)); // as fit
    // As the palette names it: by its name, or its number if it has none.
    const auto& named = song.tracks()[last]->name;
    p.type(decodeUtf8(named.empty() ? "Track " + std::to_string(last + 1) : named));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.arrangement().page().track() == last);

    // ' goes to a label.
    p.open();
    p.type(U"'fill");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.arrangement().page().bar() == 5);

    // ? puts a setting on the : prompt, with its value, to change.
    Settings settings;
    p.ws.setSettings(&settings);
    p.open();
    p.type(U"?hintdel");
    REQUIRE_FALSE(p.rows().empty());
    CHECK(p.rows().front() == U"hintdelay");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::CommandLine);
    CHECK(p.ws.commandLine().text() ==
          U"set hintdelay=" + decodeUtf8(formatValue(settings.find("hintdelay")->value)));
}

TEST_CASE("the palette finds each piece of a take and jumps to its arrangement lane")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = modal::test::punchSong(ppqn);
    REQUIRE(song.renameSection(1, "Chorus"));
    const auto keys = song.tracks().front()->id();
    song.addTrack("Bass");
    const auto bass = song.tracks().back()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto boundary = song.sectionStart(1);
    const auto start = boundary - beat;
    core::EventList notes;
    notes.insert({start, core::Note{60, 90, beat}});
    notes.insert({boundary, core::Note{62, 90, beat}});
    song.addRecordedTake(bass, start, boundary + beat, 0, notes);
    const auto take = song.sections()[0]->content(bass)->takes.front().id;
    const auto empty = core::newTake(song, 1, keys, 0, bar);
    REQUIRE(empty != 0);
    Paletting p{std::move(song)};
    const auto title = [](auto id) { return U"Take " + decodeUtf8(std::to_string(id)); };

    p.type(U"gr");
    REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
    const auto version = p.document.version();
    p.open();
    p.type(U"$");
    CHECK(p.rows() == std::vector{title(take), title(empty), title(take)});
    const auto frame = p.ws.frame();
    const auto shows = [&](std::u32string_view description)
    {
        return std::ranges::any_of(frame,
                                   [&](const Region& region)
                                   {
                                       return std::ranges::find(region.text, description,
                                                                &TextRun::text) !=
                                              region.text.end();
                                   });
    };
    CHECK(shows(U"Bass · A · bar 2"));
    CHECK(shows(U"Bass · Chorus · bar 3"));
    p.type(decodeUtf8(std::to_string(take)));
    REQUIRE(p.rows() == std::vector{title(take), title(take)});
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.shown() == ViewKind::Arrangement);
    CHECK(p.ws.arrangement().page().track() == 1);
    CHECK(p.ws.arrangement().page().time() == start);
    CHECK(p.ws.arrangement().page().laneTake() == take);
    p.press(Key::typed(U'o', kCtrl));
    CHECK(p.ws.shown() == ViewKind::PianoRoll);

    p.open();
    p.type(U"$bass");
    REQUIRE(p.rows() == std::vector{title(take), title(take)});
    p.press(Key::of(NamedKey::Down));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.arrangement().page().time() == boundary);
    CHECK(p.ws.arrangement().page().laneTake() == take);

    p.open();
    p.type(U"$" + decodeUtf8(std::to_string(empty)));
    CHECK(p.rows() == std::vector{title(empty)}); // the number also occurs in another row's bars
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.arrangement().page().laneTake() == take);

    p.open();
    p.type(U"$chorus");
    REQUIRE(p.rows() == std::vector{title(empty), title(take)});
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.arrangement().page().track() == 0);
    CHECK(p.ws.arrangement().page().laneTake() == empty);
    CHECK(p.document.version() == version);
    p.type(U"''");
    CHECK(p.ws.arrangement().page().track() == 1);
    CHECK(p.ws.arrangement().page().time() == boundary);
}

TEST_CASE(
    "sections, tracks and labels are listed top down in song order, the keys moving as it looks")
{
    Paletting p;
    const auto& song = p.document.song();
    const auto tracks = song.tracks().size();
    REQUIRE(tracks > 10);
    const auto name = [&](std::size_t i)
    {
        const auto& named = song.tracks()[i]->name;
        return decodeUtf8(named.empty() ? "Track " + std::to_string(i + 1) : named);
    };
    p.open();
    p.type(U"#");
    // From the top, the conductor first, then the arrangement's order.
    auto rows = p.rows();
    REQUIRE(rows.size() == 10);
    CHECK(rows.front() == U"Conductor");
    CHECK(rows[1] == name(0));
    CHECK(rows.back() == name(8));

    // Down from none chosen is the first; End the last, the list scrolling to it.
    p.press(Key::of(NamedKey::Down));
    p.press(Key::of(NamedKey::Down));
    p.press(Key::of(NamedKey::End));
    rows = p.rows();
    CHECK(rows.back() == name(tracks - 1));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.arrangement().page().track() == tracks - 1);

    // Home is the top: the conductor, its list shown in the event list.
    p.open();
    p.type(U"#");
    p.press(Key::of(NamedKey::End));
    p.press(Key::of(NamedKey::Home));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.shown() == ViewKind::EventList);
    CHECK(p.ws.eventList().track() == 0);
    p.type(U"ga");

    // For commands too, the best is at the top: End goes down to the worst, Home back up.
    p.open();
    p.type(U"zoom");
    p.press(Key::of(NamedKey::End));
    p.press(Key::of(NamedKey::Home));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Also: zi"); // Zoom in, the best match
}

TEST_CASE("Zen mode follows the writing views and brings back the inspector while editing")
{
    Paletting p;
    const auto atTop = [&](Role role)
    {
        return std::ranges::any_of(p.ws.frame(), [&](const Region& region)
                                   { return region.bounds.y == 0 && region.background == role; });
    };
    const auto messageRow = [&]
    {
        const auto frame = p.ws.frame();
        return std::ranges::any_of(frame,
                                   [&](const Region& region)
                                   {
                                       return region.background == Role::MessageLine &&
                                              region.bounds.y ==
                                                  frame.back().bounds.y - kCell.height;
                                   });
    };
    const auto command = [&](std::u32string_view line)
    {
        p.type(line);
        p.press(Key::of(NamedKey::Enter));
    };

    REQUIRE(atTop(Role::Bar));
    const auto cursor = p.ws.arrangement().cursor();
    p.type(U",Tz");
    CHECK(p.ws.message() == "Zen mode on");
    CHECK_FALSE(atTop(Role::Bar));
    CHECK(p.ws.arrangement().cursor() == cursor);
    CHECK(messageRow());
    p.type(U"l");
    CHECK_FALSE(messageRow());
    p.type(U"gse");
    REQUIRE(p.ws.arrangement().inspectorEditor().active());
    CHECK(atTop(Role::Panel));
    p.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(p.ws.arrangement().inspectorEditor().active());
    p.type(U"j");

    p.type(U"ge");
    CHECK(p.ws.shown() == ViewKind::EventList);
    CHECK(atTop(Role::Bar));
    p.type(U"gr");
    REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
    CHECK_FALSE(atTop(Role::Bar));
    command(U":zen on");
    CHECK_FALSE(atTop(Role::Bar));
    command(U":zen perhaps");
    CHECK(p.ws.message() == "Use :zen, :zen on or :zen off");
    CHECK_FALSE(atTop(Role::Bar));

    p.type(U"oe");
    REQUIRE(p.ws.pianoRoll().inspectorEditor().active());
    const auto editor = p.ws.frame();
    CHECK(
        std::ranges::any_of(editor, [](const Region& region)
                            { return region.bounds.y == 0 && region.background == Role::Panel; }));
    p.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(p.ws.pianoRoll().inspectorEditor().active());
    CHECK_FALSE(atTop(Role::Bar));

    p.type(U":zen of");
    p.press(Key::of(NamedKey::Tab));
    CHECK(p.ws.commandLine().text().starts_with(U"zen off"));
    p.press(Key::of(NamedKey::Enter));
    CHECK(atTop(Role::Bar));
    command(U":zen off");
    CHECK(atTop(Role::Bar));
    command(U":zen");
    CHECK_FALSE(atTop(Role::Bar));
}

TEST_CASE("the : prompt shows the arguments a command takes, and the palette asks for them")
{
    Paletting p;
    const auto hint = [&]
    {
        std::u32string dimmed;
        const auto frame = p.ws.frame();
        for (const auto& run : frame[frame.size() - 2].text)
        {
            if (run.style.foreground == Role::Dim)
            {
                dimmed = run.text;
            }
        }
        return dimmed;
    };
    p.type(U":bar-insert");
    CHECK(hint().empty()); // not until a space after the name
    p.type(U" ");
    CHECK(hint() == U"[N] [METER]");
    p.type(U"2");
    CHECK(hint() == U"[METER]");
    p.type(U" 3/4");
    CHECK(hint().empty());
    p.press(Key::of(NamedKey::Escape));

    // In the palette, its arguments after its title; Enter puts it on the prompt, the hint
    // showing, rather than running it.
    p.open();
    p.type(U"bar insert");
    const auto end = p.document.song().end();
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.mode() == Mode::CommandLine);
    CHECK(p.ws.commandLine().text() == U"bar-insert ");
    CHECK(hint() == U"[N] [METER]");
    CHECK(p.document.song().end() == end); // nothing yet
    p.press(Key::of(NamedKey::Escape));
}

TEST_CASE("the palette says what a command does in the view the cursor is in")
{
    // Decided October 2026, built November 2026: not one sentence covering every view.
    Paletting p;
    const auto shows = [&](std::u32string_view text)
    {
        const auto frame = p.ws.frame();
        return std::ranges::any_of(frame,
                                   [&](const Region& region)
                                   {
                                       return std::ranges::any_of(region.text, [&](const auto& run)
                                                                  { return run.text == text; });
                                   });
    };
    p.open();
    p.type(U"cursor-left-scroll");
    CHECK(shows(U"Move left, scrolling to keep the cursor in place"));
    p.press(Key::of(NamedKey::Escape));
    p.type(U"ge");
    p.open();
    p.type(U"cursor-left-scroll");
    CHECK(shows(U"Move to the field before, scrolling to keep the cursor in place"));
}

TEST_CASE(
    "the palette's line is at its top, as high however many match, with how many at its right")
{
    Paletting p;
    p.open();
    const auto layout = [&]
    {
        const auto frame = p.ws.frame();
        const auto& status = frame.back().bounds;
        const auto& line = frame[frame.size() - 2];
        std::u32string text;
        for (const auto& run : line.text)
            text += run.text;
        return std::tuple{status.y - line.bounds.y, text, line.bounds.y + line.bounds.height};
    };
    const auto [tall, all, lineEnd] = layout();
    // The matches under the line, down to the message row; nothing covers it or the status line.
    const auto frame = p.ws.frame();
    const auto row = std::ranges::find(frame, Role::MessageLine, &Region::background)->bounds;
    CHECK(std::ranges::any_of(frame,
                              [&](const Region& r)
                              {
                                  return r.background == Role::Panel && r.bounds.y == lineEnd &&
                                         r.bounds.y + r.bounds.height == row.y;
                              }));
    CHECK(all.find(U"Command: ") == 0);
    p.type(U"zoom in");
    const auto [narrowed, text, end] = layout();
    CHECK(narrowed == tall); // the line stays put
    CHECK(text.ends_with(U"1/" + decodeUtf8(std::to_string(p.rows().size()))));
}
