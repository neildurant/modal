// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace modal::core;

namespace
{

// A document with a track, and a way to add a note to it as an edit.
struct Edited
{
    explicit Edited(Ppqn ppqn = kPpqn)
        : document{[&]
                   {
                       Song song{ppqn};
                       song.addTrack("Bass");
                       return song;
                   }()}
    {
    }

    TrackId bass() const { return document.song().tracks()[0]->id(); }

    bool addNote(Tick tick)
    {
        return document.edit("Add a note in Bass", {bass(), tick, {1, 2}},
                             [&](Song& song)
                             {
                                 song.updateEvents(bass(), [&](EventList& events)
                                                   { events.insert({tick, Note{40, 100, 1}}); });
                             });
    }

    std::size_t notes() const { return document.song().events(bass()).size(); }

    Document document;
};

} // namespace

TEST_CASE("an edit is a step to undo and redo, which go back to where it was made")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    CHECK_FALSE(e.document.canUndo());
    CHECK_FALSE(e.document.undo());

    REQUIRE(e.addNote(ppqn.quarter()));
    REQUIRE(e.addNote(2 * ppqn.quarter()));
    CHECK(e.notes() == 2);

    const auto undone = e.document.undo();
    REQUIRE(undone);
    CHECK(undone->title == "Add a note in Bass");
    CHECK(undone->place == EditPlace{e.bass(), 2 * ppqn.quarter(), {1, 2}});
    CHECK(e.notes() == 1);
    CHECK(e.document.undo());
    CHECK(e.notes() == 0);
    CHECK_FALSE(e.document.undo());

    const auto redone = e.document.redo();
    REQUIRE(redone);
    CHECK(redone->place.tick == ppqn.quarter());
    CHECK(e.notes() == 1);
    CHECK(e.document.redo());
    CHECK(e.notes() == 2);
    CHECK_FALSE(e.document.redo());

    // The flattened timeline is rebuilt each time.
    CHECK(e.document.song().events(e.bass())[1].tick == 2 * ppqn.quarter());
}

TEST_CASE("an edit after undoing drops what could have been redone")
{
    Edited e;
    e.addNote(0);
    e.addNote(1);
    e.document.undo();
    e.addNote(2);
    CHECK_FALSE(e.document.canRedo());
    e.document.undo();
    CHECK(e.notes() == 1);
    CHECK(e.document.song().events(e.bass())[0].tick == 0);
}

TEST_CASE("cancelling a group puts the song back as it began, as no step and nothing to redo")
{
    Edited e;
    e.addNote(0);
    const auto before = e.document.version();
    e.document.beginGroup({}, {});
    e.addNote(5);
    e.addNote(6);
    CHECK(e.notes() == 3);
    CHECK(e.document.cancelGroup());
    CHECK(e.notes() == 1);
    CHECK(e.document.version() == before);
    CHECK_FALSE(e.document.canRedo());
    REQUIRE(e.document.undo()); // the note before it is the step to undo
    CHECK(e.notes() == 0);
    CHECK_FALSE(e.document.cancelGroup()); // none open

    // Inside another group, only the inner one's edits go, and the outer still makes a step.
    e.document.beginGroup("Outer", {});
    e.addNote(1);
    e.document.beginGroup({}, {});
    e.addNote(2);
    CHECK(e.document.cancelGroup());
    CHECK(e.notes() == 1);
    e.document.endGroup();
    const auto undone = e.document.undo();
    REQUIRE(undone);
    CHECK(undone->title == "Outer");
    CHECK(e.notes() == 0);

    // Saved before it, it's unmodified again once cancelled.
    e.document.markSaved();
    e.document.beginGroup({}, {});
    e.addNote(3);
    CHECK(e.document.modified());
    e.document.cancelGroup();
    CHECK_FALSE(e.document.modified());
}

