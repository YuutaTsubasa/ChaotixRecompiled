# Unit tests (no ROM needed)
add_executable(chaotix_tests
    test_main.cpp
    test_frame_pacing.cpp
    test_pwm_audio.cpp
    test_ym2612.cpp
    test_m68k.cpp
    test_sh2.cpp
    test_viewport.cpp
    test_compositor.cpp
    test_widescreen_render.cpp
    test_vdp_widescreen.cpp
    test_vdp_render.cpp
    test_setup.cpp
    test_achievements.cpp
    test_stage_select.cpp
    test_zone_tour.cpp
    test_lobby.cpp
    test_tether.cpp
    test_rumble.cpp
    test_title_hold.cpp
    test_music_mods.cpp
    test_sample_mods.cpp
    test_cheats.cpp
    test_volumes.cpp
    test_update_check.cpp
    test_rom_patch.cpp
    test_tile_replace.cpp
    test_text_replace.cpp
    test_sprite_text.cpp
    test_image_io.cpp
    test_sprite_record.cpp
    test_sprite_replace.cpp
    test_start_glide.cpp
    test_sprite_sheet.cpp
    test_character_mods.cpp
    test_game_font.cpp
    test_portal_ring.cpp
    test_save_state.cpp
    test_mod_packs.cpp
    test_level_mods.cpp
    test_level_editor.cpp
    test_ghost.cpp
    test_jukebox.cpp
    test_speedrun.cpp
    test_fps_counter.cpp
    test_toast_queue.cpp
    test_divide.cpp
    test_idle_skip.cpp
    test_sh2_bus.cpp
    test_netplay.cpp
    test_input.cpp
    test_save_transfer.cpp
    test_retro_achievements.cpp
    test_vs_link.cpp
    test_vs_players.cpp
    test_vs_race.cpp
)
find_package(Threads REQUIRED)  # test_game_font plays beside a backdrop thread
target_link_libraries(chaotix_tests PRIVATE chaotix_game chaotix_runtime chaotix_retro Threads::Threads)
# test_retro_achievements plays RetroAchievements' server with rcheevos' own
# request and answer formats when it is built in.
target_compile_definitions(chaotix_tests PRIVATE CHAOTIX_HAVE_RCHEEVOS=$<BOOL:${CHAOTIX_RETROACHIEVEMENTS}>)
# test_achievements checks the shipped definitions as well as the engine.
target_compile_definitions(chaotix_tests PRIVATE
    CHAOTIX_ACHIEVEMENTS_INI="${CMAKE_SOURCE_DIR}/assets/achievements.ini")

# The in-game menu is part of the frontend, so its test only exists where SDL
# is available. It drives the menu with key presses; nothing is drawn.
if(CHAOTIX_BUILD_FRONTEND)
    target_sources(chaotix_tests PRIVATE
        test_sdl_rom_import.cpp
        ${CMAKE_SOURCE_DIR}/src/platform/sdl_rom_import.cpp
        test_menu.cpp
        test_state_menu.cpp
        test_mod_menu.cpp
        test_music_menu.cpp
        test_pad_input.cpp
        test_time_attack.cpp
        test_vs_settings.cpp
        ${CMAKE_SOURCE_DIR}/src/platform/menu.cpp
        ${CMAKE_SOURCE_DIR}/src/platform/pad_input.cpp
        ${CMAKE_SOURCE_DIR}/src/platform/ui.cpp
        ${CMAKE_SOURCE_DIR}/src/platform/award_art.cpp
        ${CMAKE_SOURCE_DIR}/src/platform/backdrops.cpp
        ${CMAKE_SOURCE_DIR}/src/frontend/config.cpp
        ${CHAOTIX_EMBEDDED_SOURCES})
    target_link_libraries(chaotix_tests PRIVATE SDL3::SDL3 SDL3_ttf::SDL3_ttf)
endif()

chaotix_set_warnings(chaotix_tests)
add_test(NAME unit COMMAND chaotix_tests)

# LiveSplit (issue #47): the block an auto-splitter scans for is in the
# programs, once, with the documented layout. No ROM needed.
if(CHAOTIX_BUILD_FRONTEND AND NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME livesplit_signature_is_in_the_programs
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_livesplit_signature.py"
                    $<TARGET_FILE:chaotix> $<TARGET_FILE:chaotix_headless>)
        set_tests_properties(livesplit_signature_is_in_the_programs PROPERTIES
            PASS_REGULAR_EXPRESSION "livesplit signature: OK")
    endif()
endif()

