// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/fake_clock.hpp"
#include "support/playback.hpp"

#include <modal/core/document.hpp>
#include <modal/core/player.hpp>
#include <modal/ui/ports.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

// A song with a track, its metronome on the default output, and a player to hear clicks.
struct Inspecting
{
    explicit Inspecting(core::Ppqn ppqn = core::kPpqn)
        : document(song(ppqn))
    {
        registry.add(windowCommands());
        ws.resize(1400, 700, {10, 20});
        player.update(document.song());
        ws.setPlayer(&player);
    }
    static core::Song song(core::Ppqn ppqn)
    {
        core::Song s{ppqn};
        s.addTrack("Piano");
        return s;
    }
    void type(std::u32string_view keys)
    {
        for (auto c : keys)
            ws.handle(Key::typed(c), 0);
    }
    void press(NamedKey key, Modifiers modifiers = kNoModifiers)
    {
        ws.handle(Key::of(key, modifiers), 0);
    }
    void tab(int times = 1)
    {
        for (int i = 0; i < times; ++i)
            press(NamedKey::Tab);
    }
    // What's typed, then Enter, setting the field the panel is on.
    void enter(std::u32string_view typed)
    {
        type(typed);
        press(NamedKey::Enter);
    }
    std::u32string text() const
    {
        std::u32string all;
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                all += run.text + U"|";
        return all;
    }
    std::vector<std::uint8_t> lastSent()
    {
        engine.step();
        return sink.sent.empty() ? std::vector<std::uint8_t>{} : sink.sent.back().bytes;
    }

    test::RecordingSink sink;
    test::FakeClock clock;
    core::Engine engine{sink, clock};
    core::Player player{engine, [](std::string_view) { return core::DestinationId{1}; }};
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

bool contains(const std::u32string& text, std::u32string_view part)
{
    return text.find(part) != std::u32string::npos;
}

// The Tab stops from the first field: the metronome's ten, then each lead-in group's six.
constexpr int kToDownbeat = 3;
constexpr int kToPlaybackBefore = 10;
constexpr int kToPlaybackLoopLeadIn = 15;
constexpr int kToRecordingCountIn = 17;
constexpr int kToRecordingLoopLeadIn = 21;

} // namespace

TEST_CASE(
    "the leader then m and s, or :metronome, opens the metronome settings panel over the view")
{
    Inspecting c;
    const auto view = c.ws.shown();
    c.type(U",ms");
    CHECK(c.ws.shown() == view);
    CHECK(c.ws.mode() == Mode::CommandLine);
    const auto text = c.text();
    for (const auto* part : {U"Metronome settings|",
                             U"Metronome|",
                             U"Before playback|",
                             U"Before recording|",
                             U"Plays|",
                             U"While recording",
                             U"Port|",
                             U"Channel|",
                             U"Downbeat|",
                             U"Hi Wood Block",
                             U"Vel|",
                             U" Test ",
                             U"Low Wood Block",
                             U"Length|",
                             U"Count-in|",
                             U"Pre-roll|",
                             U"Loop lead-in|",
                             U"[ Keep ]",
                             U"[ Cancel ]",
                             U"Space plays the song with it"})
    {
        CAPTURE(encodeUtf8(part));
        CHECK(contains(text, part));
    }
    CHECK_FALSE(contains(text, U"[ Preview ]")); // the draft is in place already
    c.press(NamedKey::Escape);
    CHECK(c.ws.mode() == Mode::Normal);
    CHECK_FALSE(contains(c.text(), U"Metronome settings|"));

    c.registry.runLine("metronome");
    CHECK(contains(c.text(), U"Metronome settings|"));
    CHECK(c.ws.shown() == view);
}