TEST_CASE("an edit that changes nothing is no step")
{
    Edited e;
    CHECK_FALSE(e.document.edit("Nothing", {}, [](Song&) {}));
    CHECK_FALSE(
        e.document.edit("Rename to the same name", {}, [&](Song& song)
                        { song.updateTrack(e.bass(), [](Track& t) { t.name = "Bass"; }); }));
    CHECK_FALSE(e.document.canUndo());

    // Every other change to the song is one, settings and names too.
    CHECK(e.document.edit("Mute Bass", {}, [&](Song& song)
                          { song.updateTrack(e.bass(), [](Track& t) { t.mute = true; }); }));
    CHECK(e.document.edit("Rename track 1 to Low", {}, [&](Song& song)
                          { song.updateTrack(e.bass(), [](Track& t) { t.name = "Low"; }); }));
    e.document.undo();
    e.document.undo();
    CHECK_FALSE(e.document.song().tracks()[0]->mute);
}

TEST_CASE("a group of edits is one step")
{
    Edited e;
    e.document.beginGroup("Record 3 notes", {e.bass(), 0, {}});
    e.addNote(0);
    e.document.beginGroup("Inner", {}); // nested: the outer group's title counts
    e.addNote(1);
    e.document.endGroup();
    e.addNote(2);
    CHECK_FALSE(e.document.undo()); // not while grouping
    e.document.endGroup();
    CHECK(e.notes() == 3);

    const auto undone = e.document.undo();
    REQUIRE(undone);
    CHECK(undone->title == "Record 3 notes");
    CHECK(e.notes() == 0);
    CHECK_FALSE(e.document.canUndo());

    // A group whose edits change nothing in the end is no step.
    e.document.beginGroup("Add and remove", {});
    e.addNote(5);
    e.document.edit("Remove it", {}, [&](Song& song)
                    { song.updateEvents(e.bass(), [](EventList& events) { events.erase(0); }); });
    e.document.endGroup();
    CHECK_FALSE(e.document.canUndo());
    CHECK(e.document.canRedo());

    // A group without a title takes its last edit's, as cutting notes before an operator does.
    e.document.beginGroup({}, {});
    e.document.edit("Cut", {},
                    [&](Song& song)
                    {
                        song.updateEvents(e.bass(), [](EventList& events)
                                          { events.insert({0, Note{60, 100, 10}}); });
                    });
    e.addNote(7);
    e.document.endGroup();
    const auto titled = e.document.undo();
    REQUIRE(titled);
    CHECK(titled->title != "Cut");
    CHECK_FALSE(titled->title.empty());
}

TEST_CASE("the song is modified until saved, and unmodified when undone back to it")
{
    Edited e;
    CHECK_FALSE(e.document.modified());
    e.addNote(0);
    CHECK(e.document.modified());
    e.document.undo();
    CHECK_FALSE(e.document.modified());
    e.document.redo();
    CHECK(e.document.modified());

    e.document.markSaved("song.modal");
    CHECK_FALSE(e.document.modified());
    CHECK(e.document.file() == std::filesystem::path{"song.modal"});
    e.document.undo();
    CHECK(e.document.modified());
    e.document.redo();
    CHECK_FALSE(e.document.modified());

    // Saved, then undone and changed another way, it can't get back to the saved version.
    e.document.undo();
    e.addNote(7);
    CHECK(e.document.modified());

    e.document.replace(Song{}, std::nullopt);
    CHECK_FALSE(e.document.modified());
    CHECK_FALSE(e.document.canUndo());
    CHECK_FALSE(e.document.file());
}

TEST_CASE("an imported song remembers where it came from, until saved to a file of its own")
{
    Edited e;
    e.document.replace(Song{}, std::nullopt, "song.mid");
    CHECK_FALSE(e.document.file());
    CHECK(e.document.importedFrom() == std::filesystem::path{"song.mid"});
    e.document.markSaved();
    CHECK(e.document.importedFrom());
    e.document.markSaved("song.modal");
    CHECK(e.document.file() == std::filesystem::path{"song.modal"});
    CHECK_FALSE(e.document.importedFrom());
    e.document.replace(Song{}, std::nullopt);
    CHECK_FALSE(e.document.importedFrom());
}