# Integration tests: need the user's ROM (-DCHAOTIX_ROM=...). They verify the
# recompiled build against the reference interpreter and golden frame hashes.
if(CHAOTIX_ROM AND EXISTS "${CHAOTIX_ROM}")
    if(CHAOTIX_BUILD_FRONTEND AND NOT CMAKE_CROSSCOMPILING)
        target_compile_definitions(chaotix_tests PRIVATE CHAOTIX_TEST_ROM="${CHAOTIX_ROM}")
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_test(NAME rom_startup
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_rom_startup.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(rom_startup PROPERTIES TIMEOUT 180)
            # OPTIONS > SAVE DATA (issue #157): a real DATA save exported from
            # one user data folder and imported into another, which keeps the
            # save it replaced and starts the game again with the new one.
            add_test(NAME save_data_exports_and_imports
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_save_transfer.py"
                        $<TARGET_FILE:chaotix> $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
            set_tests_properties(save_data_exports_and_imports PROPERTIES TIMEOUT 600
                PASS_REGULAR_EXPRESSION "save transfer: OK")
            # ZONE TOUR (issue #160): from the menu through a level's goal and
            # the route screen into the next.
            # Issue #206: the real program shows SOLO's hint at BOTANIC BASE
            # 5's boss (its log line), and not with NORMAL or FOLLOW.
            add_test(NAME solo_call_hint_in_the_program
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_solo_call_hint.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(solo_call_hint_in_the_program PROPERTIES TIMEOUT 900
                PASS_REGULAR_EXPRESSION "solo call hint: OK")
            # The level editor (issue #229): saved edits are in the game and
            # an unchanged save is the original game (state hashes,
            # lockstep); WORLD ENTRANCE and TIME ATTACK refuse it, the pause
            # menu offers it only in a LEVEL SELECT level, and painting,
            # SAVE and TEST work in the program.
            add_test(NAME level_editor
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_level_editor.py"
                        $<TARGET_FILE:chaotix_headless> $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(level_editor PROPERTIES TIMEOUT 1800)
            add_test(NAME zone_tour_goes_on_to_the_next_level
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_zone_tour.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(zone_tour_goes_on_to_the_next_level PROPERTIES TIMEOUT 600
                PASS_REGULAR_EXPRESSION "zone tour: OK")
            # CHEATS > CODES (issue #181): a code typed on the page is on in
            # a level (99 rings) and counts as a cheat; off, or not a code,
            # it does nothing.
            add_test(NAME cheat_codes_typed_in_the_menu_work_in_game
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_cheat_codes.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(cheat_codes_typed_in_the_menu_work_in_game PROPERTIES TIMEOUT 600
                PASS_REGULAR_EXPRESSION "cheat codes: OK")
            # MENU SIZE (issue #49) in the program itself: each size's touch
            # targets taller than the last, and all of them on the screen, in
            # a phone-shaped, a portrait and a desktop window.
            add_test(NAME menu_size_rows_grow_and_stay_on_the_screen
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_menu_size.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(menu_size_rows_grow_and_stay_on_the_screen PROPERTIES TIMEOUT 900)
            # SHOW FPS (issue #54): the counter is drawn by the host inside
            # its box at the top right; the game's picture and every window
            # pixel outside the box are as with it off.
            add_test(NAME fps_counter_stays_in_its_box
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_fps_counter.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(fps_counter_stays_in_its_box PROPERTIES TIMEOUT 1200)
            # VS RACE on one screen (issue #203): the program starts the race
            # with each player's team, the window split one over the other
            # in 16:9 and side by side in 32:9.
            add_test(NAME vs_race_split_screen
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_vs_race_app.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(vs_race_split_screen PROPERTIES TIMEOUT 900)
            # Issue #3: the front end holds the title (no attract demo while
            # it is open, the demo as ever once closed), shows only its hint
            # before PUSH START, and a press there skips to the title.
            add_test(NAME title_held_under_the_front_end
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_title_hold.py"
                        $<TARGET_FILE:chaotix> "${CHAOTIX_ROM}")
            set_tests_properties(title_held_under_the_front_end PROPERTIES TIMEOUT 900)
        endif()
    endif()
    # Issue #35: ROM patches from the Mods folder, over data and over code.
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME rom_patches
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_rom_patches.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}" "${CHAOTIX_GENERATED_DIR}/recomp_tables.cpp")
        set_tests_properties(rom_patches PROPERTIES TIMEOUT 900)
        # Issue #62: wait loops fast-forwarded change nothing (state hashes
        # with it on and off) and take most of the SH-2s' cycles.
        add_test(NAME idle_skip_changes_nothing
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_idle_skip.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(idle_skip_changes_nothing PROPERTIES TIMEOUT 900)
        # Issue #77: the title's horizon goes on in the widescreen margins
        # (the mirror of the other side, the 4:3 edge carried on, the centre
        # unchanged); the SEGA logo's starfield keeps black margins. Issue
        # #180: the opening's city, beams and fireball, and the SEGA logo's
        # zoom, go on into the margins.
        add_test(NAME widescreen_title_horizon
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_wide_title.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(widescreen_title_horizon PROPERTIES TIMEOUT 600)
        # Mega Drive tile replacement: the level's own tiles as a pack change nothing.
        add_test(NAME tile_pack
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_tile_pack.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(tile_pack PROPERTIES TIMEOUT 900)
        # Mega Drive text by tile sequence: OPTIONS on the title menu, found
        # in the dump, replaced there only, in lockstep; no pattern, no change.
        add_test(NAME md_text
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_md_text.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(md_text PROPERTIES TIMEOUT 900)
        # Mega Drive text by sprite: DATA LOAD's banner letters, found in the
        # dump, replaced there only, in lockstep; no pattern, no change.
        add_test(NAME md_sprite_text
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_md_sprite_text.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(md_sprite_text PROPERTIES TIMEOUT 900)
        # 32X sprite replacement: the graphics dumped in a level, the title,
        # the lobby, the bonus and the special stage, as a pack, change no
        # picture, in widescreen and 4:3, and lockstep holds; changed ones
        # change only the sprites.
        add_test(NAME sprite_pack
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_sprite_pack.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(sprite_pack PROPERTIES TIMEOUT 1800)
        # Whole-bank sprite sheets: the characters' sheets exported from the
        # ROM, loaded unchanged, change no picture in a level and the lobby,
        # with lockstep holding; a recoloured sheet changes its character only.
        add_test(NAME sprite_sheets
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_sprite_sheets.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(sprite_sheets PROPERTIES TIMEOUT 1800)
        # Character mods (Mods/Characters): colours the ROM's own change no
        # picture, another character's change only its pixels, stats change
        # movement; lockstep holds and the 68K stays native throughout.
        add_test(NAME character_mods
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_character_mods.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(character_mods PROPERTIES TIMEOUT 1800)
        # Mod packs (issue #42): two packs replacing the same sprites and
        # tiles, made by the test, resolved by their order; a disabled one has
        # no effect, loose files still load (above every pack), and a
        # disabled pack's patch is not applied. Lockstep holds.
        add_test(NAME mod_packs
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_mod_packs.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(mod_packs PROPERTIES TIMEOUT 1800)
        # Level mods (issue #229): a level dumped and put back unchanged is
        # the original game (RAM, state hashes, lockstep); a ring row added
        # is collected, a chunk swapped is in memory, a damaged file is
        # refused, and a save state keeps a mod's objects.
        add_test(NAME level_mods
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_level_mods.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(level_mods PROPERTIES TIMEOUT 1800)
        # Save states (issue #40): saved mid-level, in the special stage, in a
        # widescreen level and the widescreen bonus stage, and loaded again,
        # the game carries on with every picture and the whole machine
        # identical to the run that never stopped, and lockstep holds from it.
        add_test(NAME save_states_carry_on_bit_identically
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_save_states.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(save_states_carry_on_bit_identically PROPERTIES TIMEOUT 900
            PASS_REGULAR_EXPRESSION "all scenes carry on bit-identically")
        # TIME ATTACK ghosts (issue #41): a finished run recorded as a ghost
        # and raced by another run of the stage replays to the recorded time,
        # is drawn only where it is, and leaves the live run, its pictures
        # and lockstep exactly as they are without it.
        add_test(NAME time_attack_ghosts
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_ghosts.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}" "${CMAKE_CURRENT_SOURCE_DIR}/recordings")
        set_tests_properties(time_attack_ghosts PROPERTIES TIMEOUT 900)  # fails by its exit code
        # VS RACE (issue #203): a finished run's ghost played by both players
        # of a race. On one screen the same run is a dead heat and each
        # picture has the other drawn where it is; a pause loses; online
        # (in-process network with lag and loss) each side's ghost of the
        # other is that game frame for frame; leaving or going silent loses;
        # and two processes race over real UDP.
        add_test(NAME vs_race
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_vs_race.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}" "${CMAKE_CURRENT_SOURCE_DIR}/recordings")
        set_tests_properties(vs_race PROPERTIES TIMEOUT 1200 RUN_SERIAL TRUE)  # fails by its exit code
        # Its rules, pause, surrender, rematch and bosses off, on one screen,
        # over the in-process network and over UDP.
        add_test(NAME vs_race_features
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_vs_features.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}" "${CMAKE_CURRENT_SOURCE_DIR}/recordings")
        set_tests_properties(vs_race_features PROPERTIES TIMEOUT 1800 RUN_SERIAL TRUE)
        # Three and four players: on one screen, in every mix of devices over
        # the in-process network, and three processes (2+1+1) over UDP.
        add_test(NAME vs_race_four
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_vs_four.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}" "${CMAKE_CURRENT_SOURCE_DIR}/recordings")
        set_tests_properties(vs_race_four PROPERTIES TIMEOUT 1800 RUN_SERIAL TRUE)
        # The music player (issue #48): the SOUND TEST's song list read from
        # the ROM, tracks rendered on the player's own machine (music, each
        # its own, the same on the interpreters), a music mod's file playing
        # the track it replaces, and the game left exactly as it was when the
        # player is used mid-level, lockstep included.
        add_test(NAME music_player
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_music_player.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(music_player PROPERTIES TIMEOUT 900)  # fails by its exit code
        # Its keyboards (issue #102): SPEED OF SOUND played for 600 frames
        # sounds FM and PSG notes almost throughout (598 and 597 frames, all
        # but the first) and strikes PWM samples (118 times).
        add_test(NAME music_player_keyboards
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --jukebox 3:600 --jukebox-keys 600)
        set_tests_properties(music_player_keyboards PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "keys: FM notes on 598 frames, PSG notes on 597, 118 PWM strikes")
        # Netplay over real UDP (issue #46): two processes on this machine,
        # host and client, end a stretch of a 2P level with the same state as
        # each other and as one machine fed the confirmed pads.
        add_test(NAME netplay_udp_localhost
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_netplay_udp.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(netplay_udp_localhost PROPERTIES TIMEOUT 600 RUN_SERIAL TRUE)  # fails by its exit code
        # The game's own SOUND TEST (issue #50): a song and a sound effect
        # are heard after A (the Z80 runs up to the 68K's time when its bus
        # is requested, so it takes its V-blank interrupt first), the same
        # on the interpreters, lockstep included.
        add_test(NAME sound_test_plays
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_sound_test.py"
                    $<TARGET_FILE:chaotix_headless> "${CHAOTIX_ROM}")
        set_tests_properties(sound_test_plays PROPERTIES TIMEOUT 600)  # fails by its exit code
    endif()
    # Netplay (issue #46, docs/NETPLAY.md): both peers in one process over a
    # simulated network, playing a level in two-player mode with fuzzed pads:
    # 50-100 ms each way (3-6 frames), 5% of datagrams lost; then with no
    # input delay at all, widescreen, and a worse network, so that nearly
    # every remote pad is mispredicted at first, and the second player at
    # other music and effects levels (which shape only the sound), the host's
    # ring tether STRONG (issue #43; taken over by the client). Both must
    # end with the same state as each other and as a single machine fed the
    # confirmed pads.
    add_test(NAME netplay_loopback_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:4:2:2:2:7:1
                --netplay-loopback 75:25:5 --netplay-fuzz 3)
    add_test(NAME netplay_loopback_no_delay_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --stage 300:0:1:0:2:7:1 --wide 53
                --netplay-loopback 100:40:8 --netplay-delay 0 --netplay-fuzz 11 --netplay-seed 4
                --netplay-client-volume 30 --tether-strength 2)
    # A divergence (a byte of the second player's work RAM changed) is caught
    # by the hashes and reported on both sides, with the states written out.
    add_test(NAME netplay_desync_is_detected
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1200 --stage 300:4:2:2:2:7:1
                --netplay-loopback 60:20:5 --netplay-inject-desync 500
                --netplay-dump "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(netplay_loopback_level netplay_loopback_no_delay_widescreen PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "netplay: frame [0-9]+: player 1 [0-9a-f]+, player 2 [0-9a-f]+, reference [0-9a-f]+: identical")
    set_tests_properties(netplay_desync_is_detected PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "DESYNC at frame 540.*state at that frame: .*netplay_desync_player1_frame540\\.state.*injected divergence at frame 500 detected by both players")
    # Rewind (issue #40): every snapshot still held is stepped back to and
    # must be exactly the state it was taken from; the buffer keeps to its
    # memory budget (the special stage changes most between frames).
    add_test(NAME rewind_restores_every_snapshot_in_a_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53
                --stage 300:4:2:2:2:7:0 --fuzz 36:700:2400 --rewind 2:64)
    add_test(NAME rewind_keeps_to_its_budget_in_the_special_stage
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400
                --stage 300:10:3:0:4:3:0 --fuzz 7:700:2400 --rewind 2:16)
    set_tests_properties(rewind_restores_every_snapshot_in_a_level PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rewind: stepped back through 1200 snapshots, 1200 restored exactly, 0 wrong")
    set_tests_properties(rewind_keeps_to_its_budget_in_the_special_stage PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "held in ((1[0-5]|[0-9])\\.[0-9]|16\\.0) MB of 16 MB.*restored exactly, 0 wrong")
    # Boot -> title -> menus -> DATA LOAD -> level, with gameplay input.
    set(_script
        --press 1750:start:5 --press 1950:start:5 --press 2300:start:5
        --press 2600:right:200 --press 2750:c:10 --press 2900:left:100 --press 3050:c:5)
    add_test(NAME lockstep_boot_to_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --lockstep ${_script})
    # Rendering regression: frame hashes of the title screen and the first level.
    add_test(NAME golden_frames
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2600 ${_script}
                --expect-hash 1700:${CHAOTIX_GOLDEN_TITLE} --expect-hash 2600:${CHAOTIX_GOLDEN_LEVEL})
    # True widescreen: the level patches run identically in the interpreter and
    # the recompiled code (lockstep), and the widened frames are stable.
    add_test(NAME lockstep_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --wide 53 --lockstep ${_script})
    add_test(NAME golden_frames_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2800 --wide 64 ${_script}
                --expect-hash 1700:${CHAOTIX_GOLDEN_WIDE_TITLE} --expect-hash 2800:${CHAOTIX_GOLDEN_WIDE_LEVEL})
    # The widescreen patches must not change the 4:3 image: a 4:3 machine and a
    # widescreen machine run side by side and the centre 320 px must match
    # pixel for pixel (this caught 8 ring columns never being filled).
    add_test(NAME widescreen_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4000 --wide 53 --wide-bottom 16
                --compare-native --min-centre-frames 1000)
    # The margins follow the window, and the player can resize it (or go
    # fullscreen, or change the aspect) while a level is running. The plane
    # ring shift is latched when a level loads and used to be latched from the
    # margin width, so a window widened during a level left that level in 4:3
    # until the next load -- reported as "it goes into 4:3 whenever a level
    # starts" (issue #7). Here the level starts with no margins at all and is
    # widened 600 frames in; the margins must go live straight away.
    add_test(NAME widescreen_follows_a_resize_during_a_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1400
                --stage 600:0:1:0:2:7:0 --wide 0 --wide-at 1200:53)
    set_tests_properties(widescreen_follows_a_resize_during_a_level PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 120[0-9]")

    # Pausing stops the level engine, but the game keeps the level on screen.
    # The margins were dropped eight frames later, so the picture snapped to
    # 4:3 and back every time anyone paused -- the other half of issue #7.
    # One stretch means the margins went live once and stayed live: a pause in
    # the middle would split it in two.
    add_test(NAME widescreen_survives_a_pause
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3400
                --wide 53 --wide-bottom 16 --stage 600:0:1:0:2:7:0
                --press 1400:right:600 --press 2200:start:6 --press 2800:start:6)
    set_tests_properties(widescreen_survives_a_pause PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live for 2[0-9][0-9][0-9] frames in 1 stretches")

    # Finishing a level hands over to the lobby, which runs in the same game
    # mode as a level, so that scene change shows up only in the place and
    # level the engine reads. Without those in the scene identity the margins
    # went on drawing the finished level's ring for 196 frames -- the camera
    # jumping about inside them -- and then flashed 4:3 for four frames when
    # the lobby was finally drawn. The recorded run changes zone at frame 4640.
    add_test(NAME widescreen_lets_go_when_a_level_hands_over
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 5000
                --wide 53 --wide-bottom 16 --trace-wide
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt)
    set_tests_properties(widescreen_lets_go_when_a_level_hands_over PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "WIDE f=464[0-9] active=0 .*zone=7 level=0")

    # WORLD ENTRANCE is widescreen (issue #61; it was kept 4:3 for issues #13
    # and #56). This walk crosses the lobby, takes the catapult and lands in
    # SPEED SLIDER at frame 1989: the margins are live from the lobby's first
    # frame, and the centre is the 4:3 picture on every one of them. Before,
    # with the camera clamped and plane B shifted, the catapult landed four
    # frames early and blocks of the sky were missing inside the 4:3 view.
    add_test(NAME widescreen_lobby_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --compare-native --min-centre-frames 1600)
    set_tests_properties(widescreen_lobby_centre_matches_4_3 PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 5[0-9][0-9].*centre check: 16[0-9][0-9] widescreen frames")
    # The same walk at frame 858: the right margin shows the pillar before the
    # COMBI CATCHER in its own area's colours (orange), a frame before the
    # game loads them; it showed blue-grey (patches::lobby_margins).
    add_test(NAME widescreen_lobby_margins_in_the_next_area_colours
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 860 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --expect-hash 858:5d17e048ee2e9f47)
    # Issue #5: at the lobby's outdoor entrance the camera is at X 0..12, and
    # left of the layout's origin the left margin was black. Plane A has no
    # layout there, but plane B is the outdoor picture (sky, trees, the
    # floor), which the floor's line scroll wraps round anyway: frame 600
    # shows it there, without plane A (0.15.25: 3b3dd53d2b20b6c3, black).
    add_test(NAME widescreen_lobby_entrance_left_of_the_origin
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 601 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --expect-hash 600:7afa144de8e25772)
    set_tests_properties(widescreen_lobby_entrance_left_of_the_origin PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #179: walking right from the entrance, the game moves the camera
    # in RAM during the frame; the lines drawn after that kept the scroll
    # given at VBlank, so the origin taken from RAM was a pixel off and one
    # column of plane A's ring, stale tiles, stood in the left margin as a
    # thin pole from the sky to the floor (0.16.4: 4fb981be4b6c9901). The
    # origin now follows each line's plane A scroll.
    add_test(NAME widescreen_lobby_entrance_no_pole_while_walking
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 651 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --expect-hash 650:42c49da36bdfd651)
    set_tests_properties(widescreen_lobby_entrance_no_pole_while_walking PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # The Combi Catcher scrolls down into a room narrower than the view: the
    # 4:3 centre throughout. Its TIME UP, scaled up past the screen, used to
    # flip a frame late when the SH-2 drew it into margins that show none of
    # its drawing (they show only the planes beside the room, below).
    add_test(NAME widescreen_lobby_combi_catcher_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3300 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:200 --press 1100:left:35 --press 1300:down:10
                --compare-native --min-centre-frames 2700)
    set_tests_properties(widescreen_lobby_margins_in_the_next_area_colours
        widescreen_lobby_combi_catcher_centre_matches_4_3 PROPERTIES TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #5: the Combi Catcher and the stage select room are one 4:3
    # screen wide; their margins were black (issue #61). They now show what is
    # beside the room above the corridor's floor row (patches::kRoomFloorY),
    # as the corridor shows it, and black below but for the pillars beside the
    # room, which carry on down (patches::kRoomPillars): the Combi Catcher on
    # its way down at frame 1450 (0.15.25: 5952215dc9b87c22) and at the bottom
    # of its pit at frame 2000 (0.15.25: f0c67eeaa485eb3c), its traffic-light
    # pillars whole, with nothing of the tiles the ring's last columns keep
    # from elsewhere; the stage select room at its console, frame 1300
    # (0.15.25: 09268a6c7aefb0a4), its doorway pillars and arch posts carried
    # down. The centre checks above cover both rooms.
    set(_combi --stage 300:7:0:0:2:7:0 --press 600:right:200 --press 1100:left:35 --press 1300:down:10)
    add_test(NAME widescreen_lobby_combi_catcher_beside_the_room
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1451 --wide 53 ${_combi}
                --expect-hash 1450:770e2408ca389aa6)
    add_test(NAME widescreen_lobby_combi_catcher_pit_black_below_the_floor
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2001 --wide 53 ${_combi}
                --expect-hash 2000:a55441f5dda159aa)
    add_test(NAME widescreen_lobby_stage_select_room_pillars_carry_down
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1301 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --expect-hash 1300:5e08b71372244684)
    # The pillars' rows are kept as they are drawn on the way in. Entered at a
    # 16 px margin and widened to 53 at frame 1250, with the room scrolled
    # down: the pillar columns the narrow view never drew are black below the
    # floor row, not stale tiles (Codex review).
    add_test(NAME widescreen_lobby_stage_select_room_widened_after_scrolling
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1301 --wide 16 --wide-at 1250:53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --expect-hash 1300:87416a778321aa35)
    set_tests_properties(widescreen_lobby_combi_catcher_beside_the_room
        widescreen_lobby_combi_catcher_pit_black_below_the_floor
        widescreen_lobby_stage_select_room_pillars_carry_down
        widescreen_lobby_stage_select_room_widened_after_scrolling PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME lockstep_lobby_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --lockstep
                --stage 300:7:0:0:2:7:0 --press 600:right:2600)
    set_tests_properties(lockstep_lobby_widescreen PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 2400 frames bit-identical")

    # The final boss, WORLD ENTRANCE level 2 (issues #56, #61): its arena is
    # drawn by the special stage's polygon code, widened as the stage is, so
    # its floor and pillars reach the margins (they stopped at the 4:3 edges,
    # which showed them as stretched bars). Margins live from its first frame.
    add_test(NAME widescreen_final_boss
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --wide 53 --trace-wide
                --level-select --stage 300:7:2:0:4:7:0)
    set_tests_properties(widescreen_final_boss PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "level select: reached scene 0018:0007:0002.*margins live from frame 48[0-9]")
    add_test(NAME lockstep_final_boss_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --lockstep
                --level-select --stage 300:7:2:0:4:7:0
                --press 1600:right:300 --press 1700:c:10 --press 2000:left:200 --press 2300:c:10)
    set_tests_properties(lockstep_final_boss_widescreen PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 2400 frames bit-identical")
    # Issue #5: a piece of red Metal Sonic is a picture in plane A that the
    # boss parks at screen X -128, off the 4:3 screen; the 512 px ring showed
    # it in the left margin while the boss came in on the right (frame 3400;
    # 0.15.24: 188b2ce3ed68c136). It shows in the margins only where it also
    # reaches into the 4:3 picture (vdp_widescreen.the_final_boss_picture_*).
    add_test(NAME widescreen_final_boss_picture_not_round_the_ring
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3401 --wide 53
                --level-select --stage 300:7:2:0:4:7:0 --cheat rings --fuzz 11:1500:7400
                --expect-hash 3400:ad9a32da097069ae)
    set_tests_properties(widescreen_final_boss_picture_not_round_the_ring PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #146: Chaos Forms, a built-in mod. BOTANIC BASE 1, all six Chaos
    # Rings (the cheat), 60 rings put in at frame 800, jump at 900 and again
    # in the air at 912: both characters transform and a ring goes every
    # second (60 at 900, 59 by 1020, 58 by 1080). Off (no --chaos), the same
    # jumps change nothing.
    add_test(NAME chaos_forms_transform_and_cost_a_ring_a_second
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1080 --chaos
                --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
                --poke 800:E009:3C --press 900:c:6 --press 912:c:6
                --peek-every 1080:E008:2)
    set_tests_properties(chaos_forms_transform_and_cost_a_ring_a_second PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1080 E008 003A")
    add_test(NAME chaos_forms_are_off_unless_turned_on
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1080
                --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
                --poke 800:E009:3C --press 900:c:6 --press 912:c:6
                --peek-every 1080:E008:2)
    set_tests_properties(chaos_forms_are_off_unless_turned_on PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1080 E008 003C")
    add_test(NAME lockstep_chaos_forms
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --chaos --lockstep
                --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
                --poke 800:E009:3C --press 900:c:6 --press 912:c:6 --press 960:right:500)
    set_tests_properties(lockstep_chaos_forms PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 1500 frames bit-identical")
    # Issue #146: a transformation asks for one sound effect, the game's own
    # giant ring sound ($46, chaos_forms::kTransformSound), on the frame of
    # the second press (913), and only then; with the mod off, none. It plays
    # rising: by frame 916 its FM5 and FM6 tracks (Z80 $1EE0, $1F10) read the
    # form's copy of the ring sound's track ($C200 on) instead of $E6F5 on.
    add_test(NAME chaos_forms_transformation_sound
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1080 --chaos --sound-log
                --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
                --poke 800:E009:3C --press 900:c:6 --press 912:c:6
                --peek-z80-every 916:1EE0:6 --peek-z80-every 916:1F10:6)
    set_tests_properties(chaos_forms_transformation_sound PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "sound 913 46.*peek-z80 916 1EE0 80050106C200.peek-z80 916 1F10 80060106C200"
        FAIL_REGULAR_EXPRESSION "sound [0-9]+ 46.*sound [0-9]+ 46")
    # The giant ring sound itself is unchanged with the mod on (no form): its
    # FM6 track reads the ROM's ($E6FB two frames in).
    add_test(NAME chaos_forms_giant_ring_sound_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 970 --chaos
                --level-select --stage 300:0:1:0:2:7:0 --sound 960:46 --peek-z80-every 962:1F10:6)
    set_tests_properties(chaos_forms_giant_ring_sound_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek-z80 962 1F10 800601FBE600")
    # Nor in a form (Codex review): a giant ring sound asked for at 1100,
    # well after the transformation, reads the ROM's track.
    add_test(NAME chaos_forms_giant_ring_sound_unchanged_in_a_form
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1110 --chaos
                --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
                --poke 800:E009:3C --press 900:c:6 --press 912:c:6
                --sound 1100:46 --peek-z80-every 1102:1F10:6 --peek-every 1102:ADFA:2)
    set_tests_properties(chaos_forms_giant_ring_sound_unchanged_in_a_form PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek-z80 1102 1F10 800601FBE600.peek 1102 ADFA 7[0-9A-F]+")
    add_test(NAME chaos_forms_off_no_transformation_sound
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1080 --sound-log
                --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
                --poke 800:E009:3C --press 900:c:6 --press 912:c:6)
    set_tests_properties(chaos_forms_off_no_transformation_sound PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "sound 902 5F"
        FAIL_REGULAR_EXPRESSION "sound [0-9]+ 46")
    # Issue #146: monitors taken in a form change no music. After the
    # transformation both characters are put above the two monitors at
    # X 590 and 5AE of BOTANIC BASE 1 (first on the ledge beside them, so
    # that they are loaded), the monitors made invincibility (0C) and speed
    # shoes (04), and the two fall onto them at 1051 (both break, the
    # partner's timers gain the monitors' $4B0: 843B). In a form neither
    # the invincibility music ($12) is asked for nor the driver's music sped
    # up (Z80 $3F to $B0); with the mod off the same monitors do both
    # (their slots differ: the form's stars take some).
    set(_chaos_monitors --level-select --stage 300:0:1:0:2:7:0 --cheat chaosrings
        --poke 800:E009:3C --press 900:c:6 --press 912:c:6
        --poke 940:AD50:05 --poke 940:AD51:40 --poke 940:AD54:08 --poke 940:AD55:00
        --poke 940:AE10:05 --poke 940:AE11:20 --poke 940:AE14:08 --poke 940:AE15:00
        --poke 1025:AD50:05 --poke 1025:AD51:90 --poke 1025:AD54:08 --poke 1025:AD55:00
        --poke 1025:AE10:05 --poke 1025:AE11:B0 --poke 1025:AE14:08 --poke 1025:AE15:00)
    add_test(NAME chaos_forms_monitors_keep_the_music
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1100 --chaos ${_chaos_monitors}
                --poke 1020:B6B7:0C --poke 1020:B837:04
                --sound-log --peek-z80-every 1:3F:1 --peek-every 1051:AEBA:4)
    set_tests_properties(chaos_forms_monitors_keep_the_music PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1051 AEBA 843B843B.*sound 1051 2E"
        FAIL_REGULAR_EXPRESSION "sound [0-9]+ 12|003F B0")
    add_test(NAME chaos_forms_off_monitors_change_the_music
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1100 ${_chaos_monitors}
                --poke 1005:B777:0C --poke 1005:B5B7:04
                --sound-log --peek-z80-every 1048:3F:1)
    set_tests_properties(chaos_forms_off_monitors_change_the_music PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek-z80 1048 003F B0.*sound 1048 12")
    add_test(NAME lockstep_chaos_forms_monitors
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1100 --chaos --lockstep ${_chaos_monitors}
                --poke 1020:B6B7:0C --poke 1020:B837:04)
    set_tests_properties(lockstep_chaos_forms_monitors PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 1100 frames bit-identical")
    # Issue #147: AMAZING ARENA 5's boss, widescreen. The goal is reached with
    # the lights on (FFC21D bit 5; the switch is somewhere in the level) by
    # putting both characters by the goal (player $FFAD48, partner $FFAE08,
    # +8 X, +C Y). The boss closes the 32X clip into a letterbox for its
    # entrance; widened, it showed a sprite the letterbox hides, the SH-2
    # hung drawing it, and nothing moved again. The boss ($FF8040, +$24) is
    # at its fight's step $0210 by frame 3200, as in 4:3.
    add_test(NAME widescreen_amazing_arena_boss_fights
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --wide 53
                --level-select --stage 300:2:5:0:2:7:0
                --poke 1500:C21D:20
                --poke 1500:AD50:0E --poke 1500:AD51:80 --poke 1500:AD54:01 --poke 1500:AD55:00
                --poke 1500:AE10:0E --poke 1500:AE11:60 --poke 1500:AE14:01 --poke 1500:AE15:00
                --peek-every 3200:8064:2)
    set_tests_properties(widescreen_amazing_arena_boss_fights PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 3200 8064 0210")
    # Issue #5: TECHNO TOWER 5's boss. Both characters are put by the arena's
    # trigger (object 0x274 at X 0xA80, Y 0x290 in the level's layout), which
    # flies them to the arena. The arena sends the whole screen as its 32X
    # rectangle every frame, which set the native clip back mid-frame: the
    # boss stopped at the 4:3 edges, and with the HUD at the picture's edge
    # SCORE, TIME and RINGS (from x -21) were not drawn at all. The boss's
    # sparks are polygons clipped to the floor (row 207), not the screen's
    # rectangle, and stopped at the 4:3 edges too. Frames 2450 (the boss
    # wholly past the right edge), 2684 (a spark crossing the left one) and
    # 3100 (the boss past the left edge); 0.18.2: 0b3756c9f571b6ed,
    # 1627628b40a39e0b, fd3eabaa8dbef0ee. The 4:3 run is unchanged.
    set(_tt5_boss --level-select --stage 300:3:5:0:2:7:0
        --poke 1000:AED0:0A --poke 1000:AED1:60 --poke 1000:AED4:02 --poke 1000:AED5:60
        --poke 1000:AF90:0A --poke 1000:AF91:50 --poke 1000:AF94:02 --poke 1000:AF95:60)
    add_test(NAME widescreen_techno_tower_boss_and_hud_past_the_4_3_edges
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3101 --wide 53 --hud-edges ${_tt5_boss}
                --expect-hash 2450:ae34b58fc3045421 --expect-hash 2684:3434666e25259639
                --expect-hash 3100:8dfb756999c8514c)
    set_tests_properties(widescreen_techno_tower_boss_and_hud_past_the_4_3_edges PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "frame 3100 image hash [0-9a-f]+ matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME lockstep_widescreen_techno_tower_boss
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3700 --wide 53 --wide-bottom 16 --hud-edges
                --lockstep ${_tt5_boss})
    set_tests_properties(lockstep_widescreen_techno_tower_boss PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 3700 frames bit-identical")
    # Issue #5: AMAZING ARENA's clock hands are polygons, clipped by the
    # SH-2's rasterizer to the 4:3 screen; a clock in the margins had none
    # (frame 1220, the clock wholly in the right margin; 0.15.24:
    # 0074fae88c96ca3b). The host draws the margin part of each polygon; the
    # game's own drawing, and so the 4:3 picture, is untouched.
    set(_arena_clock --level-select --stage 300:2:1:0:2:7:0 --press 750:right:330 --press 1100:left:200)
    add_test(NAME widescreen_amazing_arena_clock_hands_in_the_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1221 --wide 53 ${_arena_clock}
                --expect-hash 1220:b3ce6bece8551bba)
    set_tests_properties(widescreen_amazing_arena_clock_hands_in_the_margins PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME widescreen_amazing_arena_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1600 --wide 53 --compare-native
                --min-centre-frames 1000 ${_arena_clock})
    set_tests_properties(widescreen_amazing_arena_centre_matches_4_3 PROPERTIES TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "MISMATCH")
    add_test(NAME lockstep_widescreen_amazing_arena_polygons
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1600 --wide 53 --lockstep ${_arena_clock})
    set_tests_properties(lockstep_widescreen_amazing_arena_polygons PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 1600 frames bit-identical")
    # The same, with widescreen turned off (frame 2391) while the letterbox is
    # closed: putting the 4:3 rectangle back keeps the game's bounds too.
    add_test(NAME widescreen_off_during_amazing_arena_letterbox
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --wide 53 --wide-at 2391:0
                --level-select --stage 300:2:5:0:2:7:0
                --poke 1500:C21D:20
                --poke 1500:AD50:0E --poke 1500:AD51:80 --poke 1500:AD54:01 --poke 1500:AD55:00
                --poke 1500:AE10:0E --poke 1500:AE11:60 --poke 1500:AE14:01 --poke 1500:AE15:00
                --peek-every 3200:8064:2)
    set_tests_properties(widescreen_off_during_amazing_arena_letterbox PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 3200 8064 0210")
    # Issue #5: the ending's white scenes (levels 3-6) were kept 4:3 (issue
    # #61): widened, their left margin was black, left of the layout's
    # origin. Their planes are empty and the 32X clears its whole screen to
    # white every frame, so the margins are the game's own white, with the
    # characters in the middle as in 4:3 (frame 1200; 0.15.25:
    # 3d628471428875a9, pillarboxed). The 4:3 picture and the 68K work RAM
    # are the 4:3 run's on every frame, and no sprite reaches the margins.
    add_test(NAME widescreen_ending_white_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1201 --wide 53 --trace-wide
                --level-select --stage 300:7:4:0:4:7:0 --expect-hash 1200:351713a2b672f17d)
    set_tests_properties(widescreen_ending_white_margins PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "level select: reached scene 0018:0007:0004.*margins live from frame 40[0-9].*matches golden"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    foreach(_ending 3 5 6)
        add_test(NAME widescreen_ending_${_ending}_centre_and_ram_match_4_3
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --wide 53 --compare-ram
                    --min-centre-frames 2500 --stage 300:7:${_ending}:0:2:7:0)
        set_tests_properties(widescreen_ending_${_ending}_centre_and_ram_match_4_3 PROPERTIES TIMEOUT 900
            PASS_REGULAR_EXPRESSION "centre check: 2[5-9][0-9][0-9] widescreen frames with a 4:3 identical centre.*RAM check: work RAM identical to 4:3 on 3000 frames")
    endforeach()
    add_test(NAME lockstep_ending_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --lockstep
                --stage 300:7:4:0:2:7:0)
    set_tests_properties(lockstep_ending_widescreen PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 2400 frames bit-identical")

    # MARINA MADNESS's clouds and sea are four screen-fixed 32X objects, each
    # two copies of one picture that cover only the 4:3 screen (issue #36:
    # the band stopped at the 4:3 edges). Widened, more copies at the game's
    # own spacing must be on the command list for both margins: the clouds
    # (2 x 96 px apart) and the sea below them (2 x 80 px) ...
    add_test(NAME widescreen_marina_madness_backdrop_fills_the_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 901 --wide 53
                --stage 300:4:1:0:2:7:0 --sprites-log 900)
    set_tests_properties(widescreen_marina_madness_backdrop_fills_the_margins PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "bank  34 frame   0 x  448 y   90[^
]*
 *[0-9]+ bank  34 frame   0 x -128 y   90.*bank  34 frame   3 x  400 y  159[^
]*
 *[0-9]+ bank  34 frame   3 x  -80 y  159")
    # ... and the interpreter and the recompiled code must add them alike.
    add_test(NAME lockstep_widescreen_marina_madness
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --wide 53 --lockstep
                --stage 300:4:2:2:2:7:0 --fuzz 36:700:2000)
    set_tests_properties(lockstep_widescreen_marina_madness PROPERTIES TIMEOUT 900)

    # The HUD at the picture's edge (issue #28) patches the SH-2 boot code;
    # the interpreter and the recompiled code must still agree.
    add_test(NAME lockstep_widescreen_hud_at_the_edge
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1800 --wide 53 --hud-edges --lockstep
                --stage 300:0:1:0:2:7:0 --press 1300:right:400)
    set_tests_properties(lockstep_widescreen_hud_at_the_edge PROPERTIES TIMEOUT 900)
    # The way into the special stage (issue #91): the white flash and the
    # starfield fading in, 38 frames before the stage widens itself, were 4:3
    # with black bars. Played in: the recorded run with 50 rings at the goal
    # (poked at frame 3100) and its input after the goal changed to jump into
    # the giant ring. From the stage select too. The hashes are a frame of
    # each, the flash and the starfield, with the margins filled.
    add_test(NAME widescreen_the_way_into_the_special_stage
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4160 --wide 53 --wide-bottom 16
                --poke 3100:E009:32 --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run_giant_ring.txt
                --expect-hash 4130:ea617ec8fb229343 --expect-hash 4148:5f9825b24b854eaf)
    set_tests_properties(widescreen_the_way_into_the_special_stage PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "the way into the special stage wide from frame 4114 for 38 frames"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME widescreen_the_way_into_the_special_stage_from_the_stage_select
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 500 --wide 53 --wide-bottom 16
                --level-select --stage 300:10:0:0:2:7:0)
    set_tests_properties(widescreen_the_way_into_the_special_stage_from_the_stage_select PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 419.*the way into the special stage wide from frame 381 for 38 frames")

    # At the start of a level the 68K draws the HUD itself as it flies in, as
    # three 32X objects, and the SH-2's HUD takes over only when the clock
    # starts. Landing in SPEED SLIDER (the lobby walk above), the fly-in came
    # to rest at its 4:3 place, X 32, for twenty frames and then jumped to the
    # edge (issue #92). It must already be at the edge, X 32 - 53: SCORE
    # (bank 19 frame 37) at frame 2438, before the clock starts at 2442.
    add_test(NAME widescreen_hud_flies_in_to_the_edge
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2439 --wide 53 --wide-bottom 16 --hud-edges
                --stage 300:7:0:0:2:7:0 --press 600:right:2600 --sprites-log 2438)
    set_tests_properties(widescreen_hud_flies_in_to_the_edge PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "bank  19 frame  37 x  -21 y   16")
    # Issue #5: the title card's black bar is a polygon whose rows start at
    # the screen's left edge. A fill from a line's first column cleared the
    # margins of that line with its colour, so the bar painted a black box
    # in the right margin and the whole left margin, which went away at
    # once when the bar left the 4:3 picture (0.15.24 frames 2420 and 2438:
    # 499728ea93a27f96, 79c860083781fe1e). Now only a fill covering the
    # whole line clears the margins, and the bar slides on through the left
    # margin (its part there drawn by the host as for any polygon). Frame 2420
    # also has the act's plaque in the right margin, which the game has
    # already deleted (the next test; 0.15.27: 395533abfe231660).
    add_test(NAME widescreen_title_card_slides_into_the_margin
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2439 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600
                --expect-hash 2420:144262a5ccfde4c7 --expect-hash 2438:bc6eca0056271667)
    set_tests_properties(widescreen_title_card_slides_into_the_margin PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #5: the game deletes the card's pieces on a timer, not when they
    # have left the screen, so in a widened level they vanished in the
    # margins: the act's plaque whole from the right one (frame 2430), the
    # box's last strip from the left one (2442; on 0.15.27 drawn in the
    # level's colours, 0.15.27 hashes caaff57ef30f8e83, 5c583e2916b5d05a).
    # The host carries them on at their last step (runtime/card_exit.h) until
    # they are off the widened screen: at 2444 nothing is left (the hash is
    # 0.15.27's). MARINA MADNESS at 64 px: the box's strip at 799 and 801,
    # gone at 803 (0.15.27: 31c68643ab368dd3, 3641e66ba341096e). Since issue
    # #136 the level's camera starts inside the widened bounds instead of
    # jumping from 0 to 64 at frame 544, under the card: the card is laid out
    # as at 4:3 (on 0.18.0 its pieces were 64 px to the left), so the box's
    # strip is at 799 (0.18.0: d07637f5793c4ac8) and gone from 801.
    add_test(NAME widescreen_title_card_leaves_the_margin
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2445 --wide 53
                --stage 300:7:0:0:2:7:0 --press 600:right:2600
                --expect-hash 2430:8e6b5b6b5dd10061 --expect-hash 2442:013de96f03aeca8a
                --expect-hash 2444:0b26e88913036660)
    set_tests_properties(widescreen_title_card_leaves_the_margin PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME widescreen_title_card_leaves_the_margin_64
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 804 --wide 64 --stage 300:4:1:0:2:7:0
                --expect-hash 799:4409d9ab07c9ea8c --expect-hash 801:47fddf2e6c110636
                --expect-hash 803:3c1933ff7f3624c2)
    set_tests_properties(widescreen_title_card_leaves_the_margin_64 PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #180: the opening (the title's game mode $08) in widescreen. Its
    # 32X sprites and polygons are clipped to the 4:3 screen by the game; the
    # host draws each call again with the clip widened and keeps what lies in
    # the margins (runtime/attract_wide.h). The searchlight beams (520), the
    # fireball (920), the city (1100, 1180 with the beams), the city
    # shrinking onto the road (1252), the hand (1440) and the logo zooming in
    # (1470). 0.16.4's hashes at 53 px: 3962c3d421f0c880, 7c5203c582b86ad5,
    # 2db468da44805776, b562c33d890e7a5c, 88e1232f9290f9ec, 6c3ca507990b3dca,
    # 9bab3e0b589bbf26; the settled title (1700) is unchanged.
    add_test(NAME widescreen_attract_goes_on_into_the_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1701 --wide 53
                --expect-hash 520:2a2268eadbc8bb3a --expect-hash 920:5e7abf5e89916b18
                --expect-hash 1100:a1a1fbef0f029e6e --expect-hash 1180:03083c5f4d2e04ec
                --expect-hash 1252:9e88822382171a12 --expect-hash 1440:f220efd699ca620c
                --expect-hash 1470:4a284bf5f41a9dbd --expect-hash 1700:0aa5a7407a09a598)
    # At the widest margin (0.16.4: 33ae528dc5f0247e, f7cd2f44e89df19d,
    # 35d1e7a0ef2add5e, 64861d1cfb360f88).
    add_test(NAME widescreen_attract_goes_on_into_the_margins_80
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1471 --wide 80
                --expect-hash 520:8e790328e9fd36e0 --expect-hash 920:36469cfe8d3bf375
                --expect-hash 1252:7edd5b555de4116c --expect-hash 1470:6803e0c56b035d43)
    # In 4:3 nothing changes: 0.16.4's hashes.
    add_test(NAME attract_4_3_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1471
                --expect-hash 520:eb52ad339f4b85be --expect-hash 920:fd3ec29a1bd7321d
                --expect-hash 1100:fdf3b53b8c0beb8c --expect-hash 1252:5843b81385abd73e
                --expect-hash 1470:2e71b2eec2bff82c)
    set_tests_properties(widescreen_attract_goes_on_into_the_margins widescreen_attract_goes_on_into_the_margins_80
        attract_4_3_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #180, the SEGA logo (game mode $00) before the opening: the logo
    # is a 32X sprite that reaches past the 4:3 edges as it flies in (90, the
    # TM) and as it zooms in (362, 370; 376 and 380 are already the title's
    # mode); the host draws that part into the margins as the opening's. The
    # starfield (200) lies wholly inside the 4:3 screen: its margins stay
    # black, the hash 0.17.2's. 0.17.2 at 53 px: b41fd7dabf10e372,
    # c2ebd4412dab59f3, 6ae0e67bbcad8eb7, d5c0c2ab4381a4c3, 8dedc9c0d9989a83.
    add_test(NAME widescreen_sega_logo_goes_on_into_the_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 381 --wide 53
                --expect-hash 90:b55731e2b86b1a7f --expect-hash 200:34e26615bf480b20
                --expect-hash 362:a787cfea566d5b13 --expect-hash 370:a6e0f1d05ef8292f
                --expect-hash 376:9d28e24d892e6f8b --expect-hash 380:185c851e0834a28a)
    # At the widest margin (0.17.2: 571a87f6100e8ce0, d5f80d1ad881a7c3).
    add_test(NAME widescreen_sega_logo_goes_on_into_the_margins_80
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 371 --wide 80
                --expect-hash 90:c237680de008b25b --expect-hash 200:c463143a4f7e3006
                --expect-hash 370:1b159832b485c483)
    # In 4:3 nothing changes: 0.17.2's hashes.
    add_test(NAME sega_logo_4_3_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 381
                --expect-hash 90:39f95dfd85f9eda0 --expect-hash 200:863fe7a4de58b8c6
                --expect-hash 362:aef69c0809b1f4ff --expect-hash 370:0c04297eaee262c3
                --expect-hash 380:febd867c854a9783)
    set_tests_properties(widescreen_sega_logo_goes_on_into_the_margins widescreen_sega_logo_goes_on_into_the_margins_80
        sega_logo_4_3_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # The game runs as in 4:3 through the whole opening and title: the 68K
    # work RAM is the 4:3 run's on every frame up to the attract demo (a
    # level from 2024, whose RAM differs widened in any case, issue #7)...
    add_test(NAME widescreen_attract_ram_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2020 --wide 53 --compare-ram)
    set_tests_properties(widescreen_attract_ram_matches_4_3 PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "RAM check: work RAM identical to 4:3 on 2020 frames" FAIL_REGULAR_EXPRESSION "MISMATCH")
    # ... and the interpreter and the recompiled code agree through it and
    # into the demo.
    add_test(NAME lockstep_widescreen_attract
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2800 --wide 53 --lockstep)
    set_tests_properties(lockstep_widescreen_attract PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "lockstep: 2800 frames bit-identical")
    # Issue #5: INTRODUCTION's Eggman scene (place 6, level 0) is widened. It
    # was kept 4:3: Eggman walks off to the left, and the game puts him down
    # in his standing pose 49 px left of the 4:3 screen (his world X past
    # 0xBD0, $8A6EAC), where he stayed in the margin for the whole scene.
    # The host carries his walk on in the margins until he is off the
    # widened screen (runtime/intro_exit.h). The stage request below and
    # story mode (DATA LOAD > NEW, game mode 0x58) both reach the scene;
    # Eggman is put down at 2404 and 3633. 2404, 2408: still walking in the
    # left margin; 2416, 2600: gone, the margins showing the level. On 0.16.0
    # these frames were 4:3 with black bars (856576e953acb8a6,
    # 2c03a296ab97120f, b4437c7120026343, 1b45ee0c4c33312e; story mode
    # 4c265321dfc7fca2, b77bfc6a84a01082, fdf3efad1bc6596e, 851019c8d96ea7e0).
    set(_intro_walk --stage 600:6:0:0:2:7:0 --press 1400:right:3600)
    foreach(_f RANGE 1440 3720 120)
        list(APPEND _intro_walk --press ${_f}:c:14)
    endforeach()
    set(_intro_story --press 1750:start:5 --press 1950:start:5 --press 2300:start:5 --press 2400:right:500
                     --press 2920:down:80 --press 2940:c:4 --press 2960:c:4 --press 2980:c:4 --press 3010:right:3000)
    foreach(_f 2440 2560 2680 2800)
        list(APPEND _intro_story --press ${_f}:c:14)
    endforeach()
    foreach(_f RANGE 3140 5000 120)
        list(APPEND _intro_story --press ${_f}:c:14)
    endforeach()
    add_test(NAME widescreen_intro_eggman_walks_off
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2601 --wide 53 ${_intro_walk}
                --expect-hash 2404:274a702cfbe56583 --expect-hash 2408:7917d211d6be730e
                --expect-hash 2416:57c998714ecb91a7 --expect-hash 2600:c09e284597af315a)
    set_tests_properties(widescreen_intro_eggman_walks_off PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden.*Eggman's walk carried on in the margins for 10 pictures"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME widescreen_intro_story_eggman_walks_off
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3901 --wide 53 ${_intro_story}
                --expect-hash 3633:954521a1935ff5ab --expect-hash 3637:00fca38fefa0dbbd
                --expect-hash 3645:77a872a8c195cc8e --expect-hash 3900:2c11c078ef322148)
    set_tests_properties(widescreen_intro_story_eggman_walks_off PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # In 4:3 the scene is as it was (0.16.0's hashes).
    add_test(NAME intro_eggman_scene_4_3_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2601 ${_intro_walk}
                --expect-hash 2404:07ea346c89cda6db --expect-hash 2408:33f51d5608628754
                --expect-hash 2416:14946f9ec3d2ec51 --expect-hash 2600:cafccf7cb48d6321)
    set_tests_properties(intro_eggman_scene_4_3_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # Issue #5: as Espio breaks out of his capsule the screen flashes white
    # for a picture, twice: one 32X polygon with the screen's corners
    # (patches::is_screen_flash). It reached the margins by one column, so
    # the widened screen showed a white 4:3 square in the level. It now
    # covers the whole widened screen: 2729 and 2733 (0.16.1: 49e6dcb989b9851e,
    # 1d5b48f762a94733); the pictures either side are 0.16.1's. Story mode
    # at 3957 and 3961 (0.16.1: 02d9e7703bc37917, 54b157bbd9b45e5c); 80 px
    # with 16 rows below at 2737 and 2741, the rows below white too (0.16.1:
    # a06ce3515017a4ca, bd53374c8a14b2f5). In 4:3 it is as it was.
    add_test(NAME widescreen_intro_capsule_flash_fills_the_screen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2735 --wide 53 ${_intro_walk}
                --expect-hash 2728:24edccb4c78f7313 --expect-hash 2729:f3903988fbe18f09
                --expect-hash 2730:d96f25d227b56718 --expect-hash 2733:85c2f8dde27a9938
                --expect-hash 2734:e9903ce820079201)
    set_tests_properties(widescreen_intro_capsule_flash_fills_the_screen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME widescreen_intro_story_capsule_flash_fills_the_screen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3962 --wide 53 ${_intro_story}
                --expect-hash 3957:3313be7227825648 --expect-hash 3961:475577843db13daf)
    set_tests_properties(widescreen_intro_story_capsule_flash_fills_the_screen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME widescreen_intro_capsule_flash_fills_the_screen_80
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2742 --wide 80 --wide-bottom 16 ${_intro_walk}
                --expect-hash 2737:b149107ef219edf6 --expect-hash 2741:a72924fc3b939b25)
    set_tests_properties(widescreen_intro_capsule_flash_fills_the_screen_80 PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME intro_capsule_flash_4_3_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2862 ${_intro_walk}
                --expect-hash 2857:690173d07f504260 --expect-hash 2861:2ae714125535e78f)
    set_tests_properties(intro_capsule_flash_4_3_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # The whole scene widened, to the next level's start: the interpreter and
    # the recompiled code agree on every frame.
    add_test(NAME lockstep_widescreen_intro_eggman_scene
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3900 --wide 53 --lockstep ${_intro_walk})
    set_tests_properties(lockstep_widescreen_intro_eggman_scene PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 3900 frames bit-identical")
    add_test(NAME lockstep_widescreen_hud_flies_in
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2460 --wide 53 --wide-bottom 16 --hud-edges --lockstep
                --stage 300:7:0:0:2:7:0 --press 600:right:2600)
    set_tests_properties(lockstep_widescreen_hud_flies_in PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 2460 frames bit-identical")

    # Issue #136: SMOOTH START in WORLD ENTRANCE. The finished-run recording
    # comes back to the lobby with one character (player and partner the
    # same): it falls from the sky, growing, and is put down 30 px lower at
    # full size on frame 4864. The picture before it also holds its draws at
    # Y 512 (scale 0x10), which 0.16.2 glided from: the character went off
    # the bottom of the screen for a quarter second (0.16.2: 4870
    # 3c1420d0bd409f3b, 4876 f3b6eae4821c6e4a). It now glides down from
    # where it was last on screen. The level's two glides are as they were
    # (one comes mid-circle: the two characters share a colour, so a picture
    # can take one for the other). Off, the frames are 0.16.2's. The two-character entrance (the whirlwind, as in
    # a level) already glided: its frames are 0.16.2's too.
    # After 0.16.4 the lone character keeps the size it was drawn falling
    # (0xE6) and grows smaller to its own on the way, as in ISOLATED ISLAND
    # below (0.16.4: 4864 b848833d21b9a5c9, 4870 82a25106d82cc528, 4876
    # d8bf1dde36056d6b).
    set(_we_return --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt)
    add_test(NAME smooth_start_world_entrance_alone_glides_down
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4877 --start-glide ${_we_return}
                --expect-hash 4864:5248f3a01fd46d0c --expect-hash 4870:ffb7282722cb8737
                --expect-hash 4876:35d2f4f2dc825eaf)
    add_test(NAME smooth_start_world_entrance_alone_glides_down_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4877 --start-glide --wide 53 ${_we_return}
                --expect-hash 4864:5248f3a01fd46d0c --expect-hash 4870:ffb7282722cb8737
                --expect-hash 4876:35d2f4f2dc825eaf)
    set_tests_properties(smooth_start_world_entrance_alone_glides_down
        smooth_start_world_entrance_alone_glides_down_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden.*start glide: 3 glide\\(s\\)"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME smooth_start_off_world_entrance_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4877 ${_we_return}
                --expect-hash 4864:fd206f94373138e8 --expect-hash 4870:ca74e86efc207540
                --expect-hash 4876:6270d9201ea48187)
    set_tests_properties(smooth_start_off_world_entrance_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH|start glide")
    add_test(NAME smooth_start_world_entrance_whirlwind
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 597 --start-glide --stage 300:7:0:0:2:7:0
                --expect-hash 586:f8a9c6d8cbf02039 --expect-hash 590:58bff92403adfd0a
                --expect-hash 596:55e142002af86ec1)
    set_tests_properties(smooth_start_world_entrance_whirlwind PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden.*start glide: 2 glide\\(s\\)"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME lockstep_smooth_start_world_entrance
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4900 --lockstep --start-glide ${_we_return})
    set_tests_properties(lockstep_smooth_start_world_entrance PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 4900 frames bit-identical.*start glide: 3 glide\\(s\\), 45 pictures composed")

    # Issue #136 on 0.16.4: ISOLATED ISLAND, as a new game (and ZONE TOUR)
    # starts it. Knuckles falls into the level as a ball drawn larger than
    # life (scale 0xA4 to 0xB0, X 160) and is put down 57 px lower at full
    # size on frame 546 (547 widened). 0.16.4 started the glide at his own
    # size: the ball lost a third of its width in one picture (0.16.4: 546
    # 12bde4d9b68dfe65, 550 718b85462b95ab4e, 554 11283b3b64d85439; widened
    # 547 4ee3f5500bef0a4d, 550 9c18bff6b1d562cf, 554 f84decf7f3248aee). He
    # now keeps the size he was falling at and goes on falling. Off, the
    # frames are 0.16.4's.
    add_test(NAME smooth_start_isolated_island_falls_into_place
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 561 --start-glide --zone-tour 0
                --expect-hash 546:09f4db3b41c84733 --expect-hash 550:271d3ac4cd9ad933
                --expect-hash 554:115ace73d0f8a0d7 --expect-hash 560:5d7344b9f7571d66)
    add_test(NAME smooth_start_isolated_island_falls_into_place_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 561 --start-glide --wide 53 --zone-tour 0
                --expect-hash 547:d4ad5247c17fbefb --expect-hash 550:91d8fd175b756663
                --expect-hash 554:20e492e80f3b721d --expect-hash 560:641661aad69e5e42)
    set_tests_properties(smooth_start_isolated_island_falls_into_place
        smooth_start_isolated_island_falls_into_place_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden.*start glide: 1 glide\\(s\\)"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME smooth_start_off_isolated_island_unchanged
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 561 --zone-tour 0
                --expect-hash 546:08b3e00b959baacb --expect-hash 550:ae15437a8a67dd78
                --expect-hash 554:b73d9e3bf831a3f4 --expect-hash 560:be4b1d21b28245c9)
    set_tests_properties(smooth_start_off_isolated_island_unchanged PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH|start glide")
    add_test(NAME lockstep_smooth_start_isolated_island
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 600 --lockstep --start-glide --zone-tour 0)
    set_tests_properties(lockstep_smooth_start_isolated_island PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 600 frames bit-identical.*start glide: 1 glide\\(s\\), 15 pictures composed")

    # Issue #136 on 0.18.0: ISOLATED ISLAND as a new game from DATA LOAD
    # (title, DATA LOAD, an empty slot), widened 61 px (the reporter's
    # window). The level put its camera at X 0, the level's left edge, and the
    # widened clamp (kCamClampMin), first run when the level engine starts
    # (frame 2443), moved it to 61 in one frame. The ball's object followed it
    # a frame later, and its screen X, worked out in between, put the ball
    # 61 px to the left for four pictures (0.18.0: frame 2442 camera 0000,
    # 2446 865aa6b7d1bf0411), with SMOOTH START on or off. The camera now
    # starts inside the widened bounds (kCamStart, runtime/patches.h), so it
    # never jumps. Against 0.18.0 only the pictures of frames 2446 to 2449
    # differ. ZONE TOUR loads the level a frame apart and never had it.
    set(_island_from_data_load --wide 61 --press 1750:start:5 --press 1950:start:5 --press 2300:start:5)
    add_test(NAME widescreen_isolated_island_camera_starts_inside
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2443 ${_island_from_data_load}
                --peek-every 2442:DFE8:2)
    set_tests_properties(widescreen_isolated_island_camera_starts_inside PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 2442 DFE8 003D")
    add_test(NAME widescreen_isolated_island_ball_stays_put
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2451 ${_island_from_data_load}
                --expect-hash 2444:76cf0910d11a656f --expect-hash 2446:82a1a00b13136509
                --expect-hash 2450:a74c2b33d7db4acd)
    add_test(NAME widescreen_isolated_island_ball_stays_put_smooth_start
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2451 ${_island_from_data_load} --start-glide
                --expect-hash 2444:76cf0910d11a656f --expect-hash 2446:82a1a00b13136509
                --expect-hash 2450:a74c2b33d7db4acd)
    set_tests_properties(widescreen_isolated_island_ball_stays_put
        widescreen_isolated_island_ball_stays_put_smooth_start PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME lockstep_widescreen_isolated_island_from_data_load
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2700 --lockstep --start-glide ${_island_from_data_load})
    set_tests_properties(lockstep_widescreen_isolated_island_from_data_load PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "lockstep: 2700 frames bit-identical")

    # Issue #5 on 0.17.1: GROW near ISOLATED ISLAND's holograms. TRAINING 4
    # (Knuckles and Vector), random play, GROW put on at frame 1500: the
    # player's size timer ($FFAE00, +$38 of his data at $FFADC8, which the
    # monitor at $890324 raises by 1200 frames) set to 4096, and he is drawn
    # scaled 0x80. The projectors' holograms are the
    # characters' own graphics in their colours: SMOOTH START took one for
    # the player put down, and drew the giant player and the hologram away
    # from where the game has them (0.17.1: 2068 c597086e07005e3b, 4:3;
    # 2962 7b945b21a89a1e39, 53 px; 103 and 67 glides by then). Now
    # only the level's start glides, and the frames are the game's own:
    # the same hashes with SMOOTH START off.
    set(_grow_hologram --stage 300:5:4:0:2:4:0 --fuzz 4:700:6000 --poke 1500:AE00:10 --poke 1500:AE01:00)
    add_test(NAME smooth_start_grow_hologram
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2069 --start-glide ${_grow_hologram}
                --expect-hash 2068:fe8916811588b28a)
    add_test(NAME smooth_start_grow_hologram_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2963 --start-glide --wide 53 ${_grow_hologram}
                --expect-hash 2962:6180397646aa4715)
    set_tests_properties(smooth_start_grow_hologram smooth_start_grow_hologram_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden.*start glide: 2 glide\\(s\\)"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME smooth_start_off_grow_hologram
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2069 ${_grow_hologram} --expect-hash 2068:fe8916811588b28a)
    add_test(NAME smooth_start_off_grow_hologram_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2963 --wide 53 ${_grow_hologram}
                --expect-hash 2962:6180397646aa4715)
    set_tests_properties(smooth_start_off_grow_hologram smooth_start_off_grow_hologram_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH|start glide")

    # Knuckles glides right in BOTANIC BASE 1, then turns round by pressing
    # left with right still held, as a keyboard lets anyone do. The game sees
    # both and ends the glide, dropping him (issue #93). With the frontend's
    # rule the newer direction wins, so the run must match, frame for frame,
    # the same turn made by letting right go first (the hash, frame 1600).
    add_test(NAME a_glide_turns_with_both_directions_held
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1601 --stage 600:0:1:0:2:7:0 --clean-opposites
                --press 1400:right:300 --press 1500:c:6 --press 1516:c:140 --press 1560:left:60
                --expect-hash 1600:2da821568e3187d7)
    set_tests_properties(a_glide_turns_with_both_directions_held PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")

    # The special stage is drawn by its own SH-2 polygon code, not the level
    # engine, and stayed 4:3 (issue #18). Its tube is now projected further
    # right and moved back by the host (see patches.h). The patched code must
    # run the same in the interpreter and the recompiled machine; the margins
    # must go live as the stage starts (the stage select starts it at once,
    # its rectangle is set about 40 frames later); and the stage's own picture
    # must match a 4:3 machine's, give or take pixels along polygon edges.
    add_test(NAME lockstep_special_stage_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1600 --wide 53 --lockstep
                --stage 300:10:0:0:2:7:0 --press 1100:left:120)
    add_test(NAME special_stage_is_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1000 --wide 53 --trace-wide
                --stage 300:10:0:0:2:7:0)
    set_tests_properties(special_stage_is_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 4[0-4][0-9]")
    add_test(NAME special_stage_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --compare-native
                --min-centre-frames 1900 --stage 300:10:0:0:2:7:0
                --press 1100:left:120 --press 1700:right:200)
    set_tests_properties(lockstep_special_stage_widescreen special_stage_centre_matches_4_3 PROPERTIES TIMEOUT 900)
    # Issue #5: the stage's rings, spheres and stars are sprites, clipped to
    # its 288 px picture, so they vanished at its 4:3 edges while the tube
    # went on into the margins. Frame 1200 has rows of rings and spheres
    # running out past both sides (0.15.24: a0a843c5b8f325ba, cut off). The
    # wider clip changes only the picture: the 68K work RAM is the 4:3 run's
    # on every frame.
    set(_special_objects --stage 300:10:1:0:2:7:0 --press 450:left:300 --press 800:right:300)
    add_test(NAME widescreen_special_stage_objects_in_the_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1201 --wide 53 ${_special_objects}
                --expect-hash 1200:0826c27c0571befd)
    set_tests_properties(widescreen_special_stage_objects_in_the_margins PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    add_test(NAME special_stage_objects_centre_and_ram_match_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --compare-ram
                --min-centre-frames 1900 ${_special_objects})
    set_tests_properties(special_stage_objects_centre_and_ram_match_4_3 PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "RAM check: work RAM identical to 4:3 on 2400 frames")
    # Issue #21: played from a level (a giant ring), the special stage runs in
    # the level's game mode, 0x18. Set it so mid-stage: the margins must stay.
    add_test(NAME special_stage_is_widescreen_in_the_level_mode
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1200 --wide 53 --trace-wide
                --stage 300:10:2:0:2:7:0 --poke 450:DFDE:00 --poke 450:DFDF:18)
    set_tests_properties(special_stage_is_widescreen_in_the_level_mode PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 4[0-4][0-9].*margins live for 7[0-9][0-9] frames in 1 stretches")
    # Issue #31: the special stage ran in the interpreter (no coverage of it,
    # and the widescreen patches invalidated its busiest routines), enough to
    # lag a slow PC. It must run recompiled, widescreen included.
    add_test(NAME special_stage_runs_recompiled
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --wide 53
                --stage 300:10:0:0:2:7:0 --fuzz 99:700:1500)
    set_tests_properties(special_stage_runs_recompiled PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "\\(100\\.0% native\\); MSH2 (100\\.0|9[5-9]\\.[0-9])% native; SSH2 100\\.0% native")
    # Recompiled, the special stage read the words it keeps after its code as
    # the ROM's constants after it had changed them; this stage and input
    # diverged from the interpreter at frame 1104.
    add_test(NAME lockstep_special_stage_variables
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1300 --lockstep
                --stage 300:10:3:0:4:3:0 --fuzz 7:700:2400)
    set_tests_properties(lockstep_special_stage_variables PROPERTIES TIMEOUT 900)
    # Issue #62: the wait loops the recompiled code fast-forwards -- the
    # master SH-2 polling the 32X VDP status for V-blank, whose H-blank bits
    # change during a slice, the slave's delay loop, the 68000 waiting on work
    # RAM and COMM -- against the interpreter running every iteration, in a
    # level and the lobby with input.
    add_test(NAME lockstep_idle_skip_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --lockstep
                --stage 300:0:1:0:2:7:0 --fuzz 62:200:2000)
    add_test(NAME lockstep_idle_skip_lobby
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep
                --stage 300:7:0:0:2:7:0 --fuzz 63:200:1500)
    set_tests_properties(lockstep_idle_skip_level lockstep_idle_skip_lobby PROPERTIES TIMEOUT 900)

    # Issue #38: the bonus stage stayed 4:3. Its tunnel is a Mega Drive
    # picture of rings, carried on into the margins; its items and polygons
    # are drawn by the special stage's machinery (see patches.h, PolyScene).
    # The margins must go live as the stage appears and stay for all of it;
    # the native 320 columns must match a 4:3 machine's (give or take polygon
    # edges); the interpreter and the recompiled code must agree; and the
    # recorder must still rebuild every picture.
    add_test(NAME bonus_stage_is_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --trace-wide
                --stage 300:9:0:0:2:7:0 --fuzz 3:700:2400)
    set_tests_properties(bonus_stage_is_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 4[5-6][0-9].*margins live for 1[3-9][0-9][0-9] frames in 1 stretches")
    add_test(NAME bonus_stage_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --compare-native
                --min-centre-frames 1900 --stage 300:9:1:0:4:3:0)
    add_test(NAME lockstep_bonus_stage_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --lockstep
                --stage 300:9:0:0:2:7:0 --fuzz 3:700:2400)
    add_test(NAME sprites_check_bonus_stage_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:9:0:0:2:7:0 --fuzz 3:700:3000
                --wide 80 --sprites-check)
    set_tests_properties(bonus_stage_centre_matches_4_3 lockstep_bonus_stage_widescreen PROPERTIES TIMEOUT 900)
    set_tests_properties(sprites_check_bonus_stage_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "sprites check: [1-9][0-9]* pictures, [1-9][0-9]* bytes compared, 0 mismatches")
    # Played from a level, the bonus stage keeps the level's game mode.
    add_test(NAME bonus_stage_is_widescreen_in_the_level_mode
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1600 --wide 53 --trace-wide
                --stage 300:9:0:0:2:7:0 --poke 600:DFDE:00 --poke 600:DFDF:18)
    set_tests_properties(bonus_stage_is_widescreen_in_the_level_mode PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 4[5-6][0-9].*margins live for 11[0-9][0-9] frames in 1 stretches")
    # Issue #52: entered from a level, the bonus stage stayed 4:3. It keeps
    # the level's scroll mode, line scroll in most zones, which the tunnel
    # check refused. Its palette set is the level's time of day (FFDFF6,
    # $8BCFCC). A giant ring (object 0x30, $8927CC) is put on the player in
    # BOTANIC BASE 1 at SUNSET, with 50 rings: the margins are live in the
    # level, in the bonus stage (frames 1080 to 3767) and in the level again.
    # Before the fix: 1094 frames in 2 stretches.
    set(BONUS_FROM_LEVEL --stage 300:0:1:4:2:7:0 --poke 1000:8046:00 --poke 1000:8047:30 --poke 1000:8068:00
        --poke 1000:8048:01 --poke 1000:8049:08 --poke 1000:804C:06 --poke 1000:804D:6C
        --poke 1000:E008:00 --poke 1000:E009:32)
    add_test(NAME bonus_stage_from_a_level_is_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4500 --wide 53 --trace-wide ${BONUS_FROM_LEVEL})
    set_tests_properties(bonus_stage_from_a_level_is_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 5[5-6][0-9].*WIDE f=10[7-9][0-9] active=1.*WIDE f=37[0-9][0-9] active=0.*margins live for 3[6-9][0-9][0-9] frames in 3 stretches")
    # SPEED SLIDER 1 at NIGHT: its VRAM left in plane B's unused columns has
    # high-priority cells, which must not show over the rings in the margins
    # (see also vdp_widescreen.bonus_stage_rings_hide_plane_b_in_the_margins).
    add_test(NAME bonus_stage_from_speed_slider_is_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4500 --wide 53 --trace-wide
                --stage 300:1:1:6:2:7:0 --poke 1000:95C6:00 --poke 1000:95C7:30 --poke 1000:95E8:00
                --poke 1000:95C8:01 --poke 1000:95C9:56 --poke 1000:95CC:08 --poke 1000:95CD:CC
                --poke 1000:E008:00 --poke 1000:E009:32)
    set_tests_properties(bonus_stage_from_speed_slider_is_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 5[8-9][0-9].*WIDE f=10[7-9][0-9] active=1.*WIDE f=37[0-9][0-9] active=0.*margins live for 3[6-9][0-9][0-9] frames in 3 stretches")
    # The centre matches a 4:3 machine's, the level and then the bonus stage,
    # until frame 1270: there the SH-2's extra work beyond the 4:3 edges
    # delays a frame buffer flip, as in the special stage and the bonus stage
    # with random input (see docs/ISSUE_38_BONUS_STAGE.md), and the two runs
    # are a frame apart.
    add_test(NAME bonus_stage_from_a_level_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1260 --wide 53 --compare-native
                --min-centre-frames 640 ${BONUS_FROM_LEVEL})
    set_tests_properties(bonus_stage_from_a_level_centre_matches_4_3 PROPERTIES TIMEOUT 600)
    # With random input from frame 1100 the player leaves the bonus stage at
    # frame 2061 and is back in the level.
    add_test(NAME lockstep_bonus_stage_from_a_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --wide 53 --lockstep ${BONUS_FROM_LEVEL}
                --fuzz 5:1100:3000)
    set_tests_properties(lockstep_bonus_stage_from_a_level PROPERTIES TIMEOUT 900)
    # Every palette set (MORNING is bonus_stage_is_widescreen above), in both
    # bonus stages.
    foreach(bonus_time 2 4 6)
        foreach(bonus_level 0 1)
            add_test(NAME bonus_stage_${bonus_level}_at_time_${bonus_time}_is_widescreen
                COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --trace-wide
                        --stage 300:9:${bonus_level}:${bonus_time}:2:7:0 --fuzz 3:700:2400)
            set_tests_properties(bonus_stage_${bonus_level}_at_time_${bonus_time}_is_widescreen PROPERTIES TIMEOUT 600
                PASS_REGULAR_EXPRESSION "margins live from frame 4[5-6][0-9].*margins live for 1[3-9][0-9][0-9] frames in 1 stretches")
        endforeach()
    endforeach()
    add_test(NAME bonus_stage_at_sunset_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --compare-native
                --min-centre-frames 1900 --stage 300:9:0:4:4:3:0)
    set_tests_properties(bonus_stage_at_sunset_centre_matches_4_3 PROPERTIES TIMEOUT 900)
    # Issue #194: started from the title screen, as LEVEL SELECT starts it
    # once the title is up, the bonus stage stayed 4:3. It keeps the title's
    # 64x64 plane (register 16 = 0x11), which the tunnel check refused; the
    # tests above start it at frame 300, before the title sets that. At NIGHT,
    # as reported. Before the fix: 0 frames.
    add_test(NAME bonus_stage_from_the_title_is_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --trace-wide
                --level-select --stage 600:9:0:6:2:7:0)
    set_tests_properties(bonus_stage_from_the_title_is_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 8[0-2][0-9].*margins live for 15[0-9][0-9] frames in 1 stretches")
    # Its centre matches a 4:3 machine's and the 68K work RAM is identical.
    add_test(NAME bonus_stage_from_the_title_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --wide 53 --compare-ram
                --min-centre-frames 1500 --level-select --stage 600:9:0:6:2:7:0)
    set_tests_properties(bonus_stage_from_the_title_centre_matches_4_3 PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "centre check: 15[0-9][0-9] widescreen frames with a 4:3 identical centre.*RAM check: work RAM identical to 4:3 on 2400 frames")
    # Played, at MORNING, until the player leaves for the title (frame 1617).
    add_test(NAME lockstep_bonus_stage_from_the_title
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --wide 53 --lockstep
                --stage 900:9:0:0:2:7:0 --fuzz 3:1000:2000)
    set_tests_properties(lockstep_bonus_stage_from_the_title PROPERTIES TIMEOUT 900)
    # Issue #39: the results screen after a cleared special stage stayed 4:3.
    # The stage is cut short (its rings, at SDRAM 0x7DF0, run out) and the
    # result it would store on reaching the goal is put where the 68K reads
    # it. The margins must stay live from the stage through the results, in
    # one stretch; the centre must match 4:3; lockstep must hold.
    set(_results --stage 300:10:0:0:2:7:0 --poke-sdram 1000:7DF0:03 --poke-fb 1200:1500:1FF:01)
    add_test(NAME results_screen_is_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1700 --wide 53 --trace-wide ${_results})
    set_tests_properties(results_screen_is_widescreen PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "margins live from frame 4[0-4][0-9].*margins live for 12[0-9][0-9] frames in 1 stretches")
    add_test(NAME results_screen_centre_matches_4_3
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1700 --wide 53 --compare-native
                --min-centre-frames 1200 ${_results})
    add_test(NAME lockstep_results_screen_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1700 --wide 80 --lockstep ${_results})
    set_tests_properties(results_screen_centre_matches_4_3 lockstep_results_screen_widescreen PROPERTIES TIMEOUT 900)

    # 32X sprite recording (issue #35, docs/SPRITES_32X.md). The host-side
    # rebuild of the blitters must be exact: random calls drawn by the game's
    # own blitter code (interpreted) and by the rebuild must write the same
    # bytes ...
    add_test(NAME sprites_rebuild_matches_the_blitters
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --sprites-oracle 4000)
    set_tests_properties(sprites_rebuild_matches_the_blitters PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "sprites oracle: 4000 calls, 0 differ")
    # ... and every picture of these scenes, rebuilt from its draw list, must
    # give back what the blitters left in the frame buffer, byte for byte:
    # a level, the lobby, the bonus stage, the title and its menus, the
    # special stage; with random input, in widescreen and 4:3.
    add_test(NAME sprites_check_level_widescreen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:0:1:0:2:7:0 --fuzz 1:700:3000
                --wide 53 --sprites-check)
    add_test(NAME sprites_check_lobby
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:7:0:0:2:7:0 --fuzz 2:700:3000
                --wide 53 --sprites-check)
    add_test(NAME sprites_check_bonus_stage
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:9:0:0:2:7:0 --fuzz 3:700:3000
                --sprites-check)
    add_test(NAME sprites_check_title_and_menus
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --fuzz 4:1500:3000 --wide 53 --sprites-check)
    add_test(NAME sprites_check_special_stage
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:10:0:0:2:7:0 --fuzz 5:700:3000
                --wide 53 --sprites-check)
    # A widened level whose fills reach the margins (Marina Madness).
    add_test(NAME sprites_check_level_fills_in_the_margins
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --stage 300:4:1:0:6:3:0 --fuzz 14:700:3000
                --wide 53 --hud-edges --sprites-check)
    set_tests_properties(sprites_check_level_widescreen sprites_check_lobby sprites_check_bonus_stage
        sprites_check_title_and_menus sprites_check_special_stage sprites_check_level_fills_in_the_margins
        PROPERTIES TIMEOUT 600 PASS_REGULAR_EXPRESSION "sprites check: [1-9][0-9]* pictures, [1-9][0-9]* bytes compared, 0 mismatches")
    # The recorder's hooks run in the interpreter and the recompiled code at
    # the same instructions: both machines record the same draw lists, and
    # stay bit-identical.
    add_test(NAME lockstep_sprites_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --stage 300:0:1:0:2:7:0 --fuzz 6:700:3000
                --wide 53 --lockstep --sprites-check)
    add_test(NAME lockstep_sprites_bonus_stage
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --stage 300:9:0:0:2:7:0 --fuzz 3:700:3000
                --lockstep --sprites-check)
    set_tests_properties(lockstep_sprites_level lockstep_sprites_bonus_stage PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "frames bit-identical.*sprites check: [1-9][0-9]* pictures, [1-9][0-9]* bytes compared, 0 mismatches")

    add_test(NAME golden_frames_16_9
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --wide 53 ${_script}
                --expect-hash 2800:${CHAOTIX_GOLDEN_169_A} --expect-hash 3200:${CHAOTIX_GOLDEN_169_B})
    set_tests_properties(lockstep_boot_to_level golden_frames lockstep_widescreen golden_frames_widescreen golden_frames_16_9 widescreen_centre_matches_4_3 PROPERTIES TIMEOUT 900)

    # Issue #3 (runtime/title_hold.h): while the front end is on the title,
    # the title is held there. Unheld it gives way to the attract demo (mode
    # $38) at frame 2024; held, it is still the title (mode $08) at 4200,
    # its music ($0E) still the one playing, and the interpreter and the
    # recompiled code still agree on every frame.
    add_test(NAME title_held_past_the_demo_with_the_front_end_open
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4200 --lockstep --hold-title 0:4200
                --peek-every 4200:DFDE:2 --peek-every 4200:FCFC:2)
    set_tests_properties(title_held_past_the_demo_with_the_front_end_open PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "peek 4200 DFDE 0008[\r\n]+peek 4200 FCFC 0E00"
        FAIL_REGULAR_EXPRESSION "DIVERGENCE|DFDE 0038")
    # With the front end closed the demo starts as in the original...
    add_test(NAME title_demo_starts_with_the_front_end_closed
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 --peek-every 2100:DFDE:2)
    set_tests_properties(title_demo_starts_with_the_front_end_closed PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "peek 2100 DFDE 0038")
    # ...and once the hold ends (the front end closed at frame 4000), after
    # the title's own wait less the 32 frames counted before the hold.
    add_test(NAME title_demo_starts_once_the_hold_ends
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4600 --hold-title 0:4000
                --peek-every 4470:DFDE:2 --peek-every 4490:DFDE:2)
    set_tests_properties(title_demo_starts_once_the_hold_ends PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "peek 4470 DFDE 0008.*peek 4490 DFDE 0038")

    # The shipped achievement definitions must still unlock while the attract
    # demos play (a definition that never fires is silent otherwise).
    # The attract demo plays the game by itself, so it must earn nothing. This
    # test used to assert the opposite and passed for exactly that reason.
    add_test(NAME achievements_not_earned_by_the_demo
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 12000
                --achievements ${CMAKE_SOURCE_DIR}/assets/achievements.ini)
    set_tests_properties(achievements_not_earned_by_the_demo PROPERTIES TIMEOUT 300
        FAIL_REGULAR_EXPRESSION "unlocked")

    # ... and nor does just starting to play (issue #95): through the title
    # into the opening and a few seconds of running right used to earn the
    # first ring, a place and a character. That the conditions are alive is
    # shown by the runs below, which earn what they do.
    add_test(NAME achievements_not_given_for_starting_to_play
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4200
                --achievements ${CMAKE_SOURCE_DIR}/assets/achievements.ini
                --press 1750:start:5 --press 1950:start:5 --press 2300:start:5
                --press 2600:right:400)
    set_tests_properties(achievements_not_given_for_starting_to_play PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "ran 4200 frames" FAIL_REGULAR_EXPRESSION "unlocked")

    # Issue #3: every award earned by the game itself, through the headless
    # runner (docs/ACHIEVEMENTS.md). The recorded run (recordings/
    # finished_run.txt) clears BOTANIC BASE 1 at night in 0'34"66 without a
    # ring ever lost, reaching the goal with 40. Where a test needs more than
    # the run did, a --poke gives the game the state it would have reached
    # (and says so); everything after that is the game's own doing.
    set(_ach --achievements ${CMAKE_SOURCE_DIR}/assets/achievements.ini)
    set(_run --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt)
    add_test(NAME achievements_a_clean_quick_night_clear
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3500 ${_ach} ${_run})
    set_tests_properties(achievements_a_clean_quick_night_clear PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION
        "frame 2941: unlocked TIGHT GRIP.*frame 3423: unlocked THROUGH THE GOAL.*frame 3423: unlocked BEAT THE CLOCK.*frame 3423: unlocked NOT A SCRATCH.*frame 3423: unlocked NIGHT SHIFT"
        FAIL_REGULAR_EXPRESSION "EARLY BIRD|GIANT RING FARE|A RING OF CHAOS|WEED KILLER|INTO THE TUBE|LAST STOP|SPEED DEMON|RING HOARDER|WORLD TOUR|THE WHOLE TEAM")
    # Issue #95: the same clear with the clock set back under 30 seconds, and
    # with 100 rings in hand, just before the goal.
    add_test(NAME achievements_a_clear_under_30_seconds
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3500 ${_ach} ${_run} --poke 3420:E010:05)
    set_tests_properties(achievements_a_clear_under_30_seconds PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 3423: unlocked SPEED DEMON")
    add_test(NAME achievements_a_clear_with_100_rings
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3500 ${_ach} ${_run} --poke 3420:E009:64)
    set_tests_properties(achievements_a_clear_with_100_rings PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 3423: unlocked RING HOARDER")
    # The same run with its rings taken away halfway: a clear, not a clean one.
    add_test(NAME achievements_a_lost_ring_spoils_the_clean_clear
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3500 ${_ach} ${_run} --poke 3000:E009:00)
    set_tests_properties(achievements_a_lost_ring_spoils_the_clean_clear PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 3423: unlocked THROUGH THE GOAL"
        FAIL_REGULAR_EXPRESSION "NOT A SCRATCH")
    # Morning, by the time of day set just before the goal (the run itself
    # plays differently in the morning: the time of day changes the level).
    add_test(NAME achievements_a_morning_clear
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3500 ${_ach} ${_run} --poke 3420:DFF7:00)
    set_tests_properties(achievements_a_morning_clear PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 3423: unlocked EARLY BIRD"
        FAIL_REGULAR_EXPRESSION "NIGHT SHIFT")
    # The level made the fifth (after the goal, before the level's end): the
    # game's own level end ($890F86) moves Botanic Base's progress to 6.
    add_test(NAME achievements_attraction_cleared
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4700 ${_ach} ${_run} --poke 4600:DFF5:05)
    set_tests_properties(achievements_attraction_cleared PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 4639: unlocked WEED KILLER"
        FAIL_REGULAR_EXPRESSION "END OF THE LINE|STANDING OVATION|TOP OF THE TOWER|HIGH TIDE")
    # A Chaos Ring the way the game gives one: 50 rings by the time the goal
    # comes on screen make it put a giant ring 0x60 px above the goal ($890666);
    # the ring is moved down into the run's path, the run touches it, and the
    # special stage begins in the level (mode 0x18). Its result is set to
    # cleared as the results tests do, and the game counts the ring as it
    # hands back to the lobby. With two or five already held (FFE01B), the
    # same stage makes three, or all six.
    set(_chaos --poke 3000:E009:32 --poke 3400:B795:68 --poke-sdram 4600:7DF0:03 --poke-fb 4800:5100:1FF:01)
    add_test(NAME achievements_a_chaos_ring
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 5300 ${_ach} ${_run} ${_chaos})
    set_tests_properties(achievements_a_chaos_ring PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 3001: unlocked GIANT RING FARE.*frame 5194: unlocked A RING OF CHAOS"
        FAIL_REGULAR_EXPRESSION "HALF THE SET|EVERY COLOUR")
    add_test(NAME achievements_three_chaos_rings
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 5300 ${_ach} ${_run} --poke 1000:E01B:02 ${_chaos})
    set_tests_properties(achievements_three_chaos_rings PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 52[0-9][0-9]: unlocked HALF THE SET"
        FAIL_REGULAR_EXPRESSION "EVERY COLOUR")
    add_test(NAME achievements_all_six_chaos_rings
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 6000 ${_ach} ${_run} --poke 1000:E01B:05 ${_chaos})
    set_tests_properties(achievements_all_six_chaos_rings PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 59[0-9][0-9]: unlocked EVERY COLOUR")
    # The bonus stage: the level's second object made a giant ring on the
    # player, with 50 rings (docs/ISSUE_38_BONUS_STAGE.md). It loads itself as
    # WORLD ENTRANCE 3, which is not the third level of anything.
    add_test(NAME achievements_bonus_stage
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1300 ${_ach} --stage 300:0:1:4:2:7:0
                --poke 1000:8046:00 --poke 1000:8047:30 --poke 1000:8068:00 --poke 1000:8048:01
                --poke 1000:8049:08 --poke 1000:804C:06 --poke 1000:804D:6C --poke 1000:E008:00 --poke 1000:E009:32)
    set_tests_properties(achievements_bonus_stage PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 1034: unlocked INTO THE TUBE"
        FAIL_REGULAR_EXPRESSION "HALFWAY THROUGH THE RIDE|THE LAST ATTRACTION|CURTAIN CALL")
    # The final battle, WORLD ENTRANCE 2, by the stage select. (The app earns
    # nothing during LEVEL SELECT; the runner does not ask.)
    add_test(NAME achievements_final_battle
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 700 ${_ach} --level-select --stage 300:7:2:0:2:7:0)
    set_tests_properties(achievements_final_battle PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 379: unlocked THE LAST ATTRACTION"
        FAIL_REGULAR_EXPRESSION "INTO THE TUBE|HALFWAY|CURTAIN CALL")
    # The ending's scenes (issue #95), WORLD ENTRANCE 4, by the stage select.
    add_test(NAME achievements_the_ending
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 700 ${_ach} --level-select --stage 300:7:4:0:2:7:0)
    set_tests_properties(achievements_the_ending PROPERTIES TIMEOUT 300
        PASS_REGULAR_EXPRESSION "frame 379: unlocked CURTAIN CALL")

    # TIME ATTACK: the front end asks for a stage and the game's own stage
    # select code starts it. The chosen place, level, characters and player
    # count must all come out the other side, and the run stays bit-identical
    # between the interpreter and the recompiled code (the request is applied
    # by a patch hook, so both must take it at the same instruction).
    # It must also be prompt. The request is taken at the mode dispatcher, and
    # the title screen only goes back there once it is done with itself, so the
    # frontend taps Start until it is taken; without that the stage waits out
    # the whole title screen (about 500 frames of PUSH START) and the player
    # watches the game's own screens go by first.
    add_test(NAME stage_select_starts_the_chosen_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2000 --lockstep
                --stage 1200:4:3:4:5:7:1)
    set_tests_properties(stage_select_starts_the_chosen_level PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "stage: taken after ([0-9]|[1-9][0-9]|1[0-9][0-9]) frames, pending=0 mode=0018 zone=4 level=3 player=20 combi=28 padoff=10")

    # ZONE TOUR (issue #160, frontend/zone_tour.h), followed by the headless
    # runner as the front end does, title screen and all, in lockstep. No
    # script plays a level to its goal, so an object of the level is made the
    # goal (kind 01C8) where the player stands; the rest is the game's.
    # The island, as a new game starts it, goes on to the first attraction.
    set(_island_goal
        --poke 1200:AD4E:01 --poke 1200:AD4F:C8 --poke 1200:AD50:00 --poke 1200:AD51:B8 --poke 1200:AD52:00
        --poke 1200:AD53:00 --poke 1200:AD54:03 --poke 1200:AD55:4E --poke 1200:AD56:00 --poke 1200:AD57:00
        --poke 1200:AD6C:00 --poke 1200:AD6D:00 --poke 1200:AD6E:00 --poke 1200:AD6F:00 --poke 1200:AD70:00
        --poke 1200:AD71:00 --poke 1200:AD72:00 --poke 1200:AD73:00 --poke 1200:AD74:00 --poke 1200:AD75:00
        --poke 1200:AD76:00 --poke 1200:AD77:00 --poke 1200:AD78:00 --poke 1200:AD79:00)
    add_test(NAME zone_tour_the_island_goes_on_to_botanic_base
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --lockstep --zone-tour 0 ${_island_goal})
    set_tests_properties(zone_tour_the_island_goes_on_to_botanic_base PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "reached mode 0058 zone 6 level 0 at frame 379, save slot FFFF.*zone tour: cleared at frame 1871, next BOTANIC BASE 1/3.*reached mode 0018 zone 0 level 3.*save RAM changed on 0 frames.*lockstep: 2400 frames bit-identical")
    # BOTANIC BASE 4 with two Chaos Rings and 50 rings: the goal 0x60 under
    # the player puts its giant ring on them, the third special stage is won
    # (as in the Chaos Ring award tests), and the next level has three.
    set(_ring_goal --poke 999:E009:32
        --poke 1000:8142:01 --poke 1000:8143:C8 --poke 1000:8144:01 --poke 1000:8145:38 --poke 1000:8146:00
        --poke 1000:8147:00 --poke 1000:8148:08 --poke 1000:8149:AC --poke 1000:814A:00 --poke 1000:814B:00
        --poke 1000:8160:00 --poke 1000:8161:00 --poke 1000:8162:00 --poke 1000:8163:00 --poke 1000:8164:00
        --poke 1000:8165:00 --poke 1000:8166:00 --poke 1000:8167:00 --poke 1000:8168:00 --poke 1000:8169:00
        --poke 1000:816A:00 --poke 1000:816B:00 --poke 1000:816C:00 --poke 1000:816D:00)
    add_test(NAME zone_tour_a_chaos_ring_goes_on_to_the_next_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3600 --lockstep --zone-tour 2:2:4:3:2 ${_ring_goal}
                --poke-sdram 2500:7DF0:03 --poke-fb 2700:3100:1FF:01 --peek-every 3600:E01A:2)
    set_tests_properties(zone_tour_a_chaos_ring_goes_on_to_the_next_level PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "zone tour: cleared at frame 3249, next BOTANIC BASE 3/3, time 4, Chaos Rings 3.*reached mode 0018 zone 0 level 5.*peek 3600 E01A 0003.*save RAM changed on 0 frames.*lockstep: 3600 frames bit-identical")
    # AMAZING ARENA is not cleared with its lights out (the game's rule).
    set(_arena_goal
        --poke 1100:AD4E:01 --poke 1100:AD4F:C8 --poke 1100:AD50:01 --poke 1100:AD51:58 --poke 1100:AD52:00
        --poke 1100:AD53:00 --poke 1100:AD54:0F --poke 1100:AD55:6C --poke 1100:AD56:00 --poke 1100:AD57:00
        --poke 1100:AD6C:00 --poke 1100:AD6D:00 --poke 1100:AD6E:00 --poke 1100:AD6F:00 --poke 1100:AD70:00
        --poke 1100:AD71:00 --poke 1100:AD72:00 --poke 1100:AD73:00 --poke 1100:AD74:00 --poke 1100:AD75:00
        --poke 1100:AD76:00 --poke 1100:AD77:00 --poke 1100:AD78:00 --poke 1100:AD79:00)
    add_test(NAME zone_tour_the_arena_comes_again_with_its_lights_out
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --zone-tour 11 ${_arena_goal})
    set_tests_properties(zone_tour_the_arena_comes_again_with_its_lights_out PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "zone tour: again, the lights are out at frame 2018, next AMAZING ARENA 2/3")
    # The final battle, its boss put in the state it ends in (FFB1EF): the
    # ending, which the Chaos Rings decide ($885D00), and the tour's awards.
    add_test(NAME zone_tour_the_final_battle_finishes_it
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4000 --lockstep ${_ach} --zone-tour 16:0:2:7:6
                --poke 2400:B1EF:28 --peek-every 2750:E29A:1)
    set_tests_properties(zone_tour_the_final_battle_finishes_it PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "zone tour: finished at frame 2719, next COMPLETE, time [0-6], Chaos Rings 6.*unlocked GRAND TOUR.*unlocked FIRST CLASS ALL THE WAY.*peek 2750 E29A 06.*lockstep: 4000 frames bit-identical")

    # LEVEL SELECT (issue #51, frontend/level_select.h): TIME ATTACK's way in,
    # over more places. Each zone's first level (with a different time of day
    # and pair of characters each), the hub, the last special stage and the
    # bonus stage: the game reaches the scene asked for (mode:zone:level, as
    # patches::scene_key has it) NO SAVE, writes nothing to the cartridge
    # save, and the interpreter and the recompiled code agree.
    foreach(_ls "0:1:0:2:7:0:0018:0000:0001" "1:1:2:0:3:0:0018:0001:0001" "2:1:4:3:4:0:0018:0002:0001"
                "3:1:6:4:5:0:0018:0003:0001" "4:1:0:5:6:0:0018:0004:0001" "5:0:2:6:7:0:0018:0005:0000"
                "6:0:0:7:2:0:0018:0006:0000" "7:1:0:2:7:0:0018:0007:0000" "10:5:0:2:7:0:0020:0007:0005"
                "9:0:0:2:7:0:0050:0007:0000")
        string(REPLACE ":" ";" _f "${_ls}")
        list(GET _f 0 _place)
        list(GET _f 1 _level)
        list(SUBLIST _f 0 6 _req)
        list(SUBLIST _f 6 3 _scene)
        string(REPLACE ";" ":" _req "${_req}")
        string(REPLACE ";" ":" _scene "${_scene}")
        add_test(NAME level_select_starts_place_${_place}_level_${_level}
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 900 --lockstep --level-select
                    --stage 300:${_req})
        set_tests_properties(level_select_starts_place_${_place}_level_${_level} PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION
            "level select: reached scene ${_scene} at frame [0-9]+, save slot FFFF.*save RAM changed on 0 frames.*lockstep: 900 frames bit-identical"
            FAIL_REGULAR_EXPRESSION "level is over")
    endforeach()
    # A level played to its goal from LEVEL SELECT (the recorded run below,
    # BOTANIC BASE 1) is over when the game reaches its lobby, which is when
    # the frontend takes the player back to the page -- and nothing was saved:
    # the slot is still NO SAVE and the cartridge save never changed, where
    # the same run played into DATA 1 saves at frame 4639. Lockstep holds.
    add_test(NAME level_select_a_finished_level_saves_nothing
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4800 --lockstep --level-select
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt --peek-every 4800:E01C:2)
    set_tests_properties(level_select_a_finished_level_saves_nothing PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION
        "level select: reached scene 0018:0000:0001 at frame [0-9]+, save slot FFFF\n.*level select: the level is over at frame 4639 \\(mode 0018 zone 7 level 0\\).*peek 4800 E01C FFFF.*save RAM changed on 0 frames.*lockstep: 4800 frames bit-identical")
    # A special stage is over when it is left: started this way the game goes
    # on to its title screen (mode 8). Cut short as the results test does.
    add_test(NAME level_select_a_special_stage_ends_at_the_title
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1800 --level-select
                --stage 300:10:0:0:2:7:0 --poke-sdram 1000:7DF0:03 --poke-fb 1200:1500:1FF:01)
    set_tests_properties(level_select_a_special_stage_ends_at_the_title PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "level select: reached scene 0020:0007:0000.*level select: the level is over at frame 1643 \\(mode 0008.*save RAM changed on 0 frames")

    # A run has to end somewhere, and be timed. The game does not tell anyone
    # a run is over -- it just moves the player on -- so the frontend watches
    # the zone and level. INTRODUCTION's first level ends by itself, which
    # makes it the one run a script can actually finish.
    add_test(NAME time_attack_ends_a_finished_run
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 5200
                --stage 600:6:0:0:2:7:0 --press 1400:right:3600
                --press 1440:c:14 --press 1560:c:14 --press 1680:c:14 --press 1800:c:14
                --press 1920:c:14 --press 2040:c:14 --press 2160:c:14 --press 2280:c:14
                --press 2400:c:14 --press 2520:c:14 --press 2640:c:14 --press 2760:c:14
                --press 2880:c:14 --press 3000:c:14 --press 3120:c:14 --press 3240:c:14
                --press 3360:c:14 --press 3480:c:14 --press 3600:c:14 --press 3720:c:14)
    # A plausible time, and not the level's own limit: the clock this reads
    # must be the one the HUD draws, not FFE052, which the player resets by
    # pressing anything (the presses above are what caught that).
    set_tests_properties(time_attack_ends_a_finished_run PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "stage: the run ended")

    # Frames the game was stopped for are not the player's time. Pausing is
    # the one such stop a script can reach; the other is the tally at the end
    # of a level, which is what made a run come out 25 seconds long. The clock
    # must read the same before and after 600 frames of pause, and what the
    # picture shows.
    add_test(NAME time_attack_does_not_count_a_pause
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3400
                --stage 600:0:1:0:2:7:0 --press 1400:right:600
                --press 2200:start:6 --press 2800:start:6 --shot 2400,2700)
    set_tests_properties(time_attack_does_not_count_a_pause PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "at frame 2400 the run clock reads 0'18\"11.*at frame 2700 the run clock reads 0'18\"11")

    # Eight levels keep something of their own in FFAEEC, which was taken for
    # the frames the clock was stopped: their times came out as 0'00"00. One
    # of each kind: a jump as the level starts, and jumps all through play.
    foreach(_run "2:3=21\\\"30" "3:5=20\\\"60")
        string(REGEX REPLACE "=.*" "" _level "${_run}")
        string(REGEX REPLACE ".*=" "" _time "${_run}")
        string(REPLACE ":" "_" _name ${_level})
        add_test(NAME time_attack_times_level_${_name}
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2500
                    --stage 600:${_level}:0:2:7:0 --fuzz 7:1400:2500 --shot 2400)
        set_tests_properties(time_attack_times_level_${_name} PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "at frame 2400 the run clock reads 0'${_time} ")
    endforeach()

    # A real run, finished at the goal, recorded by the frontend and replayed
    # here. The game holds the finished time on its results screen while its
    # frame counter runs on through twenty-odd seconds of tally, so a run used
    # to be recorded that much too long. The time below is what the player saw
    # on the screen when they finished.
    add_test(NAME time_attack_matches_what_the_player_saw
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4700
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt)
    set_tests_properties(time_attack_matches_what_the_player_saw PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "the run ended after 2086 frames .0.34.66.")

    # The end of a level saves the run to the DATA slot in FFE01C ($890FD2).
    # The title screen leaves that at 0, DATA 1, so a time attack run saved
    # itself over DATA 1 until the request made it NO SAVE, as the game's own
    # stage select does. The same run finishes without touching the save...
    add_test(NAME time_attack_leaves_the_save_alone
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4700
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt)
    set_tests_properties(time_attack_leaves_the_save_alone PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "the run ended after 2086 frames.*save RAM changed on 0 frames")

    # ...and played into DATA 1 it saves as it ends, through the routine the
    # save code copies into work RAM, which only the interpreter runs; the
    # recompiled code and the interpreter must agree on it, save included.
    add_test(NAME lockstep_a_finished_level_saves_to_its_data_slot
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4700 --lockstep
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt
                --poke 1000:E01C:00 --poke 1000:E01D:00)
    set_tests_properties(lockstep_a_finished_level_saves_to_its_data_slot PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "save RAM changed on 1 frames, the last at frame 4639.*lockstep: 4700 frames bit-identical")

    # Lobby shortcuts (issue #44, runtime/lobby.h, docs/LOBBY_SHORTCUTS.md).
    # WORLD ENTRANCE as story mode leaves it after INTRODUCTION: DATA 1
    # (FFE01C = 0) and every attraction at level 1 (FFDFFE-FFE002 = 1, as
    # $890F28 sets them). The stage request only stands in for the walk through
    # INTRODUCTION; from there it is the game's own lobby, walked into
    # BOTANIC BASE. With VECTOR and NIGHT chosen the level starts with them --
    # partner FFE03A = 4 x 4, FFDFF6 = 6 -- the DATA slot is left alone, and
    # the interpreter and the recompiled code agree.
    set(LOBBY_WALK --stage 300:7:0:0:2:7:0 --press 600:right:650 --press 1270:right:1130
                   --poke 500:E01C:00 --poke 500:E01D:00 --poke 500:DFFE:01 --poke 500:DFFF:01
                   --poke 500:E000:01 --poke 500:E001:01 --poke 500:E002:01)
    add_test(NAME lobby_shortcuts_pick_the_partner_and_the_time
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --lockstep ${LOBBY_WALK}
                --lobby-partner 4 --lobby-time 3
                --peek-every 2400:E038:4 --peek-every 2400:DFF2:6 --peek-every 2400:E01C:2)
    set_tests_properties(lobby_shortcuts_pick_the_partner_and_the_time PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "peek 2400 E038 00080010.*peek 2400 DFF2 000000010006.*peek 2400 E01C 0000.*lockstep: 2400 frames bit-identical")
    # Off, the same walk and the Combi Catcher (Down on its box: the claw
    # comes up with HEAVY, FFE03A = 6 x 4) give exactly the frames they gave
    # before the shortcuts existed.
    add_test(NAME lobby_shortcuts_off_leave_the_walk_as_it_was
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2600 ${LOBBY_WALK}
                --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/lobby_walk_every50.txt)
    add_test(NAME lobby_shortcuts_off_leave_the_combi_catcher_as_it_was
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3300 --stage 300:7:0:0:2:7:0
                --press 600:right:200 --press 1100:left:35 --press 1300:down:10
                --peek-every 3300:E038:4
                --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/lobby_catcher_every50.txt)
    set_tests_properties(lobby_shortcuts_off_leave_the_walk_as_it_was
        lobby_shortcuts_off_leave_the_combi_catcher_as_it_was PROPERTIES TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    set_tests_properties(lobby_shortcuts_off_leave_the_combi_catcher_as_it_was PROPERTIES
        PASS_REGULAR_EXPRESSION "peek 3300 E038 00080018")
    # A level finished with the shortcuts on saves into its DATA slot exactly
    # as before (the same frame, and the slot's record in work RAM at FFFA04
    # byte for byte what the same run writes with them off), and the lobby it
    # hands over to then starts with
    # the choice: partner VECTOR, and DAY with the game's half step kept
    # (FFDFF6 7 -> 3).
    add_test(NAME lobby_shortcuts_a_finished_level_still_saves_to_its_data_slot
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4800 --lockstep
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt
                --poke 1000:E01C:00 --poke 1000:E01D:00 --lobby-partner 4 --lobby-time 1
                --peek-every 4700:E038:4 --peek-every 4700:DFF2:6 --peek-every 4800:FA00:36)
    set_tests_properties(lobby_shortcuts_a_finished_level_still_saves_to_its_data_slot PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "peek 4700 E038 00140010.*peek 4700 DFF2 000700000003.*peek 4800 FA00 0000C69E4000BC00000037DC000008A80000.*save RAM changed on 1 frames, the last at frame 4639.*lockstep: 4800 frames bit-identical")

    # Ring tether options (issue #43, runtime/tether.h, docs/RING_TETHER.md).
    # Off, BOTANIC BASE 1 and TECHNO TOWER 2 played with random input give
    # exactly the frames they gave before the options existed (golden hashes
    # from that build).
    add_test(NAME tether_off_leaves_botanic_base_as_it_was
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 6000 --stage 300:0:1:0:2:7:0 --fuzz 43:700:6000
                --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/tether_off_bb1_fuzz_every50.txt)
    add_test(NAME tether_off_leaves_techno_tower_as_it_was
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4000 --stage 300:3:2:0:4:3:0 --fuzz 11:700:4000
                --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/tether_off_tt2_fuzz_every50.txt)
    set_tests_properties(tether_off_leaves_botanic_base_as_it_was tether_off_leaves_techno_tower_as_it_was
        PROPERTIES TIMEOUT 600 PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # STRENGTH: Knuckles holds Espio (B) and walks right for 90 frames. The
    # ring gives way to x 0x168 when WEAK, 0x155 as the game has it, 0x14E
    # when STRONG; Espio braces in place (state $16) every time. Lockstep
    # holds with each.
    set(TETHER_STRETCH --frames 990 --lockstep --stage 300:0:1:0:2:7:0 --press 900:right+b:90
                       --peek-every 990:AD50:2 --peek-every 990:AE0F:1)
    foreach(_s weak:0168 normal:0155 strong:014E)
        string(REPLACE ":" ";" _p "${_s}")
        list(GET _p 0 _name)
        list(GET _p 1 _x)
        add_test(NAME tether_strength_${_name}_stretches_the_ring
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" ${TETHER_STRETCH} --tether-strength ${_name})
        set_tests_properties(tether_strength_${_name}_stretches_the_ring PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 990 AD50 ${_x}\npeek 990 AE0F 16\n.*lockstep: 990 frames bit-identical")
    endforeach()
    # FOLLOW: Espio is put 250 px behind a running Knuckles. As the game has
    # it the ring pulls Knuckles back to x 0xCE on the next frame; following,
    # Knuckles runs on (0x110) and Espio is put back on the ring's circle
    # instead (0x62 rather than 0x20).
    set(TETHER_BEHIND --frames 901 --lockstep --stage 300:0:1:0:2:7:0 --press 880:right:200
                      --poke 900:AE10:00 --poke 900:AE11:10 --peek-every 901:AD50:2 --peek-every 901:AE10:2)
    add_test(NAME tether_normal_pulls_the_player_back
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" ${TETHER_BEHIND})
    set_tests_properties(tether_normal_pulls_the_player_back PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 901 AD50 00CE\npeek 901 AE10 0020\n.*lockstep: 901 frames bit-identical")
    add_test(NAME tether_follow_never_holds_the_player_back
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" ${TETHER_BEHIND} --tether-partner follow)
    set_tests_properties(tether_follow_never_holds_the_player_back PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 901 AD50 0110\npeek 901 AE10 0062\n.*lockstep: 901 frames bit-identical")
    # SOLO: once Espio has landed it is sent away as the game does it (state
    # $14 kept for good, hidden and intangible: +4/+5 = 34 60) and FFFCEA
    # bit 0 drops, so the camera follows Knuckles alone and the tether is off:
    # no Espio (banks 7 and 15) and no ring between them (bank 29) is drawn.
    add_test(NAME tether_solo_leaves_the_player_alone
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1000 --lockstep --stage 300:0:1:0:2:7:0
                --press 880:right:200 --tether-partner solo --sprites-log 1000
                --peek-every 1000:AE0C:2 --peek-every 1000:AE0F:1 --peek-every 1000:FCEA:1)
    set_tests_properties(tether_solo_leaves_the_player_alone PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "bank   2 frame .*peek 1000 AE0C 3460\npeek 1000 AE0F 14\npeek 1000 FCEA 04\n.*lockstep: 1000 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "bank   7 frame|bank  15 frame|bank  29 frame")
    # Holding CALL (A) for half a second brings Espio back the game's way:
    # in play again (state 2, FFFCEA = 5) by frame 1400.
    add_test(NAME tether_solo_hold_call_brings_the_partner_back
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1400 --lockstep --stage 300:0:1:0:2:7:0
                --press 880:right:200 --press 1100:a:40 --tether-partner solo
                --peek-every 1090:AE0F:1 --peek-every 1400:AE0F:1 --peek-every 1400:FCEA:1)
    set_tests_properties(tether_solo_hold_call_brings_the_partner_back PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1090 AE0F 14\n.*peek 1400 AE0F 02\npeek 1400 FCEA 05\n.*lockstep: 1400 frames bit-identical")
    # TECHNO TOWER's lift waits for both characters to stand in it. SOLO, it
    # counts Knuckles twice and carries him up all the same (y 0xC4D -> 0xB4C;
    # without that he would wait at the bottom for ever).
    add_test(NAME tether_solo_takes_the_lift_meant_for_two
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep --stage 300:3:1:0:2:7:0
                --press 850:right:1000 --tether-partner solo --peek-every 1500:AD54:2 --peek-every 1500:AE0F:1)
    set_tests_properties(tether_solo_takes_the_lift_meant_for_two PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1500 AD54 0B4C\npeek 1500 AE0F 14\n.*lockstep: 1500 frames bit-identical")
    # ZONE TOUR's SOLO (issue #160, tether::Partner::Tour): SOLO that lends the
    # partner back where the game cannot go on without one. Each against
    # plain SOLO, which stays as it was.
    # BOTANIC BASE 5's boss: walked into its arena from x 0xCC0, the arena
    # shuts (FFC21C bit 2). Its claw waits for both characters in play; SOLO
    # the partner stays away (state $14) and no boss comes (FFC21D 20). TOUR
    # lends it: it comes back, the claw takes it up (state $0E) and the fight
    # starts (FFC21D bit 4).
    set(_bb5_arena --level-select --stage 300:0:5:0:2:7:0
        --poke 900:AE10:0C --poke 900:AE11:C0 --poke 900:AE14:04 --poke 900:AE15:B0
        --poke 900:AED0:0C --poke 900:AED1:A0 --poke 900:AED4:04 --poke 900:AED5:B0 --press 1000:right:400)
    add_test(NAME tether_tour_lends_the_partner_to_botanic_base_boss
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 --lockstep ${_bb5_arena} --tether-partner tour
                --peek-every 1500:AECF:1 --peek-every 2100:AECF:1 --peek-every 2100:C21C:2)
    set_tests_properties(tether_tour_lends_the_partner_to_botanic_base_boss PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1500 AECF 14\n.*peek 2100 AECF 0E\npeek 2100 C21C 2E30\n.*lockstep: 2100 frames bit-identical")
    add_test(NAME tether_solo_waits_for_ever_at_botanic_base_boss
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 --lockstep ${_bb5_arena} --tether-partner solo
                --peek-every 2100:AECF:1 --peek-every 2100:C21C:2)
    set_tests_properties(tether_solo_waits_for_ever_at_botanic_base_boss PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 2100 AECF 14\npeek 2100 C21C 2E20\n.*lockstep: 2100 frames bit-identical")
    # SOLO's hint there (issue #206): while the arena is shut (frame 1102 on)
    # and the claw waits for the partner, the app says to hold CALL -- 5 s
    # after it shuts (frame 1402: the game takes the player's buttons away
    # from 1167 to 1385, issue #208) and every 15 s (900 frames) while it
    # still waits. Not with NORMAL, FOLLOW or TOUR (the tour lends the
    # partner), and not once CALL has brought the partner back (then the
    # fight starts: FFC21D bit 4).
    add_test(NAME tether_solo_hints_hold_call_at_botanic_base_boss
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 ${_bb5_arena} --tether-partner solo)
    set_tests_properties(tether_solo_hints_hold_call_at_botanic_base_boss PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "tether: hint \"HOLD CALL [(]A[)] TO BRING YOUR PARTNER BACK\" at frame 1402\ntether: hint [^\n]* at frame 2302\n")
    # GAMEPLAY > PHYSICS (issue #223, runtime/physics.h, docs/PHYSICS.md).
    # ORIGINAL is the game: BOTANIC BASE 1 with random input gives the golden
    # frames of the build before the option.
    add_test(NAME physics_original_leaves_botanic_base_as_it_was
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 6000 --stage 300:0:1:0:2:7:0 --fuzz 43:700:6000
                --physics original --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/tether_off_bb1_fuzz_every50.txt)
    set_tests_properties(physics_original_leaves_botanic_base_as_it_was
        PROPERTIES TIMEOUT 600 PASS_REGULAR_EXPRESSION "matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")
    # S3K with random input: the interpreter and the
    # recompiled code agree (the hooks depend on machine state only).
    add_test(NAME physics_s3k_lockstep_botanic_base
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4000 --lockstep --stage 300:0:1:0:2:7:0
                --fuzz 43:700:4000 --physics s3k)
    add_test(NAME physics_s3k_lockstep_techno_tower
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4000 --lockstep --stage 300:3:2:0:4:3:0
                --fuzz 11:700:4000 --physics s3k)
    set_tests_properties(physics_s3k_lockstep_botanic_base physics_s3k_lockstep_techno_tower PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "lockstep: 4000 frames bit-identical")
    # Mighty in BOTANIC BASE 1 (alone, so the tether does not pull), each
    # measurement with both settings (docs/PHYSICS.md, section 1):
    #  - ground speed ($2C) after holding right for 160 frames: Chaotix has no
    #    top speed (0x780 and rising), S3&K stops at 6 px (0x600);
    #  - X velocity 12 frames into a jump with right held: 0xC00 from the
    #    ground, then 0x1000 a frame (Chaotix) or 0x1800 (S3&K);
    #  - Y velocity on the 3rd frame after a 3-frame tap of jump: cut to
    #    -3.5 px (Chaotix) or -4 px (S3&K);
    #  - the spin dash with four more presses, the frame after its release:
    #    8 px less a frame's rolling friction (Chaotix loses every press) or
    #    11 px less S3&K's friction.
    set(PHYSICS_MIGHTY --lockstep --stage 300:0:1:0:0:7:0 --tether-partner solo)
    foreach(_m original:0780:0000BC00:FFFC8000:07FC s3k:0600:00011400:FFFC0000:0AFA)
        string(REPLACE ":" ";" _p "${_m}")
        list(GET _p 0 _mode)
        list(GET _p 1 _top)
        list(GET _p 2 _air)
        list(GET _p 3 _hop)
        list(GET _p 4 _dash)
        add_test(NAME physics_${_mode}_top_speed
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 990 ${PHYSICS_MIGHTY} --physics ${_mode}
                    --press 830:right:160 --peek-every 990:AD74:2)
        set_tests_properties(physics_${_mode}_top_speed PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 990 AD74 ${_top}\n.*lockstep: 990 frames bit-identical")
        add_test(NAME physics_${_mode}_air_acceleration
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 912 ${PHYSICS_MIGHTY} --physics ${_mode}
                    --press 900:c:40 --press 900:right:12 --peek-every 912:AD60:4)
        set_tests_properties(physics_${_mode}_air_acceleration PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 912 AD60 ${_air}\n.*lockstep: 912 frames bit-identical")
        add_test(NAME physics_${_mode}_jump_release
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 904 ${PHYSICS_MIGHTY} --physics ${_mode}
                    --press 900:c:3 --peek-every 904:AD64:4)
        set_tests_properties(physics_${_mode}_jump_release PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 904 AD64 ${_hop}\n.*lockstep: 904 frames bit-identical")
        add_test(NAME physics_${_mode}_spin_dash
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 922 ${PHYSICS_MIGHTY} --physics ${_mode}
                    --press 900:down:20 --press 905:c:2 --press 908:c:2 --press 911:c:2 --press 914:c:2
                    --press 917:c:2 --peek-every 922:AD74:2 --peek-every 922:AD4F:1)
        set_tests_properties(physics_${_mode}_spin_dash PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 922 AD74 ${_dash}\npeek 922 AD4F 06\n.*lockstep: 922 frames bit-identical")
    endforeach()
    # A whole level with S3K: Knuckles and Espio, the tether
    # as the game has it, play BOTANIC BASE 1 from a scripted input to its
    # goal, and the game hands over to the lobby (zone 7) by frame 4890. The
    # same input with ORIGINAL physics does not get there.
    add_test(NAME physics_s3k_finishes_botanic_base
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4900 --lockstep --stage 300:0:1:0:2:7:0 --physics s3k
                --script ${CMAKE_CURRENT_SOURCE_DIR}/recordings/s3k_physics_bb1.txt --peek-every 4900:DFF2:4)
    set_tests_properties(physics_s3k_finishes_botanic_base PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "peek 4900 DFF2 00070000\n.*lockstep: 4900 frames bit-identical")
    add_test(NAME physics_original_does_not_finish_with_that_input
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4900 --stage 300:0:1:0:2:7:0 --physics original
                --script ${CMAKE_CURRENT_SOURCE_DIR}/recordings/s3k_physics_bb1.txt --peek-every 4900:DFF2:4)
    set_tests_properties(physics_original_does_not_finish_with_that_input PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 4900 DFF2 00000001\n")

    # Issue #208 ("sometimes the game freezes"): nothing hangs there with
    # SOLO. While the game has the buttons (1167-1385) CALL does nothing, as
    # any button does then (the pad record FFE04E stays 0); held on through
    # that, it brings the partner back once they are the player's again, and
    # the fight starts. Left waiting, the level runs on to its time limit and
    # the game's own warp back to WORLD ENTRANCE (zone 7).
    add_test(NAME tether_solo_call_in_the_arena_lockout_does_nothing
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 --lockstep ${_bb5_arena} --press 1200:a:100
                --tether-partner solo --peek-every 1250:E04E:1 --peek-every 2100:AECF:1 --peek-every 2100:C21C:2)
    set_tests_properties(tether_solo_call_in_the_arena_lockout_does_nothing PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1250 E04E 00\n.*peek 2100 AECF 14\npeek 2100 C21C 2E20\n.*lockstep: 2100 frames bit-identical")
    add_test(NAME tether_solo_call_held_through_the_lockout_starts_the_fight
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 --lockstep ${_bb5_arena} --press 1120:a:400
                --tether-partner solo --peek-every 2100:AECF:1 --peek-every 2100:C21C:2)
    set_tests_properties(tether_solo_call_held_through_the_lockout_starts_the_fight PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 2100 AECF 0E\npeek 2100 C21C 2E30\n.*lockstep: 2100 frames bit-identical")
    add_test(NAME tether_solo_left_waiting_at_botanic_base_boss_runs_to_time_over
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 38500 ${_bb5_arena} --tether-partner solo
                --peek-every 36000:DFF2:2 --peek-every 38500:DFF2:2)
    set_tests_properties(tether_solo_left_waiting_at_botanic_base_boss_runs_to_time_over PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "peek 36000 DFF2 0000\n.*peek 38500 DFF2 0007")
    foreach(_p normal follow tour)
        add_test(NAME tether_${_p}_gives_no_hint_at_botanic_base_boss
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 ${_bb5_arena} --tether-partner ${_p}
                    --peek-every 2100:C21C:2)
        set_tests_properties(tether_${_p}_gives_no_hint_at_botanic_base_boss PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 2100 C21C 2E30" FAIL_REGULAR_EXPRESSION "tether: hint")
    endforeach()
    add_test(NAME tether_solo_hint_stops_once_call_brings_the_partner
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 ${_bb5_arena} --press 1500:a:60 --tether-partner solo
                --peek-every 3000:C21C:2)
    set_tests_properties(tether_solo_hint_stops_once_call_brings_the_partner PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "at frame 1402\n.*peek 3000 C21C 2E30" FAIL_REGULAR_EXPRESSION "at frame 2302")
    # And the fight can be won: jumps from frame 2000 on, the robot one hit
    # from the end (FFB4BC), and it is beaten; the level is cleared (FFC21C
    # bit 0) with the partner sent away again (state $14).
    set(_bb5_fight --poke 2600:B4BC:01)
    foreach(_f RANGE 2000 4920 40)
        math(EXPR _i "((${_f} - 2000) / 240) % 2")
        if(_i EQUAL 0)
            list(APPEND _bb5_fight --press ${_f}:right+c:20)
        else()
            list(APPEND _bb5_fight --press ${_f}:left+c:20)
        endif()
    endforeach()
    add_test(NAME tether_tour_wins_botanic_base_boss
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 5000 --lockstep ${_bb5_arena} ${_bb5_fight}
                --tether-partner tour --peek-every 5000:B4BC:1 --peek-every 5000:AECF:1 --peek-every 5000:C21C:2)
    set_tests_properties(tether_tour_wins_botanic_base_boss PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "peek 5000 B4BC 00\npeek 5000 AECF 14\npeek 5000 C21C 2E31\n.*lockstep: 5000 frames bit-identical")
    # AMAZING ARENA 5, walked to the right from the start: a weighted spring
    # that gives way under two, and throws both up the shaft. With the
    # partner away, Knuckles alone would stand on it for ever (y 0xB46, its
    # count FFB2F5 at 1): SOLO did, in 0.18.0 (issue #206). SOLO and TOUR
    # count him twice and it throws him up, as it throws both (y 0xA2B at
    # frame 1400), the partner still away.
    set(_aa5_walk --level-select --stage 300:2:5:0:2:7:0 --press 800:right:300)
    foreach(_p tour solo)
        add_test(NAME tether_${_p}_takes_amazing_arena_spring_meant_for_two
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1400 --lockstep ${_aa5_walk} --tether-partner ${_p}
                    --peek-every 1400:AD54:2 --peek-every 1400:AE0F:1)
        set_tests_properties(tether_${_p}_takes_amazing_arena_spring_meant_for_two PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 1400 AD54 0A2B\npeek 1400 AE0F 14\n.*lockstep: 1400 frames bit-identical")
    endforeach()
    # Its floating platform (x 0x530) waits for both to stand on it before it
    # carries them along its track: SOLO and TOUR, Knuckles alone rides it to
    # x 0xA30 as the pair does (in 0.18.0 SOLO it stayed and he walked off it
    # at x 0x6F2).
    set(_aa5_platform --level-select --stage 300:2:5:0:2:7:0
        --poke 900:AD50:04 --poke 900:AD51:80 --poke 900:AD54:0A --poke 900:AD55:E0
        --poke 900:AE10:04 --poke 900:AE11:70 --poke 900:AE14:0A --poke 900:AE15:E0 --press 1000:right:200)
    foreach(_p tour solo)
        add_test(NAME tether_${_p}_rides_amazing_arena_platform_meant_for_two
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep ${_aa5_platform} --tether-partner ${_p}
                    --peek-every 1500:AD50:2 --peek-every 1500:AE0F:1)
        set_tests_properties(tether_${_p}_rides_amazing_arena_platform_meant_for_two PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "peek 1500 AD50 0A30\npeek 1500 AE0F 14\n.*lockstep: 1500 frames bit-identical")
    endforeach()
    # Issue #216: AMAZING ARENA 1 with PARTNER SOLO and the SPEED SHOES
    # cheat stopped 2 s in (the level clock FFE010 stuck at 0x86, the 68K in
    # the game's exception loop at $880B2E): the cheat wrote FFADFC, which
    # there is the partner's own object +$34, and held the partner's shrink
    # going until its size was 0 and the game divided by it ($928F40). The
    # cheat now writes each character's status object (+$3A) wherever it is:
    # the clock runs on to 0x2EA, and Knuckles, holding right, is at x 0x6F2
    # by frame 1000 (0x45E without speed shoes; 0x28D, stopped, on 0.18.1).
    add_test(NAME cheat_speed_shoes_in_amazing_arena_1_with_solo_keeps_running
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep
                --level-select --stage 300:2:1:0:2:7:0 --tether-partner solo --cheat speed --press 700:right:2000
                --peek-every 500:AD10:2 --peek-every 500:E010:2)
    set_tests_properties(cheat_speed_shoes_in_amazing_arena_1_with_solo_keeps_running PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 1000 AD10 06F2\npeek 1000 E010 00D6\npeek 1500 AD10 06F2\npeek 1500 E010 02EA\n.*lockstep: 1500 frames bit-identical")
    # ZONE TOUR with PARTNER NONE plays as TOUR, not as SOLO.
    add_test(NAME zone_tour_partner_none_lends_the_partner
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep --zone-tour 3:0:2:7:0:none)
    set_tests_properties(zone_tour_partner_none_lends_the_partner PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "tether: partner TOUR from frame [0-9]+\n.*reached mode 0018 zone 0 level 5.*lockstep: 1500 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "partner SOLO")
    # The recorded run that finishes BOTANIC BASE 1, SOLO from frame 3000:
    # the goal is reached (FFFDC5 up by frame 3500), the level hands over to
    # the lobby as before (zone 7 by 4700), where the partner is the game's
    # again, and lockstep holds throughout.
    add_test(NAME tether_solo_finishes_a_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4700 --lockstep
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt --tether-at 3000:0:2
                --peek-every 3100:AE0F:1 --peek-every 3500:FDC5:1 --peek-every 4700:DFF2:2)
    set_tests_properties(tether_solo_finishes_a_level PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "peek 3100 AE0F 14\n.*peek 3500 FDC5 FF\n.*peek 4700 DFF2 0007\n.*lockstep: 4700 frames bit-identical")
    # PARTNER NONE (issue #55). From LEVEL SELECT, BOTANIC BASE 1 alone: the
    # session plays SOLO whatever GAMEPLAY says (FOLLOW here), so Espio is
    # sent away and not drawn, as in tether_solo_leaves_the_player_alone, and
    # lockstep holds.
    add_test(NAME level_select_partner_none_plays_alone
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1000 --lockstep --level-select-none
                --stage 300:0:1:0:2:7:0 --press 880:right:200 --tether-partner follow --sprites-log 1000
                --peek-every 1000:AE0C:2 --peek-every 1000:AE0F:1 --peek-every 1000:FCEA:1)
    set_tests_properties(level_select_partner_none_plays_alone PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "tether: partner SOLO from frame 300\n.*bank   2 frame .*peek 1000 AE0C 3460\npeek 1000 AE0F 14\npeek 1000 FCEA 04\n.*lockstep: 1000 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "bank   7 frame|bank  15 frame|bank  29 frame")
    # And once the session is over, GAMEPLAY's own setting is back. Alone, a
    # hit without rings is fatal, and a death sends the player to the lobby
    # (Chaotix has no lives), which ends the session: random play with the
    # rings kept at none dies at frame 1948, and from then the partner is
    # FOLLOW again.
    set(_no_rings "")
    foreach(_f RANGE 400 2000 50)
        list(APPEND _no_rings --poke ${_f}:E009:00)
    endforeach()
    add_test(NAME level_select_partner_none_ends_with_the_session
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2100 --lockstep --level-select-none
                --stage 300:0:1:0:2:7:0 --fuzz 5:700:6000 ${_no_rings} --tether-partner follow)
    set_tests_properties(level_select_partner_none_ends_with_the_session PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "tether: partner SOLO from frame 300\n.*level select: the level is over at frame 1948 \\(mode 0018 zone 7 level 0\\).*tether: partner FOLLOW from frame 1948\n.*lockstep: 2100 frames bit-identical")
    # The lobby shortcut's NONE: the walk into BOTANIC BASE above, and the
    # level starts with the game's partner (Espio, FFE03A = 7 x 4) sent away
    # as SOLO does it, whatever GAMEPLAY says.
    add_test(NAME lobby_shortcut_partner_none_plays_the_attractions_alone
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2600 --lockstep ${LOBBY_WALK}
                --lobby-partner none --lobby-time 3 --tether-partner follow --sprites-log 2600
                --peek-every 2600:E038:4 --peek-every 2600:DFF2:6 --peek-every 2600:AE0F:1 --peek-every 2600:FCEA:1)
    set_tests_properties(lobby_shortcut_partner_none_plays_the_attractions_alone PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "tether: partner SOLO from frame 0\n.*bank   2 frame .*peek 2600 E038 0008001C\npeek 2600 DFF2 000000010006\npeek 2600 AE0F 14\npeek 2600 FCEA 04\n.*lockstep: 2600 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "bank   7 frame|bank  15 frame|bank  29 frame")

    # Long play in each mode with random input: no divergence between the
    # interpreter and the recompiled code, and the level still running at the
    # end (game mode $18, BOTANIC BASE 1).
    foreach(_m "weak:follow" "strong:solo" "strong:normal")
        string(REPLACE ":" ";" _p "${_m}")
        list(GET _p 0 _st)
        list(GET _p 1 _pa)
        add_test(NAME tether_${_st}_${_pa}_plays_6000_frames
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 6000 --lockstep --stage 300:0:1:0:2:7:0
                    --fuzz 43:700:6000 --tether-strength ${_st} --tether-partner ${_pa}
                    --peek-every 6000:DFDE:2 --peek-every 6000:DFF2:4)
        set_tests_properties(tether_${_st}_${_pa}_plays_6000_frames PROPERTIES TIMEOUT 900
            PASS_REGULAR_EXPRESSION "peek 6000 DFDE 0018\npeek 6000 DFF2 00000001\n.*lockstep: 6000 frames bit-identical")
    endforeach()

    # Controller rumble (issue #194, frontend/rumble.h, docs/RUMBLE.md).
    # --rumble-log prints what the front end would rumble for. The recorded
    # run bounces on two springs (the player, then the partner a few frames
    # later), breaks a monitor and defeats three enemies in BOTANIC BASE 1
    # (the score goes up by 100 each time); then, standing still with 40
    # rings in the next level, the characters are hit by an enemy and lose
    # all 40, and later 6 more: a hit and its rings on the same frame, each
    # felt once. Lockstep holds.
    add_test(NAME rumble_enemies_hits_and_rings_of_a_recorded_run
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 8600 --lockstep --rumble-log
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run_giant_ring.txt)
    set_tests_properties(rumble_enemies_hits_and_rings_of_a_recorded_run PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION
        "rumble 1704 spring player 1 low 2000 high 5800 ms 80\nrumble 1712 spring partner 1 [^\n]*\nrumble 2257 enemy both 1 low 2400 high 6000 ms 90\nrumble 2297 spring player 1 [^\n]*\nrumble 2301 spring partner 1 [^\n]*\nrumble 2643 monitor player 1 low 2C00 high 4000 ms 70\nrumble 2656 enemy both 1 [^\n]*\nrumble 2773 enemy both 1 [^\n]*\nrumble 7780 hurt player 1 low 7000 high 5000 ms 220\nrumble 7780 rings player 40 [^\n]*\nrumble 8504 hurt player 1 [^\n]*\nrumble 8504 rings player 6 [^\n]*\n.*rumble: 12 pulse\\(s\\) at Light\n.*lockstep: 8600 frames bit-identical")
    # STRONG asks for more of the same; OFF for nothing, though the events
    # are still seen.
    add_test(NAME rumble_strong_and_off
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2800 --rumble-log --rumble strong
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run_giant_ring.txt)
    set_tests_properties(rumble_strong_and_off PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 2257 enemy both 1 low 3F00 high A800 ms 112\n.*rumble: 8 pulse\\(s\\) at Strong")
    add_test(NAME rumble_off_asks_for_nothing
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2800 --rumble-log --rumble off
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run_giant_ring.txt)
    set_tests_properties(rumble_off_asks_for_nothing PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 2257 enemy both 1 low 0000 high 0000 ms 0\n.*rumble: 0 pulse\\(s\\) at Off")
    # Two players: the partner, player 2's, is hit with no rings (random
    # play on pad 1); the player's character, player 1's, is sent towards the
    # screen by it, felt by player 1.
    add_test(NAME rumble_the_partners_hit_is_player_twos
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1700 --lockstep --rumble-log
                --stage 300:0:1:0:2:7:1 --fuzz 2:700:6000)
    set_tests_properties(rumble_the_partners_hit_is_player_twos PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1659 approach player 1 [^\n]*\nrumble 1659 hurt partner 1 [^\n]*\n.*lockstep: 1700 frames bit-identical")
    # The ring tether: random play in BOTANIC BASE 1 pulls it hard and then
    # past its limit, three frames in a row (FFFCE2 0xD9, 0x100, -1): felt
    # rising, band by band. A moment later it is pulled again, to band 2.
    # Around it two bounces (issue #194's third list): at 1851 the tether
    # catches Knuckles falling from the ledge Espio stands on (0x57 px
    # below), at 1874 Espio dangling below Knuckles climbing a wall.
    add_test(NAME rumble_the_tether_pulled_hard
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1900 --lockstep --rumble-log
                --stage 300:0:1:0:2:7:0 --fuzz 7:700:6000)
    set_tests_properties(rumble_the_tether_pulled_hard PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION
        "rumble 1824 tether both 1 low 1600 high 0000 ms 50\nrumble 1825 tether both 2 low 2400 high 1000 ms 70\nrumble 1826 tether both 3 low 4000 high 2800 ms 110\nrumble 1851 bounce [^\n]*\nrumble 1853 tether both 1 [^\n]*\nrumble 1854 tether both 2 [^\n]*\nrumble 1874 bounce [^\n]*\n.*rumble: 7 pulse\\(s\\)")
    # The attract demo pulls the tether hard too (FFFCE2 0x100 at frame
    # 7782), and none of it is felt: the demo plays itself.
    add_test(NAME rumble_nothing_in_the_attract_demo
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 11000 --rumble-log --peek-every 7782:FCE2:2)
    set_tests_properties(rumble_nothing_in_the_attract_demo PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek 7782 FCE2 0100\n.*rumble: 0 pulse\\(s\\)" FAIL_REGULAR_EXPRESSION "rumble [0-9]+ ")
    # Paused (Start at frame 1000, again at 1100; the sound driver's pause
    # flag is up in between), a score that goes up is not felt, during the
    # pause or after it. The same score unpaused is felt as an enemy.
    set(RUMBLE_PAUSE --frames 1200 --rumble-log --stage 300:0:1:0:2:7:0 --press 880:right:400 --poke 1050:E00D:64)
    add_test(NAME rumble_a_score_unpaused_is_felt
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" ${RUMBLE_PAUSE})
    set_tests_properties(rumble_a_score_unpaused_is_felt PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1051 enemy both 1 [^\n]*\n.*rumble: 1 pulse")
    add_test(NAME rumble_nothing_while_paused
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" ${RUMBLE_PAUSE} --press 1000:start --press 1100:start
                --peek-z80-every 1050:1C10:1)
    set_tests_properties(rumble_nothing_while_paused PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "peek-z80 1050 1C10 02\n.*rumble: 0 pulse\\(s\\)" FAIL_REGULAR_EXPRESSION "rumble [0-9]+ ")
    # Rumble only reads the machine: with it on (STRONG), random play gives
    # exactly the frames it gave before rumble existed (the golden hashes of
    # tether_off_leaves_botanic_base_as_it_was).
    add_test(NAME rumble_on_leaves_the_game_as_it_was
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 6000 --stage 300:0:1:0:2:7:0 --fuzz 43:700:6000
                --rumble-log --rumble strong
                --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/tether_off_bb1_fuzz_every50.txt)
    set_tests_properties(rumble_on_leaves_the_game_as_it_was PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1450 enemy both 1 .*matches golden" FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")

    # Issue #194's second list: events told by the sound the game asks for
    # and the code that asks (rumble::kSites), and a character sent towards
    # the screen. Frames and pictures in docs/RUMBLE.md.
    #
    # Into the giant ring with 50 rings (FFE009 set at frame 3100): the
    # player jumps in at the goal (3425), and after the tally the warp to the
    # special stage (4048).
    add_test(NAME rumble_into_the_giant_ring
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4200 --lockstep --rumble-log --poke 3100:E009:32
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run_giant_ring.txt)
    set_tests_properties(rumble_into_the_giant_ring PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 2773 enemy [^\n]*\nrumble 3425 warp player 1 low 5800 high 3800 ms 420\nrumble 4048 warp both 1 [^\n]*\n.*rumble: 10 pulse\\(s\\) at Light\n.*lockstep: 4200 frames bit-identical")
    # Random play in BOTANIC BASE 1: the player throws the partner (1142),
    # revs a spin dash (2873; the computer's partner copying it is not felt),
    # and is hit with no rings (3629): the partner is sent away towards the
    # screen, drawn larger and larger, and comes back later.
    add_test(NAME rumble_a_throw_a_spin_dash_and_the_partner_towards_the_screen
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3700 --lockstep --rumble-log
                --stage 300:0:1:0:2:7:0 --fuzz 3:700:5000)
    set_tests_properties(rumble_a_throw_a_spin_dash_and_the_partner_towards_the_screen PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 1142 throw player 1 low 3400 high 2000 ms 110\nrumble 2038 enemy [^\n]*\nrumble 2873 spindash player 1 low 1000 high 2400 ms 60\n.*rumble 3629 hurt player 1 [^\n]*\nrumble 3629 approach partner 1 low 5000 high 2400 ms 400\n.*lockstep: 3700 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "spindash partner")
    # BOTANIC BASE 5's boss beaten at 4403: its explosions, one every 16
    # frames and then every 8, felt as a beat of one every 16 at most.
    add_test(NAME rumble_a_bosss_explosions_are_a_beat
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4720 --rumble-log ${_bb5_arena} ${_bb5_fight}
                --tether-partner tour)
    set_tests_properties(rumble_a_bosss_explosions_are_a_beat PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 4405 explosion both 1 low 6800 high 7800 ms 130\nrumble 4424 explosion [^\n]*\nrumble 4440 explosion [^\n]*\n.*rumble 4680 explosion [^\n]*\nrumble 4696 explosion [^\n]*\n.*rumble: [0-9]+ pulse")
    # The final battle's boss put in the state it ends in (FFB1EF): its
    # explosions, one every 32 frames.
    add_test(NAME rumble_the_final_bosss_explosions
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2700 --lockstep --rumble-log --zone-tour 16:0:2:7:6
                --poke 2400:B1EF:28)
    set_tests_properties(rumble_the_final_bosss_explosions PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 2432 explosion both 1 [^\n]*\nrumble 2464 explosion [^\n]*\nrumble 2496 explosion [^\n]*\n.*lockstep: 2700 frames bit-identical")
    # Special stages from the stage select (game mode 0x20), random play: a
    # bomb (2362), a bumper (2736) and COURSE OUT (3165); in another, a
    # bumper (1192) and a spiked ball (1696). The rings and jumps are not felt.
    add_test(NAME rumble_special_stage_bomb_bumper_and_course_out
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --lockstep --rumble-log
                --stage 300:10:0:0:3:0:0 --fuzz 1:700:3600)
    set_tests_properties(rumble_special_stage_bomb_bumper_and_course_out PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 2362 mine both 1 low 7000 high 4800 ms 200\nrumble 2736 bumper both 1 low 2800 high 6000 ms 90\nrumble 3165 leave both 1 low 4000 high 2000 ms 350\n.*rumble: 3 pulse\\(s\\) at Light\n.*lockstep: 3200 frames bit-identical")
    add_test(NAME rumble_special_stage_spiked_ball
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1700 --rumble-log
                --stage 300:10:5:0:3:0:0 --fuzz 1:700:3600)
    set_tests_properties(rumble_special_stage_spiked_ball PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1192 bumper both 1 [^\n]*\nrumble 1696 mine both 1 [^\n]*\n.*rumble: 2 pulse\\(s\\)")
    # The bonus stage from a level (its ring at 1001, as in
    # bonus_stage_from_a_level_is_widescreen): a block that throws the
    # character back (1517) and the EXIT (2153). From the stage select (game
    # mode 0x50): a block (678) and spikes (796).
    add_test(NAME rumble_bonus_stage_from_a_level
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2200 --lockstep --rumble-log ${BONUS_FROM_LEVEL}
                --fuzz 3:1100:2200)
    set_tests_properties(rumble_bonus_stage_from_a_level PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 1001 warp both 1 [^\n]*\n.*rumble 1517 bumper both 1 [^\n]*\nrumble 2153 leave both 1 [^\n]*\n.*rumble: 3 pulse\\(s\\) at Light\n.*lockstep: 2200 frames bit-identical")
    add_test(NAME rumble_bonus_stage_spikes
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 820 --rumble-log --stage 300:9:0:0:3:0:0 --fuzz 1:500:3000)
    set_tests_properties(rumble_bonus_stage_spikes PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 678 bumper both 1 [^\n]*\nrumble 796 mine both 1 low 7000 high 4800 ms 200\n.*rumble: 2 pulse\\(s\\)")
    # The lobby, walking right: the selector's star bumper (1326), then the
    # dash panel, held from when it starts to carry the two (1792) to the
    # launch into the sky (1898), and nothing after.
    add_test(NAME rumble_lobby_selector_and_dash_panel
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1990 --lockstep --rumble-log
                --stage 300:7:0:0:2:7:0 --press 600:right:2600)
    set_tests_properties(rumble_lobby_selector_and_dash_panel PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 1326 bumper both 1 low 2800 high 6000 ms 90\nrumble 1792 dash both 1 low 1800 high 0C00 ms 150\nrumble 1796 dash [^\n]*\n.*rumble 1896 dash [^\n]*\nrumble 1898 launch both 1 low 6000 high 5000 ms 300\n.*rumble: 29 pulse\\(s\\) at Light\n.*lockstep: 1990 frames bit-identical")
    # The lobby's Combi Catcher: the capsule explodes seven times, every 16
    # frames, before it lets its character out.
    add_test(NAME rumble_the_lobbys_capsule_explodes
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2900 --rumble-log --stage 300:7:0:0:2:7:0
                --press 600:right:200 --press 1100:left:35 --press 1300:down:10)
    set_tests_properties(rumble_the_lobbys_capsule_explodes PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 2711 capsule both 1 low 4400 high 5800 ms 110\nrumble 2727 capsule [^\n]*\nrumble 2743 capsule [^\n]*\nrumble 2759 capsule [^\n]*\nrumble 2775 capsule [^\n]*\nrumble 2791 capsule [^\n]*\nrumble 2807 capsule [^\n]*\n.*rumble: 7 pulse\\(s\\)")
    # The INTRODUCTION (game mode 0x58): Knuckles' spin dash (2981), then the
    # capsule holding Espio explodes five times (3648 to 3712) before he is
    # let out.
    add_test(NAME rumble_the_introductions_capsule_explodes
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3800 --lockstep --rumble-log ${_intro_story})
    set_tests_properties(rumble_the_introductions_capsule_explodes PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 2981 spindash player 1 [^\n]*\nrumble 3648 capsule both 1 [^\n]*\nrumble 3664 capsule [^\n]*\nrumble 3680 capsule [^\n]*\nrumble 3696 capsule [^\n]*\nrumble 3712 capsule [^\n]*\n.*rumble: 6 pulse\\(s\\) at Light\n.*lockstep: 3800 frames bit-identical")
    # TECHNO TOWER 5's driller (issue #194's third list): the two are put
    # beside it (x 0x170, y 0xEC0) and jump on; it drives off, reaches the
    # wall and drills it from 1602 to 2114 (a pulse every 4 frames, held),
    # then breaks down: its first explosion (2145) a heavy knock, the next
    # five every 30 frames a beat. Riding it to the wall is not felt; nothing
    # else is (135 pulses: 129 drilling, 1 + 5 explosions). Lockstep holds.
    set(_tt5_driller --stage 300:3:5:0:2:7:0
        --poke 1000:AED0:01 --poke 1000:AED1:70 --poke 1000:AED4:0E --poke 1000:AED5:C0
        --poke 1000:AF90:01 --poke 1000:AF91:60 --poke 1000:AF94:0E --poke 1000:AF95:C0
        --press 1040:right:40 --press 1050:c:20)
    add_test(NAME rumble_techno_towers_driller_drills_and_blows_up
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2400 --lockstep --rumble-log ${_tt5_driller})
    set_tests_properties(rumble_techno_towers_driller_drills_and_blows_up PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION "rumble 1602 drill both 1 low 2400 high 3400 ms 150\nrumble 1606 drill [^\n]*\n.*rumble 2110 drill [^\n]*\nrumble 2114 drill [^\n]*\nrumble 2145 drillblast both 1 low 9000 high A000 ms 400\nrumble 2175 explosion both 1 [^\n]*\nrumble 2205 explosion [^\n]*\nrumble 2235 explosion [^\n]*\nrumble 2265 explosion [^\n]*\nrumble 2295 explosion [^\n]*\n.*rumble: 135 pulse\\(s\\) at Light\n.*lockstep: 2400 frames bit-identical")
    # Not the driller: TECHNO TOWER 1's lift (its sound 0x66 every frame it
    # climbs, 1290-1418) with Knuckles running into the walls beside it, and
    # TECHNO TOWER 4's missile turret, whose explosions ask for the same
    # sound (0x3B) from the same place ($8BCBDA) as the driller's: neither
    # is felt as one. The lift is felt as itself (issue #194's third list):
    # held while it climbs (state 0xC from frame 1289), 33 pulses to 1417,
    # and nothing once it stops.
    set(_tt1_lift --stage 300:3:1:0:2:7:0 --press 850:right:2200)
    add_test(NAME rumble_techno_towers_lift_is_not_a_driller
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --lockstep --rumble-log ${_tt1_lift})
    set_tests_properties(rumble_techno_towers_lift_is_not_a_driller PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1289 lift both 1 low 1400 high 0C00 ms 150\nrumble 1293 lift [^\n]*\n.*rumble 1417 lift [^\n]*\n.*rumble: 33 pulse\\(s\\) at Light\n.*lockstep: 3000 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "rumble [0-9]+ drill")
    add_test(NAME rumble_techno_towers_turret_explosions_are_not_a_driller
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1300 --rumble-log --sound-log --stage 300:3:4:0:2:7:0
                --poke 1000:AD50:02 --poke 1000:AD51:40 --poke 1000:AD54:07 --poke 1000:AD55:B0
                --poke 1000:AE10:02 --poke 1000:AE11:40 --poke 1000:AE14:07 --poke 1000:AE15:B0)
    set_tests_properties(rumble_techno_towers_turret_explosions_are_not_a_driller PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "soundcall 1105 3B from 8BCBDA .*soundcall 1274 3B from 8BCBDA .*rumble: 2 pulse\\(s\\)"
        FAIL_REGULAR_EXPRESSION "rumble [0-9]+ (drill|explosion)")
    # Issue #194's third list. MARINA MADNESS 4's switch that lowers the
    # ships (object 0x234 at x 0x1C7, y 0x300; the two put on it on frame
    # 1100): pressed at 1112 (a click), the ships going down from 1234 to
    # 1362 (held), then nothing.
    set(_mm4_ships --stage 300:4:4:0:2:7:0
        --poke 1100:AD90:01 --poke 1100:AD91:C7 --poke 1100:AD94:02 --poke 1100:AD95:E0
        --poke 1100:AE50:01 --poke 1100:AE51:B0 --poke 1100:AE54:02 --poke 1100:AE55:E0)
    add_test(NAME rumble_marina_madness_switch_lowers_the_ships
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1450 --lockstep --rumble-log ${_mm4_ships})
    set_tests_properties(rumble_marina_madness_switch_lowers_the_ships PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1112 switch both 1 low 1800 high 2800 ms 60\nrumble 1234 ships both 1 low 1C00 high 1000 ms 150\nrumble 1238 ships [^\n]*\n.*rumble 1362 ships [^\n]*\n.*rumble: 34 pulse\\(s\\) at Light\n.*lockstep: 1450 frames bit-identical")
    # AMAZING ARENA 5's weighted spring (the walk above): it sinks under the
    # two (held, 1061-1089) and throws them up (a launch at 1093), three
    # times as they land back on it; nothing while it rises back empty.
    add_test(NAME rumble_amazing_arena_weighted_spring_presses_then_throws
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1400 --lockstep --rumble-log ${_aa5_walk})
    set_tests_properties(rumble_amazing_arena_weighted_spring_presses_then_throws PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1061 press both 1 low 1800 high 2000 ms 150\n(rumble 10[6-8][0-9] press [^\n]*\n)*rumble 1093 launch both 1 low 6000 high 5000 ms 300\nrumble 1201 press [^\n]*\n.*rumble 1233 launch [^\n]*\nrumble 1341 press [^\n]*\n.*rumble 1373 launch [^\n]*\n.*rumble: 27 pulse\\(s\\) at Light\n.*lockstep: 1400 frames bit-identical")
    # Its saucer (the platform above): a light hum from 1106, as it starts
    # along its track, to 1366, where it stops at x 0xA30; not before, while
    # it waits for the two (the tether at 910 is the pokes).
    add_test(NAME rumble_amazing_arena_saucer_hums_while_it_carries
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep --rumble-log ${_aa5_platform})
    set_tests_properties(rumble_amazing_arena_saucer_hums_while_it_carries PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 910 tether [^\n]*\nrumble 1106 saucer both 1 low 1000 high 0C00 ms 150\nrumble 1110 saucer [^\n]*\n.*rumble 1366 saucer [^\n]*\n.*rumble: 67 pulse\\(s\\) at Light\n.*lockstep: 1500 frames bit-identical")
    # AMAZING ARENA 1's light switch (object 0x248 at x 0x6F0, y 0xFAE):
    # the two held below it, then on it, Knuckles pushing it for 40 frames
    # (its sound every frame, 1301-1340): one click.
    set(_aa1_switch --stage 300:2:1:0:2:7:0 --press 1290:right:80)
    foreach(_f RANGE 1200 1290 10)
        list(APPEND _aa1_switch --poke ${_f}:AD10:06 --poke ${_f}:AD11:A0 --poke ${_f}:AD14:0F --poke ${_f}:AD15:40
                                --poke ${_f}:ADD0:06 --poke ${_f}:ADD1:90 --poke ${_f}:ADD4:0F --poke ${_f}:ADD5:40)
    endforeach()
    foreach(_f RANGE 1300 1339)
        list(APPEND _aa1_switch --poke ${_f}:AD10:06 --poke ${_f}:AD11:F0 --poke ${_f}:AD14:0F --poke ${_f}:AD15:AE
                                --poke ${_f}:ADD0:06 --poke ${_f}:ADD1:E0 --poke ${_f}:ADD4:0F --poke ${_f}:ADD5:AE)
    endforeach()
    add_test(NAME rumble_amazing_arena_light_switch_clicks_once
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1500 --lockstep --rumble-log --sound-log ${_aa1_switch})
    set_tests_properties(rumble_amazing_arena_light_switch_clicks_once PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "soundcall 1301 4A from 89FDDC [^\n]*\nrumble 1301 switch both 1 low 1800 high 2800 ms 60\n.*soundcall 1340 4A from 89FDDC .*rumble: 1 pulse\\(s\\) at Light\n.*lockstep: 1500 frames bit-identical")
    # The bonus stage's springs and monitors (stage select, random play):
    # seed 1 its springs at 1898 and 2098 (besides its block and spikes);
    # seed 7 the picture at 2590 and ten rings at 2904; seed 10 the 500
    # points at 830.
    foreach(_seed 1 7 10)
        if(_seed EQUAL 1)
            set(_expect "rumble 678 bumper [^\n]*\nrumble 796 mine [^\n]*\nrumble 1898 spring both 1 low 2000 high 5800 ms 80\nrumble 2098 spring [^\n]*\nrumble 2751 bumper [^\n]*\n.*rumble: 5 pulse")
        elseif(_seed EQUAL 7)
            set(_expect "rumble 2526 bumper [^\n]*\nrumble 2590 monitor both 1 low 2C00 high 4000 ms 70\nrumble 2904 monitor [^\n]*\n.*rumble: 5 pulse")
        else()
            set(_expect "rumble 830 monitor both 1 [^\n]*\nrumble 1000 bumper [^\n]*\n.*rumble: 4 pulse")
        endif()
        add_test(NAME rumble_bonus_stage_springs_and_monitors_${_seed}
            COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3000 --rumble-log --stage 300:9:0:0:3:0:0 --fuzz ${_seed}:500:3000)
        set_tests_properties(rumble_bonus_stage_springs_and_monitors_${_seed} PROPERTIES TIMEOUT 600
            PASS_REGULAR_EXPRESSION "${_expect}")
    endforeach()
    # BOTANIC BASE 1, random play then up from frame 1867: Knuckles climbs
    # a wall and stands on the ledge above while Espio hangs below on the
    # tether, bobbing: a bounce each time the tether catches him, about
    # every 37 frames (1879-2288), and nothing else but the two throws.
    set(_bb1_hang --stage 300:0:1:0:2:7:0 --fuzz 4:700:1866 --press 1867:up:400)
    add_test(NAME rumble_the_partner_bouncing_on_the_tether_below
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2300 --lockstep --rumble-log ${_bb1_hang})
    set_tests_properties(rumble_the_partner_bouncing_on_the_tether_below PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "rumble 1701 throw [^\n]*\nrumble 1879 bounce both 1 low 1C00 high 0800 ms 60\nrumble 1913 bounce [^\n]*\nrumble 1947 bounce [^\n]*\n.*rumble 2288 bounce [^\n]*\n.*rumble: 14 pulse\\(s\\) at Light\n.*lockstep: 2300 frames bit-identical")
    # ISOLATED ISLAND 2's small bridge (object 0x9C at x 0x830, y 0x270):
    # the two held beside it until it is loaded, then put on it curled up;
    # it gives way at 1246 (sound 0x31 from $89AE06). The bonus stage's blue
    # block asks for 0x31 too (seed 11, 1812, from $8BDB58): not felt.
    set(_ii2_bridge --stage 300:6:2:0:2:7:0
        --poke 1100:AD10:09 --poke 1100:AD11:00 --poke 1100:AD14:02 --poke 1100:AD15:50 --poke 1100:ADD0:08
        --poke 1100:ADD1:E8 --poke 1100:ADD4:02 --poke 1100:ADD5:50 --poke 1110:AD10:09 --poke 1110:AD11:00
        --poke 1110:AD14:02 --poke 1110:AD15:50 --poke 1110:ADD0:08 --poke 1110:ADD1:E8 --poke 1110:ADD4:02
        --poke 1110:ADD5:50 --poke 1120:AD10:09 --poke 1120:AD11:00 --poke 1120:AD14:02 --poke 1120:AD15:50
        --poke 1120:ADD0:08 --poke 1120:ADD1:E8 --poke 1120:ADD4:02 --poke 1120:ADD5:50 --poke 1130:AD10:09
        --poke 1130:AD11:00 --poke 1130:AD14:02 --poke 1130:AD15:50 --poke 1130:ADD0:08 --poke 1130:ADD1:E8
        --poke 1130:ADD4:02 --poke 1130:ADD5:50 --poke 1140:AD10:09 --poke 1140:AD11:00 --poke 1140:AD14:02
        --poke 1140:AD15:50 --poke 1140:ADD0:08 --poke 1140:ADD1:E8 --poke 1140:ADD4:02 --poke 1140:ADD5:50
        --poke 1150:AD10:09 --poke 1150:AD11:00 --poke 1150:AD14:02 --poke 1150:AD15:50 --poke 1150:ADD0:08
        --poke 1150:ADD1:E8 --poke 1150:ADD4:02 --poke 1150:ADD5:50 --poke 1160:AD10:09 --poke 1160:AD11:00
        --poke 1160:AD14:02 --poke 1160:AD15:50 --poke 1160:ADD0:08 --poke 1160:ADD1:E8 --poke 1160:ADD4:02
        --poke 1160:ADD5:50 --poke 1170:AD10:09 --poke 1170:AD11:00 --poke 1170:AD14:02 --poke 1170:AD15:50
        --poke 1170:ADD0:08 --poke 1170:ADD1:E8 --poke 1170:ADD4:02 --poke 1170:ADD5:50 --poke 1180:AD10:09
        --poke 1180:AD11:00 --poke 1180:AD14:02 --poke 1180:AD15:50 --poke 1180:ADD0:08 --poke 1180:ADD1:E8
        --poke 1180:ADD4:02 --poke 1180:ADD5:50 --poke 1190:AD10:09 --poke 1190:AD11:00 --poke 1190:AD14:02
        --poke 1190:AD15:50 --poke 1190:ADD0:08 --poke 1190:ADD1:E8 --poke 1190:ADD4:02 --poke 1190:ADD5:50
        --poke 1200:AD10:09 --poke 1200:AD11:00 --poke 1200:AD14:02 --poke 1200:AD15:50 --poke 1200:ADD0:08
        --poke 1200:ADD1:E8 --poke 1200:ADD4:02 --poke 1200:ADD5:50 --poke 1210:AD10:09 --poke 1210:AD11:00
        --poke 1210:AD14:02 --poke 1210:AD15:50 --poke 1210:ADD0:08 --poke 1210:ADD1:E8 --poke 1210:ADD4:02
        --poke 1210:ADD5:50 --poke 1220:AD10:09 --poke 1220:AD11:00 --poke 1220:AD14:02 --poke 1220:AD15:50
        --poke 1220:ADD0:08 --poke 1220:ADD1:E8 --poke 1220:ADD4:02 --poke 1220:ADD5:50 --poke 1230:AD10:09
        --poke 1230:AD11:00 --poke 1230:AD14:02 --poke 1230:AD15:50 --poke 1230:ADD0:08 --poke 1230:ADD1:E8
        --poke 1230:ADD4:02 --poke 1230:ADD5:50 --poke 1240:AD10:08 --poke 1240:AD11:34 --poke 1240:AD14:02
        --poke 1240:AD15:50 --poke 1240:ADD0:08 --poke 1240:ADD1:28 --poke 1240:ADD4:02 --poke 1240:ADD5:50
        --poke 1242:AD10:08 --poke 1242:AD11:34 --poke 1242:AD14:02 --poke 1242:AD15:50 --poke 1242:ADD0:08
        --poke 1242:ADD1:28 --poke 1242:ADD4:02 --poke 1242:ADD5:50 --poke 1244:AD10:08 --poke 1244:AD11:34
        --poke 1244:AD14:02 --poke 1244:AD15:50 --poke 1244:ADD0:08 --poke 1244:ADD1:28 --poke 1244:ADD4:02
        --poke 1244:ADD5:50 --poke 1246:AD10:08 --poke 1246:AD11:34 --poke 1246:AD14:02 --poke 1246:AD15:50
        --poke 1246:ADD0:08 --poke 1246:ADD1:28 --poke 1246:ADD4:02 --poke 1246:ADD5:50 --poke 1248:AD10:08
        --poke 1248:AD11:34 --poke 1248:AD14:02 --poke 1248:AD15:50 --poke 1248:ADD0:08 --poke 1248:ADD1:28
        --poke 1248:ADD4:02 --poke 1248:ADD5:50)
    add_test(NAME rumble_isolated_islands_bridge_gives_way
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1400 --lockstep --rumble-log --sound-log ${_ii2_bridge})
    set_tests_properties(rumble_isolated_islands_bridge_gives_way PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "soundcall 1246 31 from 89AE06 [^\n]*\nrumble 1246 crumble both 1 low 2800 high 3800 ms 90\n.*rumble: 1 pulse\\(s\\) at Light\n.*lockstep: 1400 frames bit-identical")
    add_test(NAME rumble_bonus_stage_blue_block_is_no_bridge
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 1900 --rumble-log --sound-log --stage 300:9:0:0:3:0:0 --fuzz 11:500:3000)
    set_tests_properties(rumble_bonus_stage_blue_block_is_no_bridge PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "soundcall 1812 31 from 8BDB58 " FAIL_REGULAR_EXPRESSION "rumble [0-9]+ crumble")
    # Rumble on changes nothing in the lobby, the special stage, the
    # INTRODUCTION, on the driller or the third list's machines, switches
    # and bounces either: the same frames (and save states) as with it off.
    foreach(_case lobby special intro driller lift ships spring saucer switch bounce bridge)
        if(_case STREQUAL "lobby")
            set(_args --frames 1990 --stage 300:7:0:0:2:7:0 --press 600:right:2600)
        elseif(_case STREQUAL "driller")
            set(_args --frames 2400 ${_tt5_driller})
        elseif(_case STREQUAL "special")
            set(_args --frames 3200 --stage 300:10:0:0:3:0:0 --fuzz 1:700:3600)
        elseif(_case STREQUAL "lift")
            set(_args --frames 1500 ${_tt1_lift})
        elseif(_case STREQUAL "ships")
            set(_args --frames 1450 ${_mm4_ships})
        elseif(_case STREQUAL "spring")
            set(_args --frames 1400 ${_aa5_walk})
        elseif(_case STREQUAL "saucer")
            set(_args --frames 1500 ${_aa5_platform})
        elseif(_case STREQUAL "switch")
            set(_args --frames 1400 ${_aa1_switch})
        elseif(_case STREQUAL "bounce")
            set(_args --frames 2300 ${_bb1_hang})
        elseif(_case STREQUAL "bridge")
            set(_args --frames 1400 ${_ii2_bridge})
        else()
            set(_args --frames 3800 ${_intro_story})
        endif()
        add_test(NAME rumble_on_and_off_play_the_same_${_case}
            COMMAND ${CMAKE_COMMAND} -DHEADLESS=$<TARGET_FILE:chaotix_headless> -DROM=${CHAOTIX_ROM}
                    "-DARGS=${_args}" -P ${CMAKE_CURRENT_SOURCE_DIR}/rumble_on_off_same.cmake)
        set_tests_properties(rumble_on_and_off_play_the_same_${_case} PROPERTIES TIMEOUT 900
            PASS_REGULAR_EXPRESSION "same: [0-9]+ hashes")
    endforeach()

    # Speedrun tools (issue #47, frontend/speedrun.h, docs/SPEEDRUN.md).
    # The recorded run finishes BOTANIC BASE 1 at the goal: the goal flag
    # FFFDC5 goes up on frame 3423 and the clock on the HUD stops there (the
    # time attack test above: 0'34"66). The run's split is taken once, as
    # that clock settles, with that time as the level's and the game time;
    # the progress byte the level end moves on later does not split again.
    # The timer only reads the machine: lockstep holds.
    add_test(NAME speedrun_splits_a_finished_level_once
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 4800 --lockstep --speedrun-start 800
                --replay-input ${CMAKE_CURRENT_SOURCE_DIR}/recordings/finished_run.txt)
    set_tests_properties(speedrun_splits_a_finished_level_once PROPERTIES TIMEOUT 900
        PASS_REGULAR_EXPRESSION
        "speedrun: split 1 BOTANIC BASE 1 at frame 3426, level 0'34\"66 \\(2080 frames\\), game time 0'34\"66 \\(2080 frames\\).*speedrun: 1 split\\(s\\), game time 0'34\"66.*livesplit: block \"CHAOTIX_LIVESPLIT\" version 1 size 72, work RAM found, state 1, run 1, 1 split\\(s\\), game time 2080 frames.*lockstep: 4800 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "split 2 ")
    # A run starts on its own when START on DATA LOAD hands over to the game
    # (mode 0x60 -> INTRODUCTION's 0x58 on frame 2301), and the game runs as
    # it did: lockstep bit-identical with the timer following it.
    add_test(NAME speedrun_starts_when_data_load_hands_over
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 3200 --lockstep --speedrun ${_script})
    set_tests_properties(speedrun_starts_when_data_load_hands_over PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "speedrun: run started at frame 2301\n.*lockstep: 3200 frames bit-identical"
        FAIL_REGULAR_EXPRESSION "run reset")
    # The overlays are drawn over a copy of the picture: every frame of the
    # lobby walk hashes as it always has with the timer running and the input
    # display drawn into the shots, and the display changes no pixel outside
    # its box.
    add_test(NAME speedrun_overlays_leave_the_frames_alone
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 2600 ${LOBBY_WALK} --speedrun-start 400
                --input-display --shot 700,1500 --out ${CMAKE_CURRENT_BINARY_DIR}
                --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/lobby_walk_every50.txt)
    set_tests_properties(speedrun_overlays_leave_the_frames_alone PROPERTIES TIMEOUT 600
        PASS_REGULAR_EXPRESSION "input display: drawn on 2 shots, [1-9][0-9]* pixels inside its box, 0 outside"
        FAIL_REGULAR_EXPRESSION "DOES NOT MATCH")

    # Long-running validation (-DCHAOTIX_LONG_TESTS=ON, ctest -L long): full attract sequence.
    if(CHAOTIX_LONG_TESTS)
    add_test(NAME lockstep_attract_long COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 36000 --lockstep)
    add_test(NAME lockstep_attract_widescreen_long COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 36000 --wide 53 --lockstep)
    add_test(NAME render_attract_long
        COMMAND chaotix_headless --rom "${CHAOTIX_ROM}" --frames 36000 --expect-hashes ${CMAKE_CURRENT_SOURCE_DIR}/golden/attract_every50.txt)
    set_tests_properties(lockstep_attract_long lockstep_attract_widescreen_long render_attract_long PROPERTIES LABELS long TIMEOUT 1800)
    endif()
endif()