TEST_CASE("the metronome settings panel's changes are a draft, kept together as one undo step")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Inspecting c{ppqn};
    const auto before = c.document.song();
    c.type(U",ms");

    c.tab(2);
    c.enter(U"5"); // the channel
    c.tab();
    c.enter(U"C2"); // the downbeat, heard on the draft's channel
    CHECK(c.lastSent() == std::vector<std::uint8_t>{0x94, 36, 110});
    c.tab();
    c.enter(U"90");
    CHECK(c.lastSent() == std::vector<std::uint8_t>{0x94, 36, 90});
    c.tab();
    c.sink.sent.clear();
    c.press(NamedKey::Enter); // Test
    CHECK(c.lastSent() == std::vector<std::uint8_t>{0x94, 36, 90});
    CHECK(contains(c.text(), U"Bass Drum 1"));

    // Before recording's count-in, apart from Before playback's of the same name.
    c.tab(kToRecordingCountIn - kToDownbeat - 2);
    c.enter(U"3");
    c.tab();
    c.type(U"b"); // its unit, chosen from its list by letter
    c.press(NamedKey::Enter);

    // Nothing in the song yet: the draft is only shown.
    CHECK(c.document.underlying() == before);

    c.press(NamedKey::Enter, kCtrl);
    CHECK(c.ws.mode() == Mode::Normal);
    CHECK(c.ws.message() == "Metronome settings kept");
    const auto& song = c.document.song();
    CHECK(song.metronome.channel == 5);
    CHECK(song.metronome.downbeatNote == 36);
    CHECK(song.metronome.downbeatVelocity == 90);
    CHECK(song.countIn.beats == 3);
    CHECK(song.playbackLeadIn == before.playbackLeadIn);

    c.type(U"u");
    CHECK(c.document.song() == before);
    CHECK_FALSE(c.document.canUndo());
}

TEST_CASE("cancelling the metronome settings panel leaves the song as it was")
{
    Inspecting c;
    const auto before = c.document.song();
    c.type(U",ms");
    c.tab(2);
    c.enter(U"20");
    CHECK(c.ws.message() == "The channel is from 1 to 16");
    c.press(NamedKey::Escape); // what was typed put back
    c.enter(U"6");
    c.tab(kToPlaybackBefore - 2);
    c.type(U"c");
    c.press(NamedKey::Enter); // Before playback: a count-in
    c.press(NamedKey::Escape);
    CHECK(c.ws.mode() == Mode::Normal);
    CHECK(c.document.song() == before);
    CHECK_FALSE(c.document.canUndo());

    // Keeping with nothing changed makes no undo step.
    c.type(U",ms");
    c.press(NamedKey::Enter, kCtrl);
    CHECK(c.ws.message() == "The metronome's settings are as they were");
    CHECK_FALSE(c.document.canUndo());
}

TEST_CASE("the metronome settings panel's draft is in place while it's open, to hear with the song")
{
    Inspecting c;
    c.type(U",ms");
    // In place from the start: clicking while recording only would be silent with the song, so
    // while it's open the song clicks through playback.
    REQUIRE(c.document.hasPreview());
    CHECK(c.document.song().metronome.when == core::MetronomeSettings::When::Always);
    c.tab(2);
    c.enter(U"5");
    CHECK(c.document.song().metronome.channel == 5);
    CHECK(c.document.underlying().metronome.channel == 10);

    // Space plays the song with it.
    c.type(U" ");
    CHECK(c.player.playing());
    c.type(U" ");

    c.press(NamedKey::Escape);
    CHECK_FALSE(c.document.hasPreview());
    CHECK(c.document.song().metronome.channel == 10);
    CHECK(c.document.song().metronome.when == core::MetronomeSettings::When::Recording);

    // Kept, the draft as set, not as it played while open.
    c.type(U",ms");
    c.tab(2);
    c.enter(U"7");
    c.press(NamedKey::Enter, kCtrl);
    CHECK_FALSE(c.document.hasPreview());
    CHECK(c.document.song().metronome.channel == 7);
    CHECK(c.document.song().metronome.when == core::MetronomeSettings::When::Recording);
}