TEST_CASE("only so many steps are kept")
{
    Edited e;
    e.document.setUndoLevels(3);
    for (Tick tick = 0; tick < 5; ++tick)
    {
        e.addNote(tick);
    }
    int undone = 0;
    while (e.document.undo())
    {
        ++undone;
    }
    CHECK(undone == 3);
    CHECK(e.notes() == 2);
    CHECK(e.document.modified()); // the loaded version is gone

    // Fewer steps drops the oldest, but not what can be redone.
    e.document.setUndoLevels(1);
    CHECK(e.document.redo());
    CHECK(e.document.redo());
    CHECK(e.document.undo());
    CHECK_FALSE(e.document.undo());
    CHECK(e.notes() == 3);
}

TEST_CASE("past versions share what an edit didn't touch")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    e.document.edit("Split", {}, [&](Song& song) { song.splitSection(4 * ppqn.whole(), "Verse"); });
    const auto before = e.document.song().sections()[0];
    e.addNote(5 * ppqn.whole()); // in the verse
    CHECK(e.document.song().sections()[0] == before);
    e.document.undo();
    CHECK(e.document.song().sections()[0] == before);
}

TEST_CASE("undo never brings back a track ID that's been given out")
{
    Edited e;
    TrackId added{0};
    e.document.edit("Add track", {}, [&](Song& song) { added = song.addTrack("Keys"); });
    e.document.undo();
    TrackId again{0};
    e.document.edit("Add track", {}, [&](Song& song) { again = song.addTrack("Pad"); });
    CHECK(again != added);
}

TEST_CASE("the listener hears every change to the song")
{
    Edited e;
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song)
                           { heard.push_back(song.events(song.tracks()[0]->id()).size()); });
    e.addNote(0);
    e.addNote(1);
    e.document.undo();
    e.document.redo();
    e.document.edit("Nothing", {}, [](Song&) {});
    CHECK(heard == std::vector<std::size_t>{1, 2, 1, 2});
}

TEST_CASE("a recording's preview is what's shown, made again as the song changes, while edits, "
          "undo and the listener keep to the song beneath")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    const auto bass = e.bass(); // asked before, as asking the song makes the preview
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song) { heard.push_back(song.events(bass).size()); });
    int made = 0;
    Tick at = 0;
    auto hold =
        e.document.holdPreview(Document::PreviewKind::Recording,
                               [&](const Song& song)
                               {
                                   ++made;
                                   Song shown = song;
                                   shown.updateEvents(bass, [&](EventList& events)
                                                      { events.insert({at, Note{50, 90, 1}}); });
                                   return shown;
                               });
    CHECK(e.notes() == 1);
    CHECK(e.document.underlying().events(bass).empty());
    CHECK(made == 1);
    CHECK(e.notes() == 1);
    CHECK(made == 1); // made once until something changes

    REQUIRE(e.addNote(ppqn.quarter()));
    CHECK(e.notes() == 2);
    CHECK(e.document.underlying().events(bass).size() == 1);
    CHECK(heard == std::vector<std::size_t>{1});

    at = ppqn.quarter() * 2;
    hold.refresh();
    CHECK(e.document.song().events(bass).all().back().tick == at);
    CHECK(e.document.undo());
    CHECK(e.notes() == 1);
    CHECK(e.document.underlying().events(bass).empty());

    hold.reset();
    CHECK(e.notes() == 0);
    CHECK(&e.document.song() == &e.document.underlying());
    CHECK(heard == std::vector<std::size_t>{1, 0}); // never the preview
}

