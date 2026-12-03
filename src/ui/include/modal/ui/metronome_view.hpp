// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/inspector_edit.hpp>
#include <modal/ui/metronome_setup.hpp>
#include <modal/ui/view.hpp>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace modal::ui
{

// The Metronome page (, m s): the song's metronome and what comes before playback or
// recording, with a labelled row for each setting so
// every setting can be seen and found. Enter edits the field under the cursor in place, Up and
// Down stepping it, or opens a list of choices; a digit starts typing a number field straight
// away. Changing a click's note or velocity plays it, as its Test button does. Its settings are
// the song's, saved with it, so each change is an undo step.
class MetronomeView final : public View
{
public:
    // The rows, top to bottom, and a row's fields.
    using Setting = MetronomeSetting;
    using Field = MetronomeField;

    MetronomeView(core::Document& document, ViewHost& host);
    std::string_view name() const override { return "the metronome page"; }
    std::vector<int> topHeights(CellSize cell) const override;
    void resize(const WindowLayout& layout, int width, CellSize cell) override;
    std::optional<bool> run(std::string_view command, int count) override;
    bool operate(std::string_view op, std::string_view motion, int count) override;
    void addRegions(Frame& frame) const override;
    std::string position(core::Tick tick) const override;
    // The song's cursor passes through, as the page has no timeline or tracks of its own.
    SongCursor cursor() const override { return songCursor_; }
    void setCursor(const SongCursor& cursor) override { songCursor_ = cursor; }
    const core::MeterMap& cursorMeter() const override;
    core::EditPlace place() const override;
    void restore(const core::EditPlace& place) override;
    void refresh() override {}
    void showSong() override;
    void showPlayhead(core::Tick, Follow) override {}
    void stopPlayhead(std::optional<core::Tick>) override {}
    bool typing() const override { return editor_.active(); }
    std::optional<std::string> typingHint() const override;
    void type(char32_t character) override;
    bool typeToEdit(char32_t digit) override;
    std::optional<bool> runTyping(std::string_view command) override;

    Setting setting() const { return kSettings[row_]; }
    Field field() const { return field_; }

    static constexpr auto kSettings = kMetronomeSettings;

private:
    // What a field shows, and what editing it starts with.
    std::string text(Setting setting, Field field, bool playback) const;
    // A field as the editor has it, with its choices if it has a list of them.
    InspectorField editField(Setting setting, Field field, bool playback) const;
    // Starts editing the field under the cursor; false if it has nothing to edit.
    bool startEditing();
    // Sets a field from what's typed, or steps it; why not, if it can't.
    std::optional<std::string> set(const std::string& typed);
    std::optional<std::string> step(int steps);
    // Puts changed settings in as an undo step, saying what changed; why not, if refused.
    std::optional<std::string> change(const MetronomeChange& changed, const MetronomeSetup& setup);
    Inspection inspection() const;
    std::vector<std::string> ports() const;

    core::Document& document_;
    ViewHost& host_;
    SongCursor songCursor_;
    std::size_t row_ = 0;
    Field field_ = Field::Value;
    bool playback_ = false; // which lead-in group the cursor uses on those rows
    WindowLayout layout_;
    CellSize cell_{1, 1};
    int width_ = 0;
    InspectorEditor editor_;
};

} // namespace modal::ui
