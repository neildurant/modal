// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/fake_clock.hpp"
#include "support/playback.hpp"
#include "support/temp_directory.hpp"

#include <modal/core/document.hpp>
#include <modal/core/drum_map_file.hpp>
#include <modal/core/player.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song_file.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/arrange_page.hpp>
#include <modal/ui/backups.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/cell_grid.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/demo_song.hpp>
#include <modal/ui/file_commands.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/layout.hpp>
#include <modal/ui/ports.hpp>
#include <modal/ui/remembered.hpp>
#include <modal/ui/sdl/window.hpp>
#include <modal/ui/status_bar.hpp>
#include <modal/ui/style.hpp>
#include <modal/ui/themes.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <SDL3/SDL.h>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace modal::ui;
using namespace modal::ui::sdl;

namespace
{

std::unique_ptr<Window> offscreen(int width, int height, FontOptions font = {},
                                  int minimumColumns = 0, int minimumRows = 0)
{
    auto opened = Window::open({.title = "test",
                                .columns = 0,
                                .rows = 0,
                                .width = width,
                                .height = height,
                                .offscreen = true,
                                .font = std::move(font),
                                .minimumColumns = minimumColumns,
                                .minimumRows = minimumRows});
    if (const auto* error = std::get_if<std::string>(&opened))
    {
        FAIL(*error);
    }
    return std::move(std::get<std::unique_ptr<Window>>(opened));
}

// A region covering the whole window holding one run of text.
Region textRegion(const Window& window, TextRun run)
{
    Region region{.bounds = {0, 0, window.pixelWidth(), window.pixelHeight()},
                  .background = Role::Background,
                  .text = {},
                  .under = {},
                  .over = {}};
    region.text.push_back(std::move(run));
    return region;
}

// How many pixels in a cell aren't the background.
int inked(const Window& window, int x, int y, CellSize cell, Colour background)
{
    int count = 0;
    for (int dy = 0; dy < cell.height; ++dy)
    {
        for (int dx = 0; dx < cell.width; ++dx)
        {
            count += window.pixel(x + dx, y + dy) != background ? 1 : 0;
        }
    }
    return count;
}

} // namespace

TEST_CASE("an offscreen window draws frames that can be read back")
{
    auto window = offscreen(64, 48);
    CHECK(window->pixelWidth() >= 64);
    CHECK(window->pixelHeight() >= 48);
    CHECK(window->pixel(0, 0) == std::nullopt); // nothing drawn yet

    const auto theme = *builtInTheme("dark");
    window->draw({}, theme);
    CHECK(window->pixel(0, 0) == theme[Role::Chrome]); // around the view
    CHECK(window->pixel(window->pixelWidth() - 1, window->pixelHeight() - 1) ==
          theme[Role::Chrome]);
    CHECK(window->pixel(window->pixelWidth(), 0) == std::nullopt);
}

TEST_CASE("the built-in font gives cells taller than they are wide, growing with its size")
{
    auto window = offscreen(320, 200);
    const auto cell = window->cellSize();
    CHECK(cell.width > 0);
    CHECK(cell.height > cell.width);

    REQUIRE(window->setFont({.file = "", .points = 24.0f}).empty());
    CHECK(window->cellSize().width > cell.width);
    CHECK(window->cellSize().height > cell.height);
}

TEST_CASE("the built-in font has every character the status line uses, in both weights")
{
    // Found after a trial, when ↻ LOOP showed U+FFFD: JetBrains Mono has no circular arrows.
    auto window = offscreen(320, 200);
    std::u32string used;
    using TransportState = StatusBarState::TransportState;
    for (const auto state :
         {TransportState::Stopped, TransportState::Playing, TransportState::Looping,
          TransportState::PlaybackCountIn, TransportState::PlaybackPreRoll, TransportState::CountIn,
          TransportState::PreRoll, TransportState::Recording, TransportState::Overdubbing})
    {
        StatusBarState status;
        StatusBarState::Transport transport;
        transport.state = state;
        status.transport = transport;
        status.armed = 2;
        status.punch = status.loop = status.modified = status.quantizeBypassed = true;
        const auto bar = statusBar(status, 4000, window->cellSize());
        for (const auto* side : {&bar.left, &bar.right})
            for (const auto& segment : *side)
                used += decodeUtf8(segment.text);
    }
    for (const auto character : used)
    {
        CAPTURE(static_cast<std::uint32_t>(character));
        CHECK(window->hasGlyph(character));
        CHECK(window->hasGlyph(character, true));
    }
}

TEST_CASE("a font that can't be opened is reported, and the old one kept")
{
    auto window = offscreen(320, 200);
    const auto cell = window->cellSize();
    const auto error = window->setFont({.file = "no such font.ttf", .points = 12.0f});
    CHECK(error.find("no such font.ttf") != std::string::npos);
    CHECK(window->cellSize() == cell);
}

TEST_CASE("text runs are drawn in their styles' colours, one character to a cell")
{
    auto window = offscreen(320, 200);
    const auto theme = *builtInTheme("dark");
    const auto cell = window->cellSize();
    Region region = textRegion(*window, {cell.width, cell.height * 2, U"█ █",
                                         Style{Role::Note, Role::Background, kPlain}});
    region.text.push_back({0, cell.height * 4, U"  ", Style{Role::Text, Role::Selection, kPlain}});
    region.text.push_back(
        {0, cell.height * 5, U"  ", Style{Role::Text, Role::Selection, kReverse}});
    window->draw({region}, theme);

    const auto middle = [&](int column, int row)
    {
        return window->pixel(column * cell.width + cell.width / 2,
                             row * cell.height + cell.height / 2);
    };
    CHECK(middle(0, 2) == theme[Role::Background]);
    CHECK(middle(1, 2) == theme[Role::Note]); // full blocks in columns 1 and 3
    CHECK(middle(2, 2) == theme[Role::Background]);
    CHECK(middle(3, 2) == theme[Role::Note]);
    CHECK(middle(1, 4) == theme[Role::Selection]); // a run's background
    CHECK(middle(2, 4) == theme[Role::Background]);
    CHECK(middle(1, 5) == theme[Role::Text]); // reversed
}

TEST_CASE("bold text is heavier, and underlining draws a line across the cells")
{
    auto window = offscreen(320, 200);
    const auto theme = *builtInTheme("dark");
    const auto cell = window->cellSize();
    Region region = textRegion(*window, {0, 0, U"M", Style{}});
    region.text.push_back({cell.width * 2, 0, U"M", Style{Role::Text, Role::Background, kBold}});
    region.text.push_back(
        {0, cell.height * 2, U"   ", Style{Role::Accent, Role::Background, kUnderline}});
    window->draw({region}, theme);

    const auto background = theme[Role::Background];
    CHECK(inked(*window, cell.width * 2, 0, cell, background) >
          inked(*window, 0, 0, cell, background));

    // Somewhere down the underlined cells' middle column there's the line, across all three.
    int lineRow = -1;
    for (int y = cell.height * 2; y < cell.height * 3 && lineRow < 0; ++y)
    {
        if (window->pixel(cell.width / 2, y) == theme[Role::Accent])
        {
            lineRow = y;
        }
    }
    REQUIRE(lineRow >= 0);
    CHECK(window->pixel(cell.width * 3 - 1, lineRow) == theme[Role::Accent]);
    CHECK(window->pixel(cell.width * 3, lineRow) == background);
}

TEST_CASE(
    "an inset background stops short of the cell's top and bottom, the region's showing there")
{
    auto window = offscreen(320, 200);
    const auto theme = *builtInTheme("dark");
    const auto cell = window->cellSize();
    Region region{.bounds = {0, 0, window->pixelWidth(), cell.height},
                  .background = Role::Bar,
                  .text = {},
                  .under = {},
                  .over = {}};
    region.text.push_back({0, 0, U"  ", Style{Role::Text, Role::Indicator, kInset}});
    region.text.push_back({cell.width * 3, 0, U"  ", Style{Role::Text, Role::Indicator, kPlain}});
    window->draw({region}, theme);
    CHECK(window->pixel(1, 0) == theme[Role::Bar]);
    CHECK(window->pixel(1, cell.height / 2) == theme[Role::Indicator]);
    CHECK(window->pixel(1, cell.height - 1) == theme[Role::Bar]);
    CHECK(window->pixel(cell.width * 3 + 1, 0) == theme[Role::Indicator]); // not inset
}

TEST_CASE("a region is clipped to its bounds, with shapes under and over its text")
{
    auto window = offscreen(320, 200);
    const auto theme = *builtInTheme("dark");
    Region region{.bounds = {10, 10, 40, 30},
                  .background = Role::Bar,
                  .text = {},
                  .under = {{{-100, -100, 1000, 1000}, Role::Note, 255}},
                  .over = {{{20, 0, 5, 30}, Role::Label, 255}}};
    window->draw({region}, theme);
    CHECK(window->pixel(9, 9) == theme[Role::Chrome]);
    CHECK(window->pixel(10, 10) == theme[Role::Note]);
    CHECK(window->pixel(49, 39) == theme[Role::Note]);
    CHECK(window->pixel(50, 40) == theme[Role::Chrome]);
    CHECK(window->pixel(32, 20) == theme[Role::Label]); // over, offset by the bounds
}

TEST_CASE("a bottom bar touches the bottom edge, whatever the window's height")
{
    auto window = offscreen(320, 203);
    auto theme = *builtInTheme("dark");
    theme.set(Role::Chrome, theme[Role::Background]); // the built-in chrome is the bar's colour
    const auto cell = window->cellSize();
    const int width = window->pixelWidth();
    const int height = window->pixelHeight();
    const auto layout = layoutWindow(width, height, cell, 1, 1);

    Region bottom = layoutBar({{}, {}, {}, Role::Bar}, width, cell, BarSpacing::forCell(cell));
    bottom.bounds = layout.bottom[0];
    window->draw({bottom}, theme);
    CHECK(window->pixel(0, height - 1) == theme[Role::Bar]);
    CHECK(window->pixel(0, height - cell.height) == theme[Role::Bar]);
    CHECK(window->pixel(0, height - cell.height - 1) == theme[Role::Background]);
}

TEST_CASE("a window can't be smaller than its minimum size in cells")
{
    auto window = offscreen(100, 100, {}, 20, 8);
    const auto cell = window->cellSize();
    CHECK(window->pixelWidth() >= 20 * cell.width);
    CHECK(window->pixelHeight() >= 8 * cell.height);

    // A larger font raises the minimum, and the window grows to it.
    REQUIRE(window->setFont({.file = "", .points = 24.0f}).empty());
    CHECK(window->pixelWidth() >= 20 * window->cellSize().width);
    CHECK(window->pixelHeight() >= 8 * window->cellSize().height);
}