TEST_CASE("an audition is shown and heard, one preview is held at a time, and only its holder "
          "ends it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    const auto bass = e.bass();
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song) { heard.push_back(song.events(bass).size()); });
    const auto withNote = [&](Tick at)
    {
        return [&, at](const Song& song)
        {
            Song shown = song;
            shown.updateEvents(bass,
                               [&](EventList& events) { events.insert({at, Note{50, 90, 1}}); });
            return shown;
        };
    };

    auto audition = e.document.holdPreview(Document::PreviewKind::Audition, withNote(0));
    REQUIRE(audition);
    CHECK(e.document.previewKind() == Document::PreviewKind::Audition);
    CHECK(e.notes() == 1);
    CHECK(e.document.playbackSong().events(bass).size() == 1);
    CHECK(heard == std::vector<std::size_t>{1});

    // Another can't take its place, or end it.
    {
        auto other = e.document.holdPreview(Document::PreviewKind::Recording,
                                            [](const Song& song) { return song; });
        CHECK_FALSE(other);
    }
    CHECK(e.document.previewKind() == Document::PreviewKind::Audition);

    // Changing it is heard, and so is an edit beneath it, with the audition on it.
    audition.change(withNote(ppqn.quarter()));
    REQUIRE(e.addNote(2 * ppqn.quarter()));
    CHECK(heard == std::vector<std::size_t>{1, 1, 2});

    // Ending it is heard as the song itself, and a moved hold ends it once.
    auto moved = std::move(audition);
    CHECK_FALSE(audition);
    audition.reset();
    CHECK(heard.size() == 3);
    moved.reset();
    CHECK_FALSE(e.document.hasPreview());
    CHECK(heard == std::vector<std::size_t>{1, 1, 2, 1});

    // Ended where it made no difference to what's heard, nothing more is heard.
    auto same = e.document.holdPreview(Document::PreviewKind::Audition,
                                       [](const Song& song) { return song; });
    same.reset();
    CHECK(heard == std::vector<std::size_t>{1, 1, 2, 1, 1});
}

TEST_CASE("a guard refuses edits, undo and redo it objects to, leaving the song and its history")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    REQUIRE(e.addNote(0));
    REQUIRE(e.addNote(ppqn.quarter()));
    REQUIRE(e.document.undo());
    const auto version = e.document.version();
    e.document.setGuard(
        [&](const Song& before, const Song& after) -> std::optional<std::string>
        {
            if (before.events(e.bass()) == after.events(e.bass()))
                return std::nullopt;
            return "Bass is being recorded";
        });
    CHECK_FALSE(e.addNote(2 * ppqn.quarter()));
    CHECK(e.document.takeRefusal() == "Bass is being recorded");
    CHECK_FALSE(e.document.takeRefusal());
    CHECK_FALSE(e.document.undo());
    CHECK(e.document.takeRefusal() == "Bass is being recorded");
    CHECK_FALSE(e.document.redo());
    CHECK(e.document.takeRefusal() == "Bass is being recorded");
    CHECK(e.notes() == 1);
    CHECK(e.document.version() == version);
    CHECK(e.document.canUndo());
    CHECK(e.document.canRedo());

    // Changes it doesn't object to are made.
    CHECK(e.document.edit("Rename", {}, [&](Song& song) { song.title = "Song"; }));
    CHECK_FALSE(e.document.takeRefusal());
    CHECK_FALSE(e.document.canRedo());

    e.document.setGuard({});
    CHECK(e.document.undo());
    CHECK(e.document.undo());
    CHECK(e.notes() == 0);
}

