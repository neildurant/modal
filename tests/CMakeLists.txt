find_package(Catch2 3 CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(SDL3 CONFIG REQUIRED) # to push events at windows
include(Catch)

add_executable(modal_tests
    support/no_crt_dialogs.cpp
    core/drum_map_test.cpp
    core/armed_range_test.cpp
    core/controllers_test.cpp
    core/count_in_test.cpp
    core/document_test.cpp
    core/edit_target_test.cpp
    core/engine_test.cpp
    core/event_query_test.cpp
    core/event_test.cpp
    core/freeze_test.cpp
    core/input_queue_test.cpp
    core/merge_test.cpp
    core/meter_map_test.cpp
    core/note_fraction_test.cpp
    core/harmony_changes_test.cpp
    core/pedalling_test.cpp
    core/chords_test.cpp
    core/pitch_test.cpp
    core/playback_plan_test.cpp
    core/player_test.cpp
    core/recorder_test.cpp
    core/recording_session_test.cpp
    core/scale_test.cpp
    core/chord_finding_test.cpp
    core/phrase_test.cpp
    core/polyrhythm_test.cpp
    core/chord_object_test.cpp
    core/chord_substitutes_test.cpp
    core/song_keys_test.cpp
    core/scheduler_test.cpp
    core/smf_export_test.cpp
    core/ghosts_test.cpp
    core/smf_test.cpp
    core/snapshot_exchange_test.cpp
    core/song_file_test.cpp
    core/section_keys_test.cpp
    core/section_ops_test.cpp
    core/song_test.cpp
    core/take_test.cpp
    core/join_test.cpp
    core/spsc_queue_test.cpp
    core/tempo_map_test.cpp
    core/tempo_ramp_test.cpp
    core/tempo_shaping_test.cpp
    core/thru_test.cpp
    core/time_offset_test.cpp
    core/timing_stats_test.cpp
    core/track_chords_test.cpp
    core/chord_verdicts_test.cpp
    core/track_test.cpp
    core/ramp_test.cpp
    core/transforms_test.cpp
    core/version_test.cpp
    platform/arguments_test.cpp
    platform/clock_test.cpp
    platform/midi_io_test.cpp
    platform/midi_input_session_test.cpp
    platform/midi_ports_test.cpp
    platform/paths_test.cpp
    platform/thread_priority_test.cpp
    ui/arrange_page_test.cpp
    ui/arrange_view_test.cpp
    ui/bar_lines_test.cpp
    ui/bar_test.cpp
    ui/status_bar_test.cpp
    ui/block_glyphs_test.cpp
    ui/cell_grid_test.cpp
    ui/command_line_test.cpp
    ui/command_names_test.cpp
    ui/commands_test.cpp
    ui/completion_test.cpp
    ui/palette_test.cpp
    ui/ports_test.cpp
    ui/ports_view_test.cpp
    ui/remembered_test.cpp
    ui/backups_test.cpp
    ui/base16_test.cpp
    ui/clipboard_test.cpp
    ui/config_test.cpp
    ui/drum_maps_test.cpp
    ui/demo_song_test.cpp
    ui/event_edit_test.cpp
    ui/event_list_test.cpp
    ui/event_register_test.cpp
    ui/registers_test.cpp
    ui/event_text_test.cpp
    ui/file_commands_test.cpp
    ui/file_picker_test.cpp
    ui/freeze_test.cpp
    ui/merge_tracks_test.cpp
    ui/inspector_test.cpp
    ui/grid_cursor_test.cpp
    ui/key_notation_test.cpp
    ui/join_inspector_test.cpp
    ui/list_chooser_test.cpp
    ui/keymap_test.cpp
    ui/layout_test.cpp
    ui/manual_test.cpp
    ui/manual_reference_test.cpp
    ui/prompt_test.cpp
    ui/settings_test.cpp
    ui/time_motions_test.cpp
    ui/event_list_view_test.cpp
    ui/objects_test.cpp
    ui/operators_test.cpp
    ui/view_state_test.cpp
    ui/visual_test.cpp
    ui/piano_roll_panes_test.cpp
    ui/piano_roll_view_test.cpp
    ui/velocity_lane_test.cpp
    ui/controller_lane_test.cpp
    ui/controller_ramp_test.cpp
    ui/lane_drawing_test.cpp
    ui/lane_source_test.cpp
    ui/tempo_lane_test.cpp
    ui/tempo_edit_test.cpp
    ui/tempo_ramp_test.cpp
    ui/harmony_test.cpp
    ui/phrase_entry_test.cpp
    ui/polyrhythm_entry_test.cpp
    ui/chord_object_view_test.cpp
    ui/tempo_strip_test.cpp
    ui/recent_songs_test.cpp
    ui/ghost_drums_test.cpp
    ui/taken_notes_test.cpp
    ui/track_import_test.cpp
    ui/tracks_view_test.cpp
    ui/takes_view_test.cpp
    ui/transport_test.cpp
    ui/metronome_settings_test.cpp
    ui/window_test.cpp
)

set_source_files_properties(ui/manual_test.cpp ui/manual_reference_test.cpp PROPERTIES
    COMPILE_DEFINITIONS "MODAL_MANUAL_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/docs/manual\"")

set_source_files_properties(ui/command_names_test.cpp PROPERTIES
    COMPILE_DEFINITIONS "MODAL_UI_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}/src/ui\"")

set_source_files_properties(core/song_file_test.cpp core/take_test.cpp core/join_test.cpp
                            ui/takes_view_test.cpp ui/window_test.cpp PROPERTIES
    COMPILE_DEFINITIONS "MODAL_FIXTURE_DIR=\"${PROJECT_SOURCE_DIR}/tests/fixtures\"")

target_link_libraries(modal_tests PRIVATE
    modal::core modal::platform modal::ui modal::ui_sdl modal::warnings Catch2::Catch2WithMain Threads::Threads
    SDL3::SDL3)

# Tests read environment variables with std::getenv, which MSVC deprecates.
if(MSVC)
    target_compile_definitions(modal_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

target_include_directories(modal_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

catch_discover_tests(modal_tests)