// Hidden: writes a sample of the font to look at, to MODAL_SAMPLE_BMP or font-sample.bmp.
TEST_CASE("a sample of the built-in font", "[.sample]")
{
    auto window = offscreen(640, 260);
    const auto cell = window->cellSize();
    CellGrid grid{64, 10};
    const Style plain{};
    grid.write(1, 1, "Modal: the quick brown fox, 0123456789", plain);
    grid.write(1, 2, "17:2:480 │ E3 (52) │ vel 96 │ F♯3 B♭2", plain);
    grid.write(1, 4, "┌───┬───┐ ░▒▓█ ▁▂▃▄▅▆▇█ ▏▎▍▌▋▊▉█", plain);
    grid.write(1, 5, "│ 1 │ 2 │ ▀▄▌▐ ←→↑↓ ▶◀▲▼ ●○ ·•…×±", plain);
    grid.write(1, 6, "├───┼───┤ ━┃═║╔╗╚╝ missing: ♮♩", plain);
    grid.write(1, 7, "└───┴───┘ {}[]()<>|\\/\"'`~!@#$%^&*_+-=", plain);
    grid.write(1, 8, "bold", Style{Role::Text, Role::Background, kBold});
    grid.write(6, 8, "underline", Style{Role::Text, Role::Background, kUnderline});
    grid.write(16, 8, "reverse", Style{Role::Text, Role::Background, kReverse});
    window->draw({gridRegion(grid, {0, 0, 640, 260}, cell, Role::Background)},
                 *builtInTheme("dark"));
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    CHECK(window->saveFrame(path != nullptr ? path : "font-sample.bmp"));
}