TEST_CASE("edits made one after another with the same merge key are one step")
{
    Edited e;
    const auto setGrid = [&](std::int64_t denominator, std::string_view key)
    {
        return e.document.edit(
            "Grid 1/" + std::to_string(denominator) + " in Bass", {}, [&](Song& song)
            { song.updateTrack(e.bass(), [&](Track& track) { track.grid = {1, denominator}; }); },
            key);
    };
    const auto grid = [&] { return e.document.song().tracks()[0]->grid; };

    REQUIRE(e.addNote(0));
    CHECK(setGrid(8, "grid"));
    CHECK(setGrid(4, "grid"));
    CHECK(setGrid(2, "grid"));
    CHECK(grid() == NoteFraction{1, 2});
    const auto undone = e.document.undo();
    REQUIRE(undone);
    CHECK(undone->title == "Grid 1/2 in Bass");
    CHECK(grid() == Track::kDefaultGrid);
    CHECK(e.notes() == 1); // the note's step is the one before
    REQUIRE(e.document.redo());
    CHECK(grid() == NoteFraction{1, 2});

    // After undo or redo, another edit, or a different key, a new step starts.
    CHECK(setGrid(4, "grid"));
    e.document.undo();
    CHECK(grid() == NoteFraction{1, 2});
    CHECK(setGrid(4, "grid"));
    CHECK(setGrid(8, "other"));
    e.document.undo();
    CHECK(grid() == NoteFraction{1, 4});

    // Changes back to where the step started leave no step.
    e.document.undo();
    e.document.undo();
    REQUIRE(grid() == Track::kDefaultGrid);
    REQUIRE(e.document.undo()); // the note
    REQUIRE(e.document.redo());
    CHECK(setGrid(8, "grid"));
    CHECK(setGrid(16, "grid"));
    CHECK(grid() == Track::kDefaultGrid);
    CHECK_FALSE(e.document.canRedo());
    CHECK(e.document.undo()->title == "Add a note in Bass");

    // Nor do they merge into a step that has been saved.
    e.document.redo();
    CHECK(setGrid(8, "grid"));
    e.document.markSaved();
    CHECK(setGrid(4, "grid"));
    CHECK(e.document.modified());
    e.document.undo();
    CHECK(grid() == NoteFraction{1, 8});
    CHECK_FALSE(e.document.modified());
}

TEST_CASE("edits in a group count as changes at once, and a save in a group as saving them")
{
    Edited e;
    const auto before = e.document.version();
    e.document.beginGroup("Macro", {});
    e.addNote(0);
    CHECK(e.document.modified());
    CHECK(e.document.version() != before);
    e.document.markSaved("song.modal");
    CHECK_FALSE(e.document.modified());
    e.document.endGroup();
    CHECK_FALSE(e.document.modified()); // the group's step is the song saved
    e.document.undo();
    CHECK(e.document.modified());

    // A group whose edits undo each other leaves the song as it was, as saved.
    e.document.redo();
    CHECK_FALSE(e.document.modified());
    e.document.beginGroup("Macro", {});
    e.addNote(4);
    CHECK(e.document.modified());
    e.document.edit("Delete a note in Bass", {}, [&](Song& song)
                    { song.updateEvents(e.bass(), [](EventList& events) { events.erase(1); }); });
    e.document.endGroup();
    CHECK_FALSE(e.document.modified());
}

TEST_CASE("a group whose edits undo each other, saved before it ends, is still saved")
{
    Edited e;
    e.addNote(0);
    e.document.markSaved("song.modal");
    e.document.beginGroup("Macro", {});
    e.addNote(4);
    e.document.edit("Delete a note in Bass", {}, [&](Song& song)
                    { song.updateEvents(e.bass(), [](EventList& events) { events.erase(1); }); });
    e.document.markSaved("song.modal");
    e.document.endGroup();
    CHECK_FALSE(e.document.modified());
}

TEST_CASE("an explicit merge boundary separates gestures without making an edit")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    e.document.markSaved();
    const auto original = e.document.song();
    const auto grid = [&](std::int64_t denominator)
    {
        REQUIRE(e.document.edit(
            "Grid", {}, [&](Song& song)
            { song.updateTrack(e.bass(), [&](Track& track) { track.grid = {1, denominator}; }); },
            "grid"));
    };
    grid(8);
    grid(4);
    const auto first = e.document.song();
    e.document.breakMerge();
    CHECK(e.document.song() == first);
    grid(2);
    grid(1);
    REQUIRE(e.document.undo());
    CHECK(e.document.song() == first);
    REQUIRE(e.document.undo());
    CHECK(e.document.song() == original);
    CHECK_FALSE(e.document.modified());
    e.document.breakMerge(); // doesn't consume redo history or dirty the saved document
    CHECK_FALSE(e.document.modified());
    REQUIRE(e.document.redo());
    CHECK(e.document.song() == first);
}