TEST_CASE("in a narrow window the metronome settings panel shows the lead-in group being edited")
{
    Inspecting c;
    c.ws.resize(900, 700, {10, 20});
    c.type(U",ms");
    auto text = c.text();
    CHECK(contains(text, U"Metronome|"));
    CHECK(contains(text, U"Before playback|"));
    CHECK_FALSE(contains(text, U"Before recording|"));
    c.tab(kToRecordingCountIn);
    text = c.text();
    CHECK(contains(text, U"Metronome|"));
    CHECK(contains(text, U"Before recording|"));
    CHECK_FALSE(contains(text, U"Before playback|"));

    // Narrower still, the group being edited alone.
    c.ws.resize(600, 700, {10, 20});
    text = c.text();
    CHECK_FALSE(contains(text, U"Metronome|"));
    CHECK(contains(text, U"Before recording|"));
    for (int i = 0; i < kToRecordingCountIn; ++i)
        c.press(NamedKey::Tab, kShift);
    text = c.text();
    CHECK(contains(text, U"Metronome|"));
    CHECK_FALSE(contains(text, U"Before recording|"));
}

TEST_CASE("the metronome settings panel's lead-in groups are set apart, and heard as set")
{
    Inspecting c;
    const auto recording = c.document.song().countIn;
    c.type(U",ms");
    c.tab(kToPlaybackBefore);
    c.type(U"c");
    c.press(NamedKey::Enter); // Before playback: a count-in
    c.tab(kToPlaybackLoopLeadIn - kToPlaybackBefore);
    c.type(U"e");
    c.press(NamedKey::Enter); // every pass
    CHECK(contains(c.text(), U"Every pass"));

    // Space plays with the draft's count-in before playback.
    c.type(U" ");
    CHECK(c.player.leadInPhase() == core::Player::LeadInPhase::CountIn);
    c.type(U" ");
    CHECK_FALSE(c.player.playing());

    c.press(NamedKey::Enter, kCtrl);
    const auto& song = c.document.song();
    CHECK(song.playbackLeadIn.mode == core::CountInSettings::Mode::CountIn);
    CHECK(song.repeatPlaybackLeadIn);
    CHECK(song.countIn == recording);
    CHECK_FALSE(song.repeatRecordingLeadIn);

    // Before recording's own.
    c.type(U",ms");
    c.tab(kToRecordingLoopLeadIn);
    c.type(U"e");
    c.press(NamedKey::Enter);
    c.press(NamedKey::Enter, kCtrl);
    CHECK(c.document.song().repeatRecordingLeadIn);
    CHECK(c.document.song().repeatPlaybackLeadIn);
}

TEST_CASE("the click's port is chosen from the enabled outputs, and warned of with nowhere to go")
{
    Inspecting c;
    PortTable table;
    table.detected(PortDirection::Output, std::vector<std::string>{"Synth", "Drums"});
    table.setEnabled(PortDirection::Output, "Synth", true);
    table.setEnabled(PortDirection::Output, "Drums", true);
    table.setAlias(PortDirection::Output, "Drums", "Kit");
    c.ws.setPortControl({.table = [&] { return &table; }, .change = {}, .look = {}});
    c.type(U",ms");
    const auto portStyle = [&]() -> std::optional<Role>
    {
        for (const auto& region : c.ws.frame())
            for (const auto& run : region.text)
                if (run.text.starts_with(U"Default") || run.text.starts_with(U"Kit"))
                    return run.style.foreground;
        return std::nullopt;
    };
    // No default output: the click has nowhere to go.
    CHECK(portStyle() == Role::Warning);

    // A list narrowed by what's typed, as a track's port is.
    c.tab();
    c.type(U"ki");
    c.press(NamedKey::Enter);
    c.tab(); // off the port, to see it as it's shown
    CHECK(portStyle() == Role::Text);
    c.press(NamedKey::Enter, kCtrl);
    CHECK(c.document.song().metronome.port == "Kit");

    // A port that isn't offered is refused, the list left open.
    c.type(U",ms");
    c.tab();
    c.type(U"nowhere");
    c.press(NamedKey::Enter);
    CHECK(c.ws.message() == "No port matches that");
    c.press(NamedKey::Escape);
    c.press(NamedKey::Escape);
    CHECK(c.document.song().metronome.port == "Kit");
}