// Hidden: writes the event list, the arrangement, the piano roll and the arrangement sketch
// to look at, to MODAL_SAMPLE_BMP with "-events", "-events-light", "-playing",
// "-playing-light", "-marker", "-arrangement", "-conductor", "-piano", "-piano-light",
// "-arrange" and "-arrange-out" (zoomed out) before its extension, or to sample.bmp and so on.
TEST_CASE("a sample of the event list, the arrangement and the piano roll", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    for (const char32_t key : std::u32string_view{U"12jll"})
    {
        view.handle(Key::typed(key), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-events.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-events-light.bmp"));

    // Playing, three seconds in, the cursor left where it was.
    modal::test::RecordingSink sink;
    modal::test::FakeClock clock;
    modal::core::Engine engine{sink, clock};
    modal::core::Player player{engine,
                               [](std::string_view) { return modal::core::DestinationId{1}; }};
    player.update(document.song());
    view.setPlayer(&player);
    view.handle(Key::typed(U' '), 0);
    modal::test::runUntil(engine, clock, clock.time + std::chrono::seconds{3});
    view.wake(*view.deadline());
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-playing.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-playing-light.bmp"));
    CHECK(player.stop());
    view.wake(*view.deadline());
    for (const char32_t key : std::u32string_view{U"6km j"}) // the marker a row above the cursor
    {
        view.handle(Key::typed(key), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-marker.bmp"));
    view.run("view-tracks", 0);
    const auto beforeTracks = document.song();
    document.edit("Example track settings", {},
                  [](modal::core::Song& song)
                  {
                      song.updateTrack(
                          song.tracks()[0]->id(),
                          [&](modal::core::Track& track)
                          {
                              track.mute = true;
                              track.timeOffset = modal::core::TimeOffset::ticks(
                                  modal::core::NoteFraction{1, 16}.toTicks(song.ppqn()) - 14);
                          });
                      song.updateTrack(song.tracks()[1]->id(),
                                       [](modal::core::Track& track)
                                       {
                                           track.solo = true;
                                           track.arm = true;
                                           track.transpose = -12;
                                       });
                      song.updateTrack(song.tracks()[3]->id(),
                                       [](modal::core::Track& track) { track.thru = false; });
                      song.updateTrack(song.tracks()[2]->id(),
                                       [](modal::core::Track& track)
                                       {
                                           track.chaseNotes = false;
                                           track.velocityOffset = 15;
                                       });
                  });
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-tracks.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-tracks-light.bmp"));
    document.edit("Restore sample song", {}, [&](modal::core::Song& song) { song = beforeTracks; });
    // The Ports view, with a machine's ports: some enabled, aliased, one the default, one gone.
    modal::ui::PortTable ports;
    using modal::ui::PortDirection;
    ports.detected(PortDirection::Output, std::vector<std::string>{"Old Synth"});
    ports.detected(PortDirection::Input, std::vector<std::string>{"Xkey 1", "loopMIDI Port 1"});
    ports.detected(PortDirection::Output,
                   std::vector<std::string>{"loopMIDI Port 1", "Babyface Midi Port 1",
                                            "Microsoft GS Wavetable Synth"});
    ports.setEnabled(PortDirection::Input, "Xkey 1", true);
    ports.setAlias(PortDirection::Input, "Xkey 1", "Keys");
    ports.setEnabled(PortDirection::Output, "loopMIDI Port 1", true);
    ports.setAlias(PortDirection::Output, "loopMIDI Port 1", "Host");
    ports.setEnabled(PortDirection::Output, "Babyface Midi Port 1", true);
    ports.setAlias(PortDirection::Output, "Babyface Midi Port 1", "Babyface Out");
    ports.setEnabled(PortDirection::Output, "Old Synth", true);
    ports.setDefault(PortDirection::Output, "loopMIDI Port 1");
    ports.setDefault(PortDirection::Input, "Xkey 1");
    view.setPortControl({.table = [&] { return &ports; },
                         .change = [&](const modal::ui::PortTable& changed) { ports = changed; },
                         .look = [] {}});
    view.run("view-ports", 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-ports.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-ports-light.bmp"));
    // Tracks on those ports: Default and All dim, a port by alias, one gone and one disabled.
    view.run("view-tracks", 0);
    const auto beforePorts = document.song();
    document.edit("Example ports", {},
                  [](modal::core::Song& song)
                  {
                      const auto set = [&](std::size_t i, std::string port, std::string input)
                      {
                          song.updateTrack(song.tracks()[i]->id(),
                                           [&](modal::core::Track& track)
                                           {
                                               track.port = port;
                                               track.input = input;
                                           });
                      };
                      set(1, "Babyface Out", "Keys");
                      set(2, "Old Synth", std::string{modal::core::Track::kAllInputs});
                      set(3, "Microsoft GS Wavetable Synth", "Pads");
                  });
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-tracks-ports.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-tracks-ports-light.bmp"));
    document.edit("Restore sample song", {}, [&](modal::core::Song& song) { song = beforePorts; });
    view.run("view-arrangement", 0);
    for (const char32_t key : std::u32string_view{U"jj8l"})
    {
        view.handle(Key::typed(key), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-arrangement.bmp"));
    // The palette, its line at the top, and the : prompt's completion popup.
    view.handle(Key::typed(U'p', kCtrl), 0);
    for (const char32_t key : std::u32string_view{U"zo"})
    {
        view.handle(Key::typed(key), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-palette.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-palette-light.bmp"));
    view.handle(Key::of(NamedKey::Escape), 0);
    for (const char32_t key : std::u32string_view{U":bar-insert "})
    {
        view.handle(Key::typed(key), 0);
    }
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-complete.bmp"));
    view.handle(Key::of(NamedKey::Escape), 0);
    view.setPlayer(nullptr);
    view.run("track-previous", 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-conductor.bmp"));
    view.run("view-piano-roll", 0);
    view.handle(Key::of(NamedKey::Tab), 0); // onto a note
    view.handle(Key::of(NamedKey::Tab), 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-piano.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-piano-light.bmp"));
    // Eight bars about the Verse's start, with the play-from marker in view.
    view.setPlayer(&player);
    for (const char32_t key : std::u32string_view{U"8Gzzm zo"})
    {
        view.handle(Key::typed(key), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-piano-sections.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-piano-sections-light.bmp"));
    view.setPlayer(nullptr);

    const auto layout =
        layoutWindow(window->pixelWidth(), window->pixelHeight(), window->cellSize(), 1, 1);
    ArrangePage arrange{demoSong()};
    arrange.resize(layout.main, window->cellSize());
    arrange.moveTracks(6);
    arrange.moveBars(9);
    const auto draw = [&]
    {
        Frame frame;
        arrange.addRegions(frame);
        window->draw(frame, *builtInTheme("dark"));
    };
    draw();
    CHECK(window->saveFrame(base + "-arrange.bmp"));
    arrange.zoomBy(3); // to two whole notes to a column
    draw();
    CHECK(window->saveFrame(base + "-arrange-out.bmp"));
}

TEST_CASE("a window can open at a size in cells")
{
    auto opened = Window::open({.title = "test",
                                .columns = 30,
                                .rows = 10,
                                .width = 0,
                                .height = 0,
                                .offscreen = true,
                                .font = {},
                                .minimumColumns = 0,
                                .minimumRows = 0});
    REQUIRE(std::holds_alternative<std::unique_ptr<Window>>(opened));
    const auto& window = *std::get<std::unique_ptr<Window>>(opened);
    CHECK(window.pixelWidth() == 30 * window.cellSize().width);
    CHECK(window.pixelHeight() == 10 * window.cellSize().height);
}

namespace
{

// A key pressed, as SDL reports it: the key code with Shift applied, and the scancode of the
// key itself, if given.
void pushKey(SDL_Keycode code, SDL_Keymod mod = SDL_KMOD_NONE,
             SDL_Scancode scancode = SDL_SCANCODE_UNKNOWN)
{
    SDL_Event event{};
    event.key.type = SDL_EVENT_KEY_DOWN;
    event.key.key = code;
    event.key.scancode = scancode;
    event.key.mod = mod;
    event.key.down = true;
    REQUIRE(SDL_PushEvent(&event));
}

void pushText(const char* text)
{
    SDL_Event event{};
    event.text.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = text;
    REQUIRE(SDL_PushEvent(&event));
}

} // namespace

TEST_CASE("key presses reach the key handler as characters typed and named keys")
{
    auto window = offscreen(320, 200);
    // As a keyboard sends them: a press, then the text it types, if any.
    pushKey(SDLK_4, SDL_KMOD_LSHIFT);
    pushText("$");
    pushKey(SDLK_D, SDL_KMOD_LCTRL); // types nothing
    pushKey(SDLK_J, SDL_KMOD_LALT);
    pushText("j"); // typed with Alt by some systems, and the same key
    pushKey(SDLK_E, static_cast<SDL_Keymod>(SDL_KMOD_LCTRL | SDL_KMOD_RALT)); // AltGr
    pushText("€");
    pushKey(SDLK_ESCAPE);
    pushKey(SDLK_DOWN, SDL_KMOD_LSHIFT);
    pushKey(SDLK_F5);
    // With Shift as well, SDL's key code is shifted, but the key is still d, or =.
    const auto ctrlShift = static_cast<SDL_Keymod>(SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
    pushKey(SDLK_D | SDLK_EXTENDED_MASK, ctrlShift, SDL_SCANCODE_D); // a code SDL wouldn't give
    pushKey(SDLK_PLUS, ctrlShift, SDL_SCANCODE_EQUALS);
    pushKey(SDLK_KP_PLUS, SDL_KMOD_LCTRL); // the keypad's own, with Ctrl
    pushKey(SDLK_KP_PLUS);                 // and its character without
    pushText("+");
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));

    std::vector<Key> keys;
    int frames = 0;
    window->run({.redraw = [&](Window&) { ++frames; },
                 .key =
                     [&](const Key& key, std::int64_t)
                 {
                     keys.push_back(key);
                     return key.named == NamedKey::Escape;
                 },
                 .deadline = {},
                 .wake = {}});
    CHECK(keys == std::vector<Key>{Key::typed(U'$'), Key::typed(U'd', kCtrl),
                                   Key::typed(U'j', kAlt), Key::typed(U'€'),
                                   Key::of(NamedKey::Escape), Key::of(NamedKey::Down, kShift),
                                   Key::of(NamedKey::F5), Key::typed(U'd', kCtrl | kShift),
                                   Key::typed(U'=', kCtrl | kShift),
                                   Key::of(NamedKey::KeypadPlus, kCtrl), Key::typed(U'+')});
    CHECK(frames >= 1);
}

TEST_CASE("a window wakes at its handlers' deadline with no events, and draws if asked")
{
    auto window = offscreen(320, 200);
    const auto start = Window::now();
    std::optional<std::int64_t> deadline = start + 30;
    std::int64_t wokeAt = 0;
    int frames = 0;
    window->run({.redraw = [&](Window&) { ++frames; },
                 .key = {},
                 .deadline = [&] { return deadline; },
                 .wake =
                     [&](std::int64_t now)
                 {
                     wokeAt = now;
                     deadline.reset();
                     SDL_Event quit{};
                     quit.type = SDL_EVENT_QUIT;
                     SDL_PushEvent(&quit);
                     return true;
                 }});
    CHECK(wokeAt >= start + 30);
    CHECK(frames >= 2); // the first, and the one the wake-up asked for
}

TEST_CASE("Ctrl with Space, from either Ctrl key, plays from the cursor")
{
    auto window = offscreen(320, 200);
    pushKey(SDLK_SPACE, SDL_KMOD_LCTRL, SDL_SCANCODE_SPACE);
    pushKey(SDLK_SPACE, SDL_KMOD_RCTRL, SDL_SCANCODE_SPACE);
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    std::vector<Key> keys;
    window->run({.redraw = [](Window&) {},
                 .key =
                     [&](const Key& key, std::int64_t)
                 {
                     keys.push_back(key);
                     return false;
                 },
                 .deadline = {},
                 .wake = {}});
    REQUIRE(keys.size() == 2);
    const auto keymap = Workspace::defaultKeymap();
    for (const auto& key : keys)
    {
        CHECK(key == Key::typed(U' ', kCtrl));
        const auto match = keymap.match(Mode::Normal, std::vector<Key>{key});
        REQUIRE(match.binding != nullptr);
        CHECK(match.binding->command == "play-cursor");
    }
}

TEST_CASE("events are handled between frames even when the deadline is always past")
{
    // As while playing, when a frame takes longer to draw than the time between frames.
    auto window = offscreen(320, 200);
    pushKey(SDLK_ESCAPE);
    int keys = 0;
    int wakes = 0;
    constexpr int kGiveUp = 200; // then stop waking, so a loop that starves events still ends
    window->run({.redraw = [](Window&) {},
                 .key =
                     [&](const Key&, std::int64_t)
                 {
                     ++keys;
                     SDL_Event quit{};
                     quit.type = SDL_EVENT_QUIT;
                     SDL_PushEvent(&quit);
                     return false;
                 },
                 .deadline = [&]() -> std::optional<std::int64_t>
                 {
                     if (wakes >= kGiveUp)
                     {
                         return std::nullopt;
                     }
                     return Window::now() - 1;
                 },
                 .wake =
                     [&](std::int64_t)
                 {
                     ++wakes;
                     return true;
                 }});
    CHECK(keys == 1);
    CHECK(wakes < kGiveUp);
}

TEST_CASE("a window asked to close asks its handler first, and stays open if told to")
{
    auto window = offscreen(320, 200);
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    REQUIRE(SDL_PushEvent(&quit));
    REQUIRE(SDL_PushEvent(&quit));
    int asked = 0;
    window->run({.redraw = [](Window&) {},
                 .key = {},
                 .deadline = {},
                 .wake = {},
                 .closing = [&] { return ++asked == 2; }}); // not the first time
    CHECK(asked == 2);
}

TEST_CASE("a window's title can be changed")
{
    auto window = offscreen(320, 200);
    window->setTitle("song.modal [+] – Modal");
    CHECK(window->title() == "song.modal [+] – Modal");
}

TEST_CASE("closing a window ends its event loop once the events in hand are done")
{
    auto window = offscreen(320, 200);
    pushKey(SDLK_ESCAPE);
    pushKey(SDLK_ESCAPE);
    int keys = 0;
    window->run({.redraw = [](Window&) {},
                 .key =
                     [&](const Key&, std::int64_t)
                 {
                     ++keys;
                     window->close();
                     return false;
                 },
                 .deadline = {},
                 .wake = {}});
    CHECK(keys >= 1); // and it returned, with no quit event
}

// Hidden: writes the status line's indicators to look at, in the built-in themes and in
// variants of their colours, to MODAL_SAMPLE_BMP with "-status-…" before its extension, or to
// sample-status-….bmp: as a song opens, and armed to record with the click and a setting off.
TEST_CASE("a sample of the status line's indicators", "[.sample]")
{
    auto window = offscreen(1900, 120);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    modal::test::RecordingSink sink;
    modal::test::FakeClock clock;
    modal::core::Engine engine{sink, clock};
    modal::core::Player player{engine,
                               [](std::string_view) { return modal::core::DestinationId{1}; }};
    player.update(document.song());
    view.setPlayer(&player);

    // Variants: as built in; the settings in a muted blue with light text; each its own colour.
    const auto variants = [](Theme theme, bool dark)
    {
        std::vector<std::pair<std::string, Theme>> all{{"", theme}};
        auto muted = theme;
        const auto quiet = *parseColour(dark ? "#3d59a1" : "#9fb3e0");
        for (const auto role :
             {Role::IndicatorThru, Role::IndicatorAudition, Role::IndicatorRewind})
            muted.set(role, quiet);
        muted.set(Role::IndicatorLitText, *parseColour(dark ? "#e6e9f5" : "#1f2a52"));
        all.emplace_back("-muted", muted);
        auto own = theme;
        own.set(Role::IndicatorThru, theme[Role::TrackThru]);
        own.set(Role::IndicatorAudition, theme[Role::TrackSolo]);
        own.set(Role::IndicatorRewind, theme[Role::TrackChase]);
        own.set(Role::IndicatorCount, theme[Role::TrackQuantize]);
        all.emplace_back("-own", own);
        return all;
    };
    const auto save = [&](const std::string& state)
    {
        for (const auto& [name, dark] : {std::pair{"dark", true}, std::pair{"light", false}})
            for (const auto& [variant, theme] : variants(*builtInTheme(name), dark))
            {
                window->draw(view.frame(), theme);
                CHECK(window->saveFrame(base + "-status-" + state + (dark ? "" : "-light") +
                                        variant + ".bmp"));
            }
    };
    save("open");
    for (const char32_t key : std::u32string_view{U",ra,Ta"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Escape), 0);
    save("armed");
    // The message row: a message, a warning, the prompt, and a Visual selection.
    view.setMessage("Armed Bass to record", MessageKind::Information);
    save("message");
    view.setMessage("Bass is being recorded: change it once recording stops", MessageKind::Warning);
    save("warning");
    view.handle(Key::of(NamedKey::Escape), 0);
    for (const char32_t key : std::u32string_view{U":countin 2"})
        view.handle(Key::typed(key), 0);
    save("prompt");
    view.handle(Key::of(NamedKey::Escape), 0);
    for (const char32_t key : std::u32string_view{U"Vjj"})
        view.handle(Key::typed(key), 0);
    save("visual");
    view.handle(Key::of(NamedKey::Escape), 0);
    // Counting in to record, then the piano roll, with its grid in its own bar.
    view.handle(Key::typed(U'R'), 0);
    modal::test::runUntil(engine, clock, clock.time + std::chrono::milliseconds{10});
    view.wake(*view.deadline());
    save("recording");
    view.handle(Key::typed(U' '), 0);
    modal::test::runUntil(engine, clock, clock.time + std::chrono::milliseconds{10});
    view.wake(view.deadline().value_or(0));
    view.show(ViewKind::PianoRoll);
    save("piano");
    view.show(ViewKind::EventList);
    // Narrower and narrower, as what's least needed gives way, with a section name long enough
    // to be cut short.
    document.edit("Rename section", {},
                  [](modal::core::Song& song) { song.renameSection(0, "Introduction"); });
    for (const int width : {1900, 1500, 1350, 1200, 1100, 1000, 900, 800, 700, 600})
    {
        view.resize(width, window->pixelHeight(), window->cellSize());
        window->draw(view.frame(), *builtInTheme("dark"));
        CHECK(window->saveFrame(base + "-status-narrow-" + std::to_string(width) + ".bmp"));
    }
}
TEST_CASE("a sample of the Metronome page and the Ports and Tracks views", "[.sample]")
{
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace view{registry, document};
    PortTable table;
    table.detected(PortDirection::Output, std::vector<std::string>{"Gone Synth"});
    table.detected(PortDirection::Input, std::vector<std::string>{"Xkey 1", "loopMIDI Port 1"});
    table.detected(PortDirection::Output,
                   std::vector<std::string>{"loopMIDI Port 1", "Babyface Midi Port 1"});
    table.setEnabled(PortDirection::Input, "Xkey 1", true);
    table.setEnabled(PortDirection::Output, "Gone Synth", true);
    table.setEnabled(PortDirection::Output, "Babyface Midi Port 1", true);
    table.setDefault(PortDirection::Output, "Babyface Midi Port 1");
    view.setPortControl({.table = [&] { return &table; }, .change = {}, .look = {}});
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    // As large as a window that's been made big, and at the smallest a window can be.
    for (const auto& [name, width, height] : {std::tuple{"large", 1600, 900}, {"small", 1200, 600}})
    {
        auto window = offscreen(width, height);
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        const auto save = [&](const std::string& page)
        {
            window->draw(view.frame(), *builtInTheme("dark"));
            CHECK(window->saveFrame(base + "-" + page + "-" + name + ".bmp"));
        };
        type(U",ms");
        save("metronome");
        for (int i = 0; i < 5; ++i)
            view.handle(Key::of(NamedKey::Tab), 0); // the downbeat's Test
        save("metronome-test");
        view.handle(Key::of(NamedKey::Escape), 0);
        type(U",vm");
        save("ports");
        type(U"jj");
        save("ports-gone");
        type(U"gt");
        save("tracks");
    }
}

TEST_CASE("a sample of the file picker and its Places", "[.sample]")
{
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::test::TempDirectory folder{"modal-picker-sample"};
    std::filesystem::create_directories(folder / "Config");
    std::filesystem::create_directories(folder / "Ideas");
    for (const auto* name : {"Ballad.modal", "Groove.modal", "Morning phrase.modal", "Drums.mid"})
        REQUIRE(modal::core::writeSongFile(demoSong(), folder / name).empty());
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace view{registry, document};
    view.setFolders(folder / "Config", folder.path());
    for (const auto& theme : {"dark", "light"})
    {
        auto window = offscreen(1200, 600);
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        const auto save = [&](const std::string& name)
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + "-picker-" + name + "-" + theme + ".bmp"));
        };
        view.pickFile(Workspace::PickerKind::Song, std::nullopt, [](auto) {});
        view.handle(Key::of(NamedKey::Down), 0);
        save("files");
        view.handle(Key::of(NamedKey::Down, kAlt), 0);
        save("places");
        view.handle(Key::of(NamedKey::Escape), 0);
        view.handle(Key::of(NamedKey::Escape), 0);
    }
}

TEST_CASE("a sample of the recent songs", "[.sample]")
{
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace view{registry, document};
    const std::int64_t now = 1'763'662'000; // 20 November 2025, in the evening
    view.setClock([=] { return now; });
    modal::test::TempDirectory folder{"modal-recent-sample"};
    for (const auto* name :
         {"Songs/Groove.modal", "Songs/Ballad.modal", "Archive/Groove 2024.modal"})
    {
        std::filesystem::create_directories((folder / name).parent_path());
        REQUIRE(modal::core::writeSongFile(demoSong(), folder / name).empty());
    }
    Remembered remembered;
    const auto day = std::int64_t{24 * 60 * 60};
    const auto at = [&](const char* name) { return utf8Text(folder / name); };
    remembered.usedSong(at("Archive/Groove 2024.modal"), now - 400 * day, 20);
    remembered.usedSong(at("Desktop/Demo ideas.modal"), now - 5 * day, 20); // gone
    remembered.usedSong(at("Songs/Ballad.modal"), now - day, 20, "Slow one");
    remembered.usedSong(at("Songs/Groove.modal"), now - 600, 20, "Groove in D");
    view.setRemembered(remembered, {});
    for (const auto& theme : {"dark", "light"})
    {
        auto window = offscreen(1200, 600);
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        view.report(registry.runLine("song-recent"));
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-recent-" + theme + ".bmp"));
        view.handle(Key::of(NamedKey::Escape), 0);
    }
}

TEST_CASE("a sample of the backups", "[.sample]")
{
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::test::TempDirectory folder{"modal-backups-sample"};
    const auto song = folder.path() / "Songs" / "Groove.modal";
    std::filesystem::create_directories(song.parent_path());
    REQUIRE(modal::core::writeSongFile(demoSong(), song).empty());
    // Three saves: an hour ago, yesterday and last week, newest last.
    using namespace std::chrono;
    const auto now = std::filesystem::file_time_type::clock::now();
    for (const auto ago : {hours{24 * 6}, hours{26}, hours{1}})
    {
        std::filesystem::last_write_time(song, now - ago);
        REQUIRE(backUpSong(folder / "State", song, 5).empty());
    }
    modal::core::Document document{demoSong()};
    document.replace(demoSong(), song);
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace view{registry, document};
    view.setStateFolder(folder / "State");
    view.setClock([=] { return secondsSince1970(now); });
    for (const auto& theme : {"dark", "light"})
    {
        auto window = offscreen(1200, 600);
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        view.report(registry.runLine("song-backups"));
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-backups-" + theme + ".bmp"));
        view.handle(Key::of(NamedKey::Escape), 0);
    }
}

TEST_CASE("a sample of the open songs", "[.sample]")
{
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace view{registry, document};
    for (const auto& theme : {"dark", "light"})
    {
        auto window = offscreen(1200, 600);
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        view.chooseSong({{"Morning", "Dawn.modal", "/home/me/Music/Songs", true},
                         {"", "Groove.modal", "/home/me/Music/Songs", false},
                         {"Test arrangement", "demo.mid", "/home/me/Downloads", false, true},
                         {"Sketch", "Untitled 4", "Unsaved", true}},
                        0, [](std::size_t) {});
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-open-songs-" + theme + ".bmp"));
        view.handle(Key::of(NamedKey::Escape), 0);
    }
}

TEST_CASE("a sample of the track-import chooser", "[.sample]")
{
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::test::TempDirectory folder{"modal-import-sample"};
    const auto file = folder / "Groove.modal";
    REQUIRE(modal::core::writeSongFile(demoSong(), file).empty());
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace view{registry, document};
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    for (const auto& theme : {"dark", "light"})
    {
        auto window = offscreen(1200, 600);
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        const auto save = [&](const std::string& name)
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + "-import-" + name + "-" + theme + ".bmp"));
        };
        view.report(registry.runLine("track-import " + utf8Text(file)));
        save("open");
        type(U" jj jj ");
        save("ticked");
        view.handle(Key::of(NamedKey::Escape), 0);
    }
}

TEST_CASE("a sample of marks in each view", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    type(U"12jjmajjjmb"); // the event list: two rows
    view.run("view-arrangement", 0);
    type(U"gg3}mcj2}md"); // the arrangement: bars 4 and 6
    view.run("view-piano-roll", 0);
    view.handle(Key::of(NamedKey::Tab), 0); // onto a note
    type(U"meh");                           // a mark at the note's pitch
    view.run("view-events", 0);
    type(U"jjjjmfjjmg"); // two rows of this track's
    view.run("view-conductor", 0);
    type(U"jjjmi"); // one of the conductor's
    // A label at the second section's start, which its name shares.
    document.edit("Label", {}, [](modal::core::Song& song)
                  { song.setLabel(song.sectionStart(1), "fix the fill"); });
    view.run("view-events", 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-marks-events.bmp"));
    view.run("view-arrangement", 0);
    type(U"lmj"); // the bar after d's, close to it once zoomed out
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-marks-arrangement.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-marks-arrangement-light.bmp"));
    for (int zoom = 1; zoom <= 4; ++zoom)
    {
        view.run("zoom-out", 0);
        window->draw(view.frame(), *builtInTheme("dark"));
        CHECK(window->saveFrame(base + "-marks-arrangement-out" + std::to_string(zoom) + ".bmp"));
    }
    view.run("view-piano-roll", 0);
    type(U"llmk"); // a note's, two steps on
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-marks-piano.bmp"));
}

TEST_CASE("a sample of the key strip", "[.sample]")
{
    auto window = offscreen(1400, 460);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    document.edit("Keys", {},
                  [](modal::core::Song& song)
                  {
                      const auto key = [](std::string_view text)
                      { return modal::core::parseKey(text, modal::core::builtInScales()); };
                      song.setKey(0, key("D minor"));
                      song.setKey(song.meter().barStart(7), key("A harmonic-minor"));
                      song.setKey(song.sectionStart(1), song.sectionStart(3), key("F major"));
                  });
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    for (const auto* name : {"view-arrangement", "view-piano-roll", "view-conductor"})
    {
        view.run(name, 0);
        for (const auto* theme : {"darker", "light"})
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + "-keys-" + name + "-" + theme + ".bmp"));
        }
    }
}

TEST_CASE("a sample of the chord-name lane", "[.sample]")
{
    // MODAL_CHORDS_FILE names a MIDI file, MODAL_CHORDS_TRACK part of a track's name and
    // MODAL_CHORDS_BAR the bar to start at.
    auto window = offscreen(1400, 560);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    const char* file = std::getenv("MODAL_CHORDS_FILE");
    REQUIRE(file != nullptr);
    const char* named = std::getenv("MODAL_CHORDS_TRACK");
    const char* at = std::getenv("MODAL_CHORDS_BAR");
    auto imported = modal::core::importSmfFile(file);
    REQUIRE(imported.song);
    modal::core::Document document{std::move(*imported.song)};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.setChordNames(true);
    view.run("view-arrangement", 0);
    for (const auto& track : document.song().tracks())
    {
        if (named == nullptr || track->name.find(named) != std::string::npos)
            break;
        view.handle(Key::typed(U'j'), 0);
    }
    for (int bar = 1; at != nullptr && bar < std::atoi(at); ++bar)
        view.handle(Key::typed(U'l'), 0);
    for (const auto* name : {"view-arrangement", "view-piano-roll"})
    {
        view.run(name, 0);
        for (const auto* theme : {"darker", "light"})
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + "-chords-" + name + "-" + theme + ".bmp"));
        }
    }
}

TEST_CASE("a sample of piano-roll panes", "[.sample]")
{
    // MODAL_PANES_FILE names a MIDI file, MODAL_PANES_TRACKS its tracks' numbers from the top,
    // as 3,2, MODAL_PANES_BAR the bar, MODAL_PANES_FOCUS the pane with the focus, and
    // MODAL_PANES_KEYS keys (^ for Ctrl-w) typed in the top pane, whose selection waits if it
    // hasn't it.
    const auto env = [](const char* name, const char* otherwise)
    {
        const char* value = std::getenv(name);
        return std::string{value != nullptr ? value : otherwise};
    };
    auto window = offscreen(1500, std::stoi(env("MODAL_SAMPLE_HEIGHT", "1000")));
    std::string base = env("MODAL_SAMPLE_BMP", "sample.bmp");
    base = base.substr(0, base.rfind('.'));
    std::optional<modal::core::Song> song = demoSong();
    if (const auto file = env("MODAL_PANES_FILE", ""); !file.empty())
        song = std::move(modal::core::importSmfFile(file).song);
    REQUIRE(song);
    modal::core::Document document{std::move(*song)};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.run("view-piano-roll", 0);
    const auto tick = document.song().meter().barStart(std::stoi(env("MODAL_PANES_BAR", "1")));
    std::istringstream numbers{env("MODAL_PANES_TRACKS", "1,2")};
    bool first = true;
    for (std::string number; std::getline(numbers, number, ',');)
    {
        auto& panes = view.pianoRolls();
        auto& pane = first ? panes.focused() : panes.split();
        const auto track = static_cast<std::size_t>(std::stoi(number) - 1);
        pane.open({.track = document.song().tracks()[track]->id(), .tick = tick, .pitch = {}});
        first = false;
    }
    // Each centred on the notes about the bar, once they're all their size.
    view.setChordNames(!env("MODAL_PANES_CHORDS", "").empty());
    for (std::size_t i = view.pianoRolls().all().size(); i-- > 0;)
    {
        view.pianoRolls().focus(i);
        auto& pane = view.pianoRolls().focused();
        std::vector<int> pitches;
        for (const auto& event : pane.targetEvents()->startingIn(pane.pageFrom(), pane.pageTo()))
            if (const auto* note = std::get_if<modal::core::Note>(&event.data))
                pitches.push_back(note->pitch);
        std::ranges::sort(pitches);
        if (!pitches.empty())
            pane.setCursor({.track = pane.cursor().track,
                            .tick = tick,
                            .pitch = static_cast<std::uint8_t>(pitches[pitches.size() / 2])});
        view.run("scroll-centre", 0);
    }
    for (const char key : env("MODAL_PANES_KEYS", ""))
        view.handle(key == '^' ? Key::typed(U'w', modal::ui::kCtrl)
                               : Key::typed(static_cast<char32_t>(key)),
                    0);
    auto& panes = view.pianoRolls();
    if (const auto focus = std::stoul(env("MODAL_PANES_FOCUS", "0")); focus > 0)
    {
        panes.focus(focus);
        view.handle(Key::of(NamedKey::Escape), 0);
    }
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-panes-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of ghost notes", "[.sample]")
{
    // MODAL_CHORDS_FILE names a MIDI file, MODAL_CHORDS_TRACK part of a track's name,
    // MODAL_GHOSTS its ghosts' numbers in the song, as 2,5, and MODAL_CHORDS_BAR the bar.
    // MODAL_SAMPLE_HEIGHT makes the window shorter, to leave notes above and below the view.
    const char* height = std::getenv("MODAL_SAMPLE_HEIGHT");
    auto window = offscreen(1400, height != nullptr ? std::atoi(height) : 1000);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    const char* file = std::getenv("MODAL_CHORDS_FILE");
    const char* ghosts = std::getenv("MODAL_GHOSTS");
    REQUIRE(file != nullptr);
    REQUIRE(ghosts != nullptr);
    const char* named = std::getenv("MODAL_CHORDS_TRACK");
    const char* at = std::getenv("MODAL_CHORDS_BAR");
    auto imported = modal::core::importSmfFile(file);
    REQUIRE(imported.song);
    auto& song = *imported.song;
    std::vector<modal::core::TrackId> behind;
    std::istringstream numbers{ghosts};
    for (std::string number; std::getline(numbers, number, ',');)
        behind.push_back(song.tracks()[static_cast<std::size_t>(std::stoi(number) - 1)]->id());
    std::size_t down = 0;
    while (named != nullptr && down + 1 < song.tracks().size() &&
           song.tracks()[down]->name.find(named) == std::string::npos)
        ++down;
    // Or its number, where a file's tracks have no names.
    if (named != nullptr && std::atoi(named) > 0)
        down = static_cast<std::size_t>(std::atoi(named) - 1);
    // The ghosts on channel 10 as opening the file makes them, with the General MIDI names.
    for (const auto id : behind)
        if (song.track(id)->channel == 10)
            song.updateTrack(id,
                             [](modal::core::Track& track)
                             {
                                 track.drumMap = modal::core::generalMidiDrumMap();
                                 track.percussion = true;
                             });
    song.updateTrack(song.tracks()[down]->id(),
                     [&](modal::core::Track& track) { track.ghosts = behind; });
    // MODAL_MUTE_EVERY mutes every so many of the track's own notes, to compare.
    if (const char* every = std::getenv("MODAL_MUTE_EVERY"))
        song.updateEvents(song.tracks()[down]->id(),
                          [&](modal::core::EventList& events)
                          {
                              int count = 0;
                              for (std::size_t i = 0; i < events.size(); ++i)
                                  if (std::holds_alternative<modal::core::Note>(events[i].data))
                                      events.setMuted(i, ++count % std::atoi(every) == 0);
                          });
    modal::core::Document document{std::move(song)};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.run("view-arrangement", 0);
    for (std::size_t i = 0; i < down; ++i)
        view.handle(Key::typed(U'j'), 0);
    for (int bar = 1; at != nullptr && bar < std::atoi(at); ++bar)
        view.handle(Key::typed(U'l'), 0);
    view.run("view-piano-roll", 0);
    // MODAL_GHOST_LIST opens the list they're chosen from.
    if (std::getenv("MODAL_GHOST_LIST") != nullptr)
        view.report(registry.runLine("ghosts-choose"));
    // MODAL_GHOST_KEYS types keys, a tab as Tab, as "!!f\t<60\t" for Filter's panel.
    if (const char* keys = std::getenv("MODAL_GHOST_KEYS"))
        for (const char key : std::string_view{keys})
            view.handle(
                key == '\t' ? Key::of(NamedKey::Tab) : Key::typed(static_cast<char32_t>(key)), 0);
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-ghosts-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of finding chords", "[.sample][.manual-images]")
{
    // Played unevenly, as by hand: two-handed chords under a melody (C, Am7, Dm7, G7, the last
    // pushed), then chords broken under the pedal, lifted a little late (C, F/A, G). As played,
    // then the panel finding them with the top line kept and taken in.
    const char* manual = std::getenv("MODAL_MANUAL_IMAGES");
    auto window = manual != nullptr ? offscreen(1200, 1080) : offscreen(1500, 900);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.')) + "-find-";
    if (manual != nullptr)
    {
        std::filesystem::create_directories(utf8Path(manual));
        base = utf8Text(utf8Path(manual) / "chords-");
    }
    modal::core::Song song;
    const auto id = song.addTrack("Keys");
    const auto s = song.ppqn().quarter() / 4;
    unsigned seed = 7;
    const auto uneven = [&](modal::core::Tick most)
    {
        seed = seed * 1103515245U + 12345U;
        return static_cast<modal::core::Tick>(seed / 65536U % 1000U) * 2 * most / 1000 - most;
    };
    song.updateEvents(
        id,
        [&](modal::core::EventList& events)
        {
            const auto play = [&](std::initializer_list<int> pitches, int at, int length)
            {
                for (const int pitch : pitches)
                    events.insert({std::max<modal::core::Tick>(at * s + uneven(s / 6), 0),
                                   modal::core::Note{static_cast<std::uint8_t>(pitch),
                                                     static_cast<std::uint8_t>(80 + uneven(12)),
                                                     length * s - s / 4 + uneven(s / 4)}});
            };
            play({48, 55, 64}, 0, 16);
            play({45, 55, 60, 64}, 16, 16);
            play({50, 57, 60, 65}, 32, 14);
            play({43, 53, 59, 62}, 46, 18);
            for (const auto& [pitch, at, length] :
                 std::initializer_list<std::array<int, 3>>{{72, 0, 6},
                                                           {74, 6, 2},
                                                           {76, 8, 8},
                                                           {74, 16, 4},
                                                           {72, 20, 4},
                                                           {69, 24, 8},
                                                           {69, 32, 4},
                                                           {71, 36, 2},
                                                           {72, 38, 6},
                                                           {71, 46, 18}})
                play({pitch}, at, length);
            const auto broken = [&](std::initializer_list<int> pitches, int bar)
            {
                int at = bar * 16;
                for (const int pitch : pitches)
                {
                    play({pitch}, at, 2);
                    at += 2;
                }
                events.insert({bar * 16 * s + s, modal::core::ControlChange{64, 127}});
                events.insert({(bar + 1) * 16 * s + s / 2, modal::core::ControlChange{64, 0}});
            };
            broken({48, 55, 60, 64, 67, 64, 60, 55}, 4);
            broken({45, 53, 60, 65, 69, 65, 60, 53}, 5);
            broken({43, 50, 59, 62, 67, 62, 59, 50}, 6);
        });
    modal::core::Document document{song};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    const auto save = [&](const std::string& name)
    {
        window->draw(view.frame(), *builtInTheme(manual != nullptr ? kDefaultTheme : "darker"));
        CHECK(window->saveFrame(base + name + ".bmp"));
    };
    type(U"gr");
    const auto showAll = [&]
    {
        // The melody's highest note and the chords' lowest both in view.
        for (const std::u32string_view pitch : {U"gpE5", U"gpG2"})
        {
            type(pitch);
            view.handle(Key::of(NamedKey::Enter), 0);
        }
    };
    if (manual != nullptr)
        showAll();
    save("played");
    type(U"v7ib,hf");
    if (manual != nullptr)
    {
        view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        type(U"gg");
        showAll();
        save("found");
        return;
    }
    save("under");
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Up), 0);
    save("all");
    // Each chord found, as the event list has them.
    view.handle(Key::of(NamedKey::Tab, kShift), 0);
    view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    view.show(ViewKind::EventList);
    type(U"gg");
    save("list");
}

TEST_CASE("a sample of chord objects", "[.sample]")
{
    // A new track holding chord objects in the intro's first bars: C, Am7 led nearest it,
    // Fmaj7/A inverted and spread as drop-2, a muted G7, and a short Bm7b5 whose symbol is cut
    // short; the cursor on the Am7. And the Pad's notes beside one, where they overlap.
    auto window = offscreen(1000, 900);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    document.edit("Chord objects", {},
                  [](modal::core::Song& song)
                  {
                      using modal::core::ChordObject;
                      const auto bar = [&](int n) { return song.meter().barStart(n); };
                      const auto chord = [&](std::string_view name, modal::core::Tick start,
                                             modal::core::Tick length)
                      {
                          ChordObject object;
                          object.start = start;
                          object.length = length;
                          object.chord = *modal::core::parseChord(name);
                          return object;
                      };
                      const auto id = song.addTrack("Chords");
                      song.addChordObject(id, chord("C", bar(1), bar(2) - bar(1)));
                      auto am = chord("Am7", bar(2), bar(3) - bar(2));
                      am.nearest = true;
                      song.addChordObject(id, am);
                      auto f = chord("Fmaj7/A", bar(3), (bar(4) - bar(3)) / 2);
                      f.inversion = 1;
                      f.shape = ChordObject::Shape::Drop2;
                      f.velocity = 70;
                      song.addChordObject(id, f);
                      auto g = chord("G7", f.end(), bar(4) - f.end());
                      g.muted = true;
                      song.addChordObject(id, g);
                      song.addChordObject(id, chord("Bm7b5", bar(4), song.ppqn().quarter() / 2));
                      const auto pad = song.tracks()[5]->id();
                      song.addChordObject(pad, chord("Em9", bar(1), bar(3) - bar(1)));
                  });
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    type(U"gr");
    for (std::size_t i = 1; i < document.song().tracks().size(); ++i)
    {
        view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    }
    type(U"]bkkkkkkkkk");
    for (const auto* theme : {"dark", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-chords-" + theme + ".bmp"));
    }
    // Its panel, on Leading: the field being edited lit as the cursor, its list closed; then
    // Shape's list open.
    type(U"e");
    for (int i = 0; i < 6; ++i)
    {
        view.handle(Key::of(NamedKey::Tab), 0);
    }
    window->draw(view.frame(), *builtInTheme("darker"));
    CHECK(window->saveFrame(base + "-chords-panel.bmp"));
    view.handle(Key::of(NamedKey::Tab, kShift), 0);
    view.handle(Key::of(NamedKey::Enter), 0);
    window->draw(view.frame(), *builtInTheme("darker"));
    CHECK(window->saveFrame(base + "-chords-panel-list.bmp"));
    view.handle(Key::of(NamedKey::Escape), 0);
    view.handle(Key::of(NamedKey::Escape), 0);
    // A Visual selection across the end of the Am7 and into the Fmaj7/A, then by rows.
    type(U"llllllvllllllll");
    for (const auto* theme : {"dark", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-chords-visual-" + theme + ".bmp"));
    }
    view.handle(Key::of(NamedKey::Escape), 0);
    type(U"llllllVllllllllkkkk");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-chords-rows.bmp"));
    view.handle(Key::of(NamedKey::Escape), 0);
    // The Chords track's event list, the cursor on the Am7's row.
    view.show(ViewKind::EventList);
    for (const auto* theme : {"dark", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-chords-list-" + theme + ".bmp"));
    }
    view.show(ViewKind::PianoRoll);
    // The Pad, its notes and an Em9 over them.
    for (std::size_t i = 6; i < document.song().tracks().size(); ++i)
    {
        view.handle(Key::of(NamedKey::PageUp, kCtrl), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-chords-pad.bmp")); // The Pad with scalerows on: A minor, then
                                                        // C lydian-dominant from bar 3.
    document.edit("Keys", {},
                  [](modal::core::Song& song)
                  {
                      const auto& scales = modal::core::builtInScales();
                      song.setKey(0, modal::core::parseKey("A minor", scales));
                      song.setKey(song.meter().barStart(3),
                                  modal::core::parseKey("C lydian-dominant", scales));
                  });
    view.setScaleRows(true);
    view.refresh();
    for (const auto* theme : {"dark", "light", "darker"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-scale-rows-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of an armed punch range", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    view.run("view-arrangement", 0);
    type(U"]s,PP"); // the second section
    REQUIRE(view.punchSpan());
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-punch-arrangement.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-punch-arrangement-light.bmp"));
    type(U"gg3}v2},PP"); // three bars, within the section
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-punch-arrangement-bars.bmp"));
    view.run("view-piano-roll", 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-punch-piano.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-punch-piano-light.bmp"));
}

TEST_CASE("a sample of search matches", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    // Other notes on the piano among its Cs, which don't match.
    document.edit("Notes", {},
                  [](modal::core::Song& song)
                  {
                      const auto q = song.ppqn().quarter();
                      song.updateEvents(
                          song.tracks()[2]->id(),
                          [&](modal::core::EventList& events)
                          {
                              for (int i = 0; i < 12; ++i)
                              {
                                  const auto pitch = static_cast<std::uint8_t>(55 + (i * 5) % 12);
                                  events.insert(
                                      {4 * q + i * q, modal::core::Note{pitch, 90, q / 2}});
                              }
                          });
                  });
    view.run("view-arrangement", 0);
    view.handle(Key::typed(U'j'), 0); // the piano
    view.handle(Key::typed(U'j'), 0);
    view.run("view-piano-roll", 0);
    for (const char32_t key : std::u32string_view{U"/c4"})
    {
        view.handle(Key::typed(key), 0);
    }
    view.handle(Key::of(NamedKey::Enter), 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-search-piano.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-search-piano-light.bmp"));
    view.run("view-events", 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-search-events.bmp"));
}

TEST_CASE("a sample of the quantise settings panel", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::PianoRoll);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0); // Bass
    for (const char32_t key : std::u32string_view{U"]sv12l,xq"})
        view.handle(Key::typed(key), 0);
    REQUIRE(view.mode() == Mode::CommandLine);
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    for (const char32_t digit : std::u32string_view{U"60"})
        view.handle(Key::typed(digit), 0);
    window->draw(view.frame(), *builtInTheme("darker"));
    CHECK(window->saveFrame(base + "-quantise.bmp"));

    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Enter), 0);
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-quantise-move.bmp"));
}

TEST_CASE("a sample of the voicing settings panel", "[.sample]")
{
    // Over the piano roll's Piano in darker and light, the first bar's chords inverted once and
    // spread.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::PianoRoll);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0); // Piano
    for (const char32_t key : std::u32string_view{U"4!!Cs"})
        view.handle(Key::typed(key), 0);
    INFO(view.message());
    REQUIRE(view.mode() == Mode::CommandLine);
    view.handle(Key::of(NamedKey::Up), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Up), 0);
    view.handle(Key::of(NamedKey::Up), 0);
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-voicing-panel-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of a question's list", "[.sample]")
{
    // zF's list open under its question over the piano roll, in darker and light.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::PianoRoll);
    for (const char32_t key : std::u32string_view{U"zFj"})
        view.handle(Key::typed(key), 0);
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-question-list-" + theme + ".bmp"));
    }

    // A key question's suggestions, shown from its opening, then narrowed to the scales.
    view.handle(Key::of(NamedKey::Escape), 0);
    for (const char32_t key : std::u32string_view{U",xTib"})
        view.handle(Key::typed(key), 0);
    window->draw(view.frame(), *builtInTheme("darker"));
    CHECK(window->saveFrame(base + "-question-suggestions.bmp"));
    for (const char32_t key : std::u32string_view{U"D m"})
        view.handle(Key::typed(key), 0);
    window->draw(view.frame(), *builtInTheme("darker"));
    CHECK(window->saveFrame(base + "-question-suggestions-narrowed.bmp"));
}

TEST_CASE("a sample of the default note settings panel", "[.sample]")
{
    // Over the piano roll in darker, the length set to 1/8 and Velocity's dynamics open.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::PianoRoll);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0); // Bass
    for (const char32_t key : std::u32string_view{U",ns1/8"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Enter), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Down, kAlt), 0);
    window->draw(view.frame(), *builtInTheme("darker"));
    CHECK(window->saveFrame(base + "-default-note.bmp"));
}

TEST_CASE("a sample of the tempo ramp settings panel", "[.sample]")
{
    // A ritardando over two bars of the demo song's arrangement, its curve's amount being set,
    // the tempo strip showing it.
    auto window = offscreen(1200, 640);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::Arrangement);
    for (const char32_t key : std::u32string_view{U"zizillvl,ar70"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Enter), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Down), 0); // Curve
    view.handle(Key::of(NamedKey::Tab), 0);
    for (int i = 0; i < 8; ++i)
        view.handle(Key::of(NamedKey::Up), 0);
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-tempo-ramp-panel-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of the tempo scale settings panel", "[.sample]")
{
    // Three bars of the demo song's arrangement slowed, a ritardando over the first two still a
    // ramp, the tempo strip showing it large.
    auto window = offscreen(1200, 640);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::Arrangement);
    for (const char32_t key : std::u32string_view{U",alzizillvl,ar70"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    for (const char32_t key : std::u32string_view{U"hvll,as80%"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Enter), 0);
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-tempo-scale-panel-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of the tempo thinning settings panel", "[.sample]")
{
    // A ritardando over two bars of the demo song's arrangement, baked and then thinned, the
    // tempo strip showing it large.
    auto window = offscreen(1200, 640);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::Arrangement);
    for (const char32_t key : std::u32string_view{U",alzizillvl,ar70"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    for (const char32_t key : std::u32string_view{U"h,aRvl,at2"})
        view.handle(Key::typed(key), 0);
    view.handle(Key::of(NamedKey::Enter), 0);
    for (const auto* theme : {"darker", "light"})
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + "-tempo-thin-panel-" + theme + ".bmp"));
    }
}

TEST_CASE("a sample of the metronome settings panel", "[.sample]")
{
    // Over the arrangement, wide in darker with the downbeat's velocity being edited, the
    // Port list open in light, and narrow on Before recording.
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    for (const auto& [name, width] : {std::pair{"wide", 1400}, {"narrow", 900}})
    {
        auto window = offscreen(width, 700);
        modal::core::Document document{demoSong()};
        CommandRegistry registry;
        Workspace view{registry, document};
        view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
        const auto press = [&](NamedKey key, int times = 1)
        {
            for (int i = 0; i < times; ++i)
                view.handle(Key::of(key), 0);
        };
        for (const char32_t key : std::u32string_view{U",ms"})
            view.handle(Key::typed(key), 0);
        REQUIRE(view.mode() == Mode::CommandLine);
        if (std::string_view{name} == "wide")
        {
            press(NamedKey::Tab, 4);
            for (const char32_t digit : std::u32string_view{U"96"})
                view.handle(Key::typed(digit), 0);
            window->draw(view.frame(), *builtInTheme("darker"));
            CHECK(window->saveFrame(base + "-metronome-settings.bmp"));
            press(NamedKey::Escape); // what was typed put back
            for (int i = 0; i < 3; ++i)
                view.handle(Key::of(NamedKey::Tab, kShift), 0); // back to Port
            press(NamedKey::Enter);
            window->draw(view.frame(), *builtInTheme("light"));
            CHECK(window->saveFrame(base + "-metronome-settings-port.bmp"));
        }
        else
        {
            press(NamedKey::Tab, 17);
            window->draw(view.frame(), *builtInTheme("darker"));
            CHECK(window->saveFrame(base + "-metronome-settings-narrow.bmp"));
        }
    }
}

TEST_CASE("a sample of the velocity lane", "[.sample]")
{
    // The piano roll's velocity lane with the cursor in it, chords fanned out, then a Ctrl-v
    // box taking the louder notes.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    // Chords on the piano: its notes from bar 2 with a third and fifth above, softer, and the
    // fifth a little late, as played.
    document.edit(
        "Chords", {},
        [](modal::core::Song& song)
        {
            const auto id = song.tracks()[2]->id();
            std::vector<modal::core::Event> added;
            for (const auto& event : song.events(id).all())
            {
                if (const auto* note = std::get_if<modal::core::Note>(&event.data))
                {
                    added.push_back(
                        {event.tick, modal::core::Note{static_cast<std::uint8_t>(note->pitch + 4),
                                                       70, note->duration}});
                    added.push_back({event.tick + 5,
                                     modal::core::Note{static_cast<std::uint8_t>(note->pitch + 7),
                                                       85, note->duration}});
                }
            }
            song.updateEvents(id,
                              [&](modal::core::EventList& events)
                              {
                                  for (const auto& event : added)
                                      events.insert(event);
                              });
        });
    type(U"gr");
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0); // the piano
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U"gl");
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-lane.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-lane-light.bmp"));
    view.handle(Key::typed(U'v', kCtrl), 0);
    type(U"4lJ");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-lane-box.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-lane-box-light.bmp"));
}

TEST_CASE("a sample of controller lanes", "[.sample]")
{
    // The piano's lane showing a mod-wheel swell, then pitch bend, in the cursor's lane.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    document.edit(
        "Controllers", {},
        [](modal::core::Song& song)
        {
            const auto id = song.tracks()[2]->id();
            const auto q = song.ppqn().quarter();
            song.updateEvents(
                id,
                [&](modal::core::EventList& events)
                {
                    for (int i = 0; i < 32; ++i)
                    {
                        const auto value =
                            static_cast<std::uint8_t>(i < 16 ? i * 8 : (32 - i) * 8 - 1);
                        events.insert({4 * q + i * q / 4, modal::core::ControlChange{1, value}});
                    }
                    for (int i = 0; i < 8; ++i)
                    {
                        events.insert({8 * q + i * q / 2,
                                       modal::core::PitchBend{
                                           static_cast<std::int16_t>((i % 4 - 2) * 2000)}});
                    }
                });
        });
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    type(U"gr");
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U":lane cc1");
    view.handle(Key::of(NamedKey::Enter), 0);
    type(U"gl]b");
    for (int i = 0; i < 6; ++i)
    {
        view.handle(Key::of(NamedKey::Tab), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-cc.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-cc-light.bmp"));
    // A nudge or two on, between events.
    type(U"LLL");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-between.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-between-light.bmp"));
    // Half the view, for precise work.
    type(U",ch,ch");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-cc-half.bmp"));
    type(U",ch");
    type(U"]c");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-bend.bmp"));
    type(U",cc");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-choose.bmp"));
}

TEST_CASE("a sample of the tempo lane", "[.sample]")
{
    // The song's tempo in the piano's lane: a slowing, a quicker section and a decimal tempo.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    document.edit("Tempo", {},
                  [](modal::core::Song& song)
                  {
                      const auto q = song.ppqn().quarter();
                      song.updateTempo(
                          [&](modal::core::TempoMap& tempo)
                          {
                              tempo.set(4 * q, modal::core::Tempo::fromBpm(110));
                              tempo.set(6 * q, modal::core::Tempo::fromBpm(96.5));
                              tempo.set(8 * q, modal::core::Tempo::fromBpm(140));
                              tempo.set(12 * q, modal::core::Tempo::fromBpm(140));
                          });
                  });
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    type(U"gr");
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U":lane tempo");
    view.handle(Key::of(NamedKey::Enter), 0);
    type(U"gl");
    for (int i = 0; i < 2; ++i)
    {
        view.handle(Key::of(NamedKey::Tab), 0);
    }
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-tempo.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-tempo-light.bmp"));
    // A ritardando over bar 4, open in the inspector.
    type(U"12l,cr");
    for (const char32_t key : std::u32string_view{U"70"})
    {
        view.handle(Key::typed(key), 0);
    }
    view.handle(Key::of(NamedKey::Enter), 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-tempo-ramp.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-tempo-ramp-light.bmp"));
    // The ramp kept and muted, and the slowing to 96.5 muted: grey, the line as it plays.
    view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    type(U"Mgg");
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Tab), 0);
    type(U"M");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-tempo-muted.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-tempo-muted-light.bmp"));
}