TEST_CASE("breaking a merge leaves an explicit outer undo group intact")
{
    Edited e;
    const auto original = e.document.song();
    e.document.beginGroup("Macro", {});
    REQUIRE(e.addNote(0));
    e.document.breakMerge();
    REQUIRE(e.addNote(e.document.song().ppqn().quarter()));
    e.document.endGroup();
    REQUIRE(e.document.undo());
    CHECK(e.document.song() == original);
    CHECK_FALSE(e.document.canUndo());
}

TEST_CASE("an atomic group is heard once, as it's kept, while what's shown follows every edit")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song)
                           { heard.push_back(song.events(e.bass()).size()); });
    // What's shown is a preview, as while recording, made again after every edit.
    const auto hold = e.document.holdPreview(Document::PreviewKind::Recording,
                                             [](const Song& song) { return song; });
    {
        Document::AtomicGroup group{e.document, "Add notes", {}};
        for (const int beat : {1, 2, 3})
        {
            REQUIRE(e.addNote(beat * ppqn.quarter()));
            CHECK(e.notes() == static_cast<std::size_t>(beat));
        }
        CHECK(heard.empty());
        group.keep();
    }
    CHECK(heard == std::vector<std::size_t>{3});

    // One step, undone and redone, each heard once.
    REQUIRE(e.document.undo());
    CHECK_FALSE(e.document.canUndo());
    REQUIRE(e.document.redo());
    CHECK(heard == std::vector<std::size_t>{3, 0, 3});
}

TEST_CASE("an atomic group cancelled, or given up, is heard as nothing and leaves no step")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song)
                           { heard.push_back(song.events(e.bass()).size()); });
    REQUIRE(e.addNote(0));
    const auto version = e.document.version();
    {
        Document::AtomicGroup group{e.document, "Add notes", {}};
        REQUIRE(e.addNote(ppqn.quarter()));
        REQUIRE(e.addNote(2 * ppqn.quarter()));
        CHECK(group.cancel());
    }
    {
        // Out of scope unkept, as a command returning part way through.
        const Document::AtomicGroup group{e.document, "Add a note", {}};
        REQUIRE(e.addNote(3 * ppqn.quarter()));
    }
    CHECK(heard == std::vector<std::size_t>{1});
    CHECK(e.notes() == 1);
    CHECK(e.document.version() == version);
    CHECK_FALSE(e.document.canRedo());
    REQUIRE(e.document.undo()); // the first note's step, the only one
    CHECK_FALSE(e.document.canUndo());

    // An edit the guard refuses in the group changes nothing, and cancelling is heard as
    // nothing too.
    e.document.setGuard([](const Song&, const Song&) -> std::optional<std::string>
                        { return "Not now"; });
    {
        Document::AtomicGroup group{e.document, "Add a note", {}};
        CHECK_FALSE(e.addNote(0));
        CHECK(group.cancel());
    }
    CHECK(heard == std::vector<std::size_t>{1, 0});
    CHECK(e.document.takeRefusal() == "Not now");
}

TEST_CASE("an atomic group whose edits undo each other is heard as nothing")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song)
                           { heard.push_back(song.events(e.bass()).size()); });
    Document::AtomicGroup group{e.document, "Add and remove a note", {}};
    REQUIRE(e.addNote(ppqn.quarter()));
    REQUIRE(
        e.document.edit("Remove notes", {}, [&](Song& song)
                        { song.updateEvents(e.bass(), [](EventList& events) { events = {}; }); }));
    group.keep();
    CHECK(heard.empty());
    CHECK_FALSE(e.document.canUndo());
}