TEST_CASE("a sample of the tempo strip", "[.sample]")
{
    // The demo song's intro with a ritardando, a tempo, a baked accelerando with a mark in it,
    // a slowing at its end, and a slight change in the verse.
    auto window = offscreen(1200, 640);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    document.edit(
        "Tempo", {},
        [](modal::core::Song& song)
        {
            using modal::core::Tempo;
            const auto q = song.ppqn().quarter();
            const auto bar = 4 * q;
            song.updateTempo(
                [&](modal::core::TempoMap& tempo)
                {
                    tempo.set(2 * bar, Tempo::fromBpm(120));
                    tempo.set(6 * bar, Tempo::fromBpm(110));
                    tempo.set(39 * q, Tempo::fromBpm(122));
                });
            const auto ramp =
                [&](modal::core::Tick start, modal::core::Tick length, double from, double to)
            {
                modal::core::TempoRamp r;
                r.start = start;
                r.length = length;
                r.from = Tempo::fromBpm(from);
                r.to = Tempo::fromBpm(to);
                return r;
            };
            CHECK(song.addTempoRamp(ramp(bar, 3 * q, 120, 90)).done());
            CHECK(song.addTempoRamp(ramp(3 * bar, 2 * bar - q, 120, 150)).done());
            CHECK(song.convertTempoRamp(1));
            CHECK(song.addTempoRamp(ramp(7 * bar + 2 * q, q * 3 / 2, 110, 80)).done());
            song.setMark({'b', 4 * bar + 2 * q, std::nullopt, modal::core::Mark::kNoPitch});
        });
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    const auto save = [&](const std::string& name)
    {
        window->draw(view.frame(), *builtInTheme("darker"));
        CHECK(window->saveFrame(base + "-tempo-strip-" + name + ".bmp"));
        window->draw(view.frame(), *builtInTheme("light"));
        CHECK(window->saveFrame(base + "-tempo-strip-" + name + "-light.bmp"));
    };
    type(U"ga");
    save("arrange");
    type(U"zizi");
    save("arrange-zoomed");
    type(U"gggr");
    save("roll");
    // Large, with the tempos above the line where there's room.
    registry.runLine("tempo-strip large");
    save("roll-large");
    type(U"ga");
    registry.runLine("tempo-strip large");
    save("arrange-zoomed-large");
}

TEST_CASE("a sample of controller ramps", "[.sample]")
{
    // A swell of the expression controller across bar 2, curved, its draft open in the
    // inspector; then kept, with a fade made from a selection in bar 3, in a taller lane.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    document.edit("Expression", {},
                  [](modal::core::Song& song)
                  {
                      const auto id = song.tracks()[2]->id();
                      const auto q = song.ppqn().quarter();
                      song.updateEvents(id,
                                        [&](modal::core::EventList& events)
                                        {
                                            for (int i = 0; i < 12; ++i)
                                            {
                                                events.insert(
                                                    {i * q, modal::core::ControlChange{
                                                                11, static_cast<std::uint8_t>(
                                                                        90 + (i % 3) * 5)}});
                                            }
                                        });
                  });
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(key == U'\t'   ? Key::of(NamedKey::Tab)
                        : key == U'\n' ? Key::of(NamedKey::Enter)
                                       : Key::typed(key),
                        0);
        }
    };
    type(U"gr");
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U":lane cc11\ngl]b");
    type(U",cr95\t20\t");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-ramp-shape.bmp"));
    type(U"c\t40\t");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-ramp-draft.bmp"));
    view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-ramp-kept.bmp"));
    type(U"]bvll");
    view.handle(Key::of(NamedKey::Right, kNoModifiers), 0);
    type(U",cr\t0\n");
    view.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    type(U",ch,ch");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-ramps.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-ramps-light.bmp"));
}