TEST_CASE("an atomic group within another is heard as the outermost is kept, and within an "
          "ordinary group as it's kept")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song)
                           { heard.push_back(song.events(e.bass()).size()); });
    {
        Document::AtomicGroup outer{e.document, "Add notes", {}};
        REQUIRE(e.addNote(0));
        {
            Document::AtomicGroup inner{e.document, {}, {}};
            REQUIRE(e.addNote(ppqn.quarter()));
            inner.keep();
        }
        {
            // Cancelled, back to the outer group's note, which is still to be heard.
            Document::AtomicGroup inner{e.document, {}, {}};
            REQUIRE(e.addNote(2 * ppqn.quarter()));
            REQUIRE(inner.cancel());
        }
        CHECK(e.notes() == 2);
        CHECK(heard.empty());
        outer.keep();
    }
    CHECK(heard == std::vector<std::size_t>{2});

    // In an ordinary group, as a macro makes, its own edits are heard as they're made, and an
    // atomic group's as it's kept; all of them one step.
    e.document.beginGroup("Macro", {});
    REQUIRE(e.addNote(3 * ppqn.quarter()));
    {
        Document::AtomicGroup inner{e.document, {}, {}};
        REQUIRE(e.addNote(4 * ppqn.quarter()));
        REQUIRE(e.addNote(5 * ppqn.quarter()));
        inner.keep();
    }
    e.document.endGroup();
    CHECK(heard == std::vector<std::size_t>{2, 3, 5});
    REQUIRE(e.document.undo());
    CHECK(e.notes() == 2);
}

TEST_CASE("an atomic group amending the latest step takes its place, or leaves it as it was")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    std::vector<std::size_t> heard;
    e.document.setListener([&](const Song& song)
                           { heard.push_back(song.events(e.bass()).size()); });
    REQUIRE(e.addNote(0));
    REQUIRE(e.addNote(ppqn.quarter())); // the step to amend
    heard.clear();

    {
        // Begun from the song before the step, as if it were undone, unheard.
        Document::AtomicGroup amend{e.document, {}, {}, Document::amendLatest};
        REQUIRE(amend);
        CHECK(e.notes() == 1);
        REQUIRE(e.addNote(2 * ppqn.quarter()));
        REQUIRE(e.addNote(3 * ppqn.quarter()));
        CHECK(heard.empty());
        amend.keep();
    }
    // In its place: heard once, one step after the first, its title the last edit's.
    CHECK(heard == std::vector<std::size_t>{3});
    CHECK_FALSE(e.document.canRedo());
    const auto undone = e.document.undo();
    REQUIRE(undone);
    CHECK(undone->title == "Add a note in Bass");
    CHECK(e.notes() == 1);
    REQUIRE(e.document.redo());
    CHECK(e.notes() == 3);

    // Cancelled, or left unkept, the step stays as it was, unheard.
    heard.clear();
    const auto amended = e.document.song();
    const auto amendedVersion = e.document.version();
    {
        Document::AtomicGroup amend{e.document, {}, {}, Document::amendLatest};
        REQUIRE(amend);
        REQUIRE(e.addNote(4 * ppqn.quarter()));
        REQUIRE(amend.cancel());
    }
    {
        const Document::AtomicGroup amend{e.document, {}, {}, Document::amendLatest};
        REQUIRE(e.addNote(4 * ppqn.quarter()));
    }
    CHECK(heard.empty());
    CHECK(e.document.song() == amended);
    CHECK(e.document.version() == amendedVersion);
    REQUIRE(e.document.undo());
    REQUIRE(e.document.undo());
    CHECK_FALSE(e.document.canUndo());
}

TEST_CASE("an atomic group can't amend with no step, in a group, or when the guard refuses")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Edited e{ppqn};
    CHECK_FALSE(Document::AtomicGroup{e.document, {}, {}, Document::amendLatest});

    REQUIRE(e.addNote(0));
    e.document.beginGroup("Macro", {});
    CHECK_FALSE(Document::AtomicGroup{e.document, {}, {}, Document::amendLatest});
    e.document.endGroup();

    e.document.setGuard([](const Song&, const Song&) -> std::optional<std::string>
                        { return "Not now"; });
    const auto before = e.document.song();
    CHECK_FALSE(Document::AtomicGroup{e.document, {}, {}, Document::amendLatest});
    CHECK(e.document.takeRefusal() == "Not now");
    CHECK(e.document.song() == before);
    CHECK(e.document.canUndo());
}