TEST_CASE("a sample of the sustain lane", "[.sample]")
{
    // The piano's sustain as regions: plain pedalling in bar 2, half-pedalling within a region
    // in bar 3, and a continuous pedal's stream of values in bar 4.
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));
    modal::core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    document.edit("Pedalling", {},
                  [](modal::core::Song& song)
                  {
                      const auto id = song.tracks()[2]->id();
                      const auto q = song.ppqn().quarter();
                      const auto bar = [&](int n) { return 4 * q * (n - 1); };
                      song.updateEvents(
                          id,
                          [&](modal::core::EventList& events)
                          {
                              // Clear what the demo has.
                              std::vector<std::size_t> pedals;
                              for (std::size_t i = 0; i < events.size(); ++i)
                                  if (const auto* c =
                                          std::get_if<modal::core::ControlChange>(&events[i].data);
                                      c && c->controller == 64)
                                      pedals.push_back(i);
                              for (auto it = pedals.rbegin(); it != pedals.rend(); ++it)
                                  events.erase(*it);
                              const auto pedal = [&](modal::core::Tick t, int v)
                              {
                                  events.insert({t, modal::core::ControlChange{
                                                        64, static_cast<std::uint8_t>(v)}});
                              };
                              // Bar 2: down on each beat's change, as a pianist pedals.
                              for (int beat = 0; beat < 4; ++beat)
                              {
                                  pedal(bar(2) + beat * q + q / 8, 127);
                                  pedal(bar(2) + (beat + 1) * q - q / 16, 0);
                              }
                              // Bar 3: down, eased to half, back down, then up.
                              pedal(bar(3) + q / 8, 127);
                              pedal(bar(3) + q, 90);
                              pedal(bar(3) + 2 * q, 72);
                              pedal(bar(3) + 3 * q, 127);
                              pedal(bar(4) - q / 16, 0);
                              // Bar 4: a continuous pedal, a stream rising and falling.
                              for (int i = 0; i <= 32; ++i)
                              {
                                  const int v = i <= 16 ? i * 8 : (32 - i) * 8;
                                  pedal(bar(4) + i * q / 8, std::min(v, 127));
                              }
                          });
                  });
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            view.handle(Key::typed(key), 0);
        }
    };
    type(U"gr");
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U":lane cc64");
    view.handle(Key::of(NamedKey::Enter), 0);
    type(U"gl");
    // The regions, with tails after the notes they hold.
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-sustain.bmp"));
    window->draw(view.frame(), *builtInTheme("light"));
    CHECK(window->saveFrame(base + "-sustain-light.bmp"));
    // A quarter of the view.
    type(U",ch");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-sustain-quarter.bmp"));
    type(U",ch,ch");
    // The tint too, and the values.
    view.setSustainShown(true, true);
    type(U",cv");
    window->draw(view.frame(), *builtInTheme("dark"));
    CHECK(window->saveFrame(base + "-sustain-values.bmp"));
}

TEST_CASE("a sample of drum names and saved-map comparison", "[.sample][.manual-images]")
{
    using namespace modal;
    const char* manual = std::getenv("MODAL_MANUAL_IMAGES");
    const char* sample = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = sample != nullptr ? sample : "sample.bmp";
    base = base.substr(0, base.rfind('.')) + "-drum-map";
    if (manual != nullptr)
    {
        std::filesystem::create_directories(utf8Path(manual));
        base = utf8Text(utf8Path(manual) / "drum-map");
    }
    const test::TempDirectory temporary{"modal-drum-map-samples"};
    const auto folder = temporary.path() / "drum-maps";
    std::filesystem::create_directories(folder);
    core::DrumMap map;
    map.name = "Studio kit";
    map.notes[36] = "Kick";
    map.notes[38] = "Snare";
    map.notes[42] = "Closed hi-hat";
    map.notes[46] = "Open hi-hat";
    auto saved = map;
    saved.notes[36] = "Acoustic kick";
    saved.notes[38] = "Snare centre";
    REQUIRE(core::writeDrumMapFile(saved, folder / "Studio kit.drum-map").empty());
    core::Song song;
    const auto id = song.addTrack("Drums");
    song.updateTrack(id,
                     [&](core::Track& track)
                     {
                         track.drumMap = map;
                         track.channel = 10;
                     });
    song.updateEvents(
        id,
        [&](core::EventList& events)
        {
            const auto q = song.ppqn().quarter();
            for (int bar = 0; bar < 2; ++bar)
            {
                const auto start = bar * 4 * q;
                for (int i = 0; i < 8; ++i)
                    events.insert(
                        {start + i * q / 2,
                         core::Note{static_cast<std::uint8_t>(i == 7 ? 46 : 42), 70, q / 4}});
                events.insert({start, core::Note{36, 100, q / 4}});
                events.insert({start + 2 * q, core::Note{36, 90, q / 4}});
                events.insert({start + q, core::Note{38, 100, q / 4}});
                events.insert({start + 3 * q, core::Note{38, 100, q / 4}});
            }
        });
    song.fitToContent();
    core::Document document{song};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setFolders(temporary.path(), temporary.path());
    view.takeDrumMapNotice();
    auto window = offscreen(1200, 760);
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    view.show(ViewKind::Arrangement);
    const auto type = [&](std::u32string_view keys)
    {
        for (const auto c : keys)
            view.handle(c == U'\n' ? Key::of(NamedKey::Enter) : Key::typed(c), 0);
    };
    const auto save = [&](const std::string& suffix, std::string_view theme = kDefaultTheme)
    {
        window->draw(view.frame(), *builtInTheme(theme));
        CHECK(window->saveFrame(base + suffix + ".bmp"));
    };
    type(U"gr");
    view.handle(Key::of(NamedKey::Tab), 0);
    view.handle(Key::of(NamedKey::Tab, kShift), 0);
    save("");
    save("-light", "light");
    if (manual == nullptr)
    {
        type(U"zizi");
        save("-note-labels");
        save("-note-labels-light", "light");
        type(U"z0");
    }
    type(U",tk");
    save("-chooser");
    save("-chooser-light", "light");
    type(U"\n");
    save("-review");
    save("-review-light", "light");
    view.handle(Key::of(NamedKey::Escape), 0);
    type(U"gt0");
    for (const auto& column : trackColumns())
    {
        if (column.field == TrackField::DrumMap)
            break;
        type(U"l");
    }
    save("-tracks");
    save("-tracks-light", "light");
}

TEST_CASE("a sample of take lanes", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    auto read = modal::core::readSongFile(std::string{MODAL_FIXTURE_DIR} + "/takes.modal");
    REQUIRE(read.song);
    modal::core::Document document{std::move(*read.song)};
    CommandRegistry registry;
    Workspace view{registry, document};
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    const auto save = [&](std::string_view name)
    {
        for (const std::string_view theme : {"darker", "dark", "light"})
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + std::string{name} + "-" + std::string{theme} + ".bmp"));
        }
    };
    view.run("view-arrangement", 0);
    type(U"ggK"); // Keys, its lanes expanded
    save("-take-lanes-arrangement");
    view.run("view-piano-roll", 0); // the lanes follow the track
    save("-take-lanes-piano");
    // Choosing in bar 4, chosen silent, None highlighted.
    view.run("view-arrangement", 0);
    type(U"3l,kk");
    save("-take-lanes-none-chooser");
}

TEST_CASE("a sample of joins between takes", "[.sample]")
{
    auto window = offscreen(1000, 600);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    auto read = modal::core::readSongFile(std::string{MODAL_FIXTURE_DIR} + "/joins.modal");
    REQUIRE(read.song);
    modal::core::Document document{std::move(*read.song)};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    view.run("view-arrangement", 0);
    type(U"ggl"); // bar 2 of the Retrigger track
    view.run("view-piano-roll", 0);
    const auto save = [&](std::string_view name)
    {
        for (const std::string_view theme : {"darker", "light"})
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + "-joins-" + std::string{name} + "-" +
                                    std::string{theme} + ".bmp"));
        }
    };
    save("piano");
    // The Pedal track's sustain, and the Bend track's bend, as played.
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U":lane cc64");
    view.handle(Key::of(NamedKey::Enter), 0);
    save("pedal");
    view.handle(Key::of(NamedKey::PageDown, kCtrl), 0);
    type(U":lane bend");
    view.handle(Key::of(NamedKey::Enter), 0);
    save("bend");
    // The arrangement, the Bend track's join with a rule chosen there, so marked.
    const auto bend = document.song().tracks()[2]->id();
    document.edit("Choose", {},
                  [&](modal::core::Song& song)
                  {
                      song.updatePart(0, bend,
                                      [&](modal::core::TrackContent& part)
                                      {
                                          modal::core::chooseJoinRule(
                                              part, modal::core::partJoins(part).front(),
                                              {modal::core::JoinStream::Kind::PitchBend, 0},
                                              modal::core::JoinRule::Carry);
                                      });
                  });
    view.run("view-arrangement", 0);
    save("arrangement");
}

TEST_CASE("a sample of the join inspector", "[.sample]")
{
    auto window = offscreen(1120, 650);
    const char* path = std::getenv("MODAL_SAMPLE_BMP");
    std::string base = path != nullptr ? path : "sample.bmp";
    base = base.substr(0, base.rfind('.'));

    auto read = modal::core::readSongFile(std::string{MODAL_FIXTURE_DIR} + "/joins.modal");
    REQUIRE(read.song);
    modal::core::Document document{std::move(*read.song)};
    CommandRegistry registry;
    Workspace view{registry, document};
    registry.add(windowCommands());
    view.setLineHandler([&](const std::string& line) { registry.runLine(line); });
    view.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto type = [&](std::u32string_view keys)
    {
        for (const char32_t key : keys)
            view.handle(Key::typed(key), 0);
    };
    const auto save = [&](std::string_view name)
    {
        for (const std::string_view theme : {"darker", "light"})
        {
            window->draw(view.frame(), *builtInTheme(theme));
            CHECK(window->saveFrame(base + "-join-inspector-" + std::string{name} + "-" +
                                    std::string{theme} + ".bmp"));
        }
    };
    // The join on a track, by its place, with a lane shown first if given.
    const auto inspect = [&](std::size_t track, std::u32string_view lane)
    {
        view.handle(Key::of(NamedKey::Escape), 0);
        view.run("view-arrangement", 0);
        view.arrangement().setCursor(
            {.track = document.song().tracks()[track]->id(), .tick = 0, .pitch = std::nullopt});
        if (!lane.empty())
        {
            view.run("view-piano-roll", 0);
            type(U":lane ");
            type(lane);
            view.handle(Key::of(NamedKey::Enter), 0);
        }
        type(U"]j,kj");
        INFO(view.message());
        REQUIRE(view.pianoRoll().joinInspector() != nullptr);
    };
    // The mock-ups' cases: a note's overlap, Retrigger, then Tie; the bend, Carry chosen.
    inspect(0, U"");
    save("note");
    type(U"l");
    save("note-tie");
    inspect(2, U"bend");
    type(U"2");
    save("bend");
    // A pedal the join lifts, and one it adds.
    inspect(1, U"cc64");
    save("pedal-lifted");
    inspect(3, U"cc64");
    save("pedal-held");
    // A controller's values, and the program in the ruler.
    inspect(4, U"cc7");
    save("controller");
    type(U"j");
    save("program");
    // The bend's join with the cursor on it, shown but not being edited, its line lit.
    view.handle(Key::of(NamedKey::Escape), 0);
    view.pianoRoll().setCursor({.track = document.song().tracks()[2]->id(),
                                .tick = 2 * document.song().ppqn().whole(),
                                .pitch = 62});
    REQUIRE(view.pianoRoll().currentJoin());
    save("current");
}
