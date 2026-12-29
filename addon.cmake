# Jarkins' add-on for Tekken 3 Expanded.
#
# Read by the Expanded's add-on hook (TEKKEN3_ADDON_API 1, addons/README.md):
# the game's CMakeLists.txt globs addons/*/addon.cmake, includes each one in a
# scope of its own (TEKKEN3_ADDON_DIR, TEKKEN3_ADDON_ID set) and then builds
# psx-runtime with what they added. Nothing of the game is edited: delete this
# folder, run Update & play again, and the game is back as it was.
#
# What this file does, in the order the API expects it:
#   1. links this add-on's C sources into the game (they are what the mods run),
#   2. stages the package manifests beside the game (they are what the launcher's
#      Mods page lists), and any data the mod reads at run time,
#   3. optionally names a Python setup step (TEKKEN3_ADDON_SETUP, see README.md).
#
# The strip is drawn by a GPU packet of the add-on's own, spliced into the frame's
# ordering table (1, below): it needs none of the game's texture space and no
# other add-on's overlay.

set(JARKINS_VERSION "0.4.2")

if(NOT DEFINED TEKKEN3_ADDON_API)
    message(FATAL_ERROR
        "Jarkins ${JARKINS_VERSION}: this Tekken 3 Expanded has no add-on hook.\n"
        "\n"
        "  Jarkins needs Tekken 3 Expanded 1.7.0 or newer. Update the Expanded\n"
        "  (download the current release and set it up once), then run\n"
        "  Setup Jarkins.cmd in addons\\jarkins of that copy.")
endif()

# --- Is this the Expanded the add-on was built for? --------------------------
#
# Everything below compiles against the framework's skin, outfit and texture-pack
# API. An older Expanded has those headers without it, so the build dies in a wall
# of "undeclared function" errors and the Expanded then leaves the add-on out of
# the game with one line in its setup log: the Mods page has no Jarkins in it, and
# nothing in the game says why. Ask for the API first and stop with the sentence
# that fixes it - no compiler noise, no half-built add-on.
#
# The names are read out of the Expanded that is here, not inferred from a version
# string: a release either has them or it does not.
function(jarkins_need_api _file)
    if(NOT EXISTS "${_file}")
        message(FATAL_ERROR
            "Jarkins ${JARKINS_VERSION} needs a newer Tekken 3 Expanded.\n"
            "${_file}\n"
            "is not part of the Expanded in this folder, so the add-on cannot build.\n"
            "Update Tekken 3 Expanded, then build the add-on again:\n"
            "  download the current release from\n"
            "    https://github.com/omarma/tekken3-expanded/releases/latest\n"
            "  set it up once (Setup Tekken 3.cmd), then run Setup Jarkins.cmd in\n"
            "  addons\\jarkins of that copy.")
    endif()
    file(READ "${_file}" _text)
    set(_missing "")
    foreach(_name IN LISTS ARGN)
        string(FIND "${_text}" "${_name}" _at)
        if(_at EQUAL -1)
            list(APPEND _missing "${_name}")
        endif()
    endforeach()
    if(_missing)
        string(REPLACE ";" ", " _list "${_missing}")
        message(FATAL_ERROR
            "Jarkins ${JARKINS_VERSION} needs a newer Tekken 3 Expanded.\n"
            "This Expanded's ${_file} does not have: ${_list}\n"
            "Those are the skin, outfit and texture-pack API the add-on is built on.\n"
            "Jarkins ${JARKINS_VERSION} needs Tekken 3 Expanded 1.7.0 or newer.\n"
            "Without them it does not compile, and the Expanded drops it from the game\n"
            "with nothing in the game to say why.\n"
            "Update Tekken 3 Expanded, then build the add-on again:\n"
            "  download the current release from\n"
            "    https://github.com/omarma/tekken3-expanded/releases/latest\n"
            "  set it up once (Setup Tekken 3.cmd), then run Setup Jarkins.cmd in\n"
            "  addons\\jarkins of that copy.")
    endif()
endfunction()

jarkins_need_api("${CMAKE_SOURCE_DIR}/psxrecomp/runtime/include/tekken3_outfits.h"
    tekken3_outfits_card_chosen
    tekken3_outfits_force_skin
    tekken3_outfits_set_mod_slot
    tekken3_outfits_set_mod_cards
    T3_SKIN_JIN
    T3_SKIN_KING
    T3_SKIN_YOSHIMITSU)
jarkins_need_api("${CMAKE_SOURCE_DIR}/psxrecomp/runtime/include/gpu_gl_renderer.h"
    gl_renderer_character_texture_pack
    gl_renderer_reload_character_texture_pack
    gl_renderer_character_texture_pack_draws
    gl_renderer_character_texture_pack_tiles)
# Retired guard: the launcher's integer presets (preset_count / presets[], the
# Mods page's drop-down with a custom entry) were 1.5.1's: Expanded 1.6.0 dropped
# them, and an integer option is a box again, so the two scale rows read as one.
# The manifest may still name presets; the launcher ignores the key.
jarkins_need_api("${CMAKE_SOURCE_DIR}/src/tekken3_ttt1_catalog.c"
    tekken3_guest_costume_files_changed)

# 1. C sources linked into psx-runtime: the plugins the manifests select.
set(JARKINS_SOURCES
    src/jarkins_osd.c
    src/jarkins_video.c
    src/jarkins_input.c
    src/jarkins_damage.c
    src/jarkins_toggles.c
    src/jarkins_hudcolours.c
    src/jarkins_skins.c
)
# Selector costume names (jarkins.selector-names / selector-names): wraps
# TMST's Skin Selector row list and row label so every EXTRA row (the stock
# skins and the packs' cards) shows its costume name from the outfit catalog,
# and every T3, TTT and LEGACY row its name from data/selector-names.txt
# (staged to mods/jarkins-data with the add-on's other data files).
# Built only with TMST's skin selector sources present, and not on macOS
# (ld64 has no --wrap: the source's __real_ calls would not resolve).
set(_jarkins_selector_names_ok OFF)
if(NOT APPLE AND EXISTS "${CMAKE_SOURCE_DIR}/addons/tmst/src/skins/tmst_skins_rows.h" AND
   EXISTS "${CMAKE_SOURCE_DIR}/addons/tmst/src/skins/tmst_skins.c")
    list(FIND TEKKEN3_ADDONS_SKIP tmst _jarkins_tmst_skipped)
    if(_jarkins_tmst_skipped EQUAL -1)
        set(_jarkins_selector_names_ok ON)
    endif()
endif()
if(_jarkins_selector_names_ok)
    list(APPEND JARKINS_SOURCES src/jarkins_selector_names.c)
endif()
set(_sources "")
foreach(_s IN LISTS JARKINS_SOURCES)
    list(APPEND _sources "${TEKKEN3_ADDON_DIR}/${_s}")
endforeach()
target_sources(psx-runtime PRIVATE ${_sources})
if(_jarkins_selector_names_ok)
    set_source_files_properties("${TEKKEN3_ADDON_DIR}/src/jarkins_selector_names.c" PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/addons/tmst/src/skins;${CMAKE_SOURCE_DIR}/addons/tmst/src/core;${CMAKE_SOURCE_DIR}/src")
    # The natives' keys come from the Expanded's own roster table when it is
    # there (src/tekken3_t3_roster.h), so a key cannot drift from it; the
    # define is added to _jarkins_defs below (a later COMPILE_DEFINITIONS on
    # the sources would replace one set here).
    tekken3_wrap_symbol(tmst_skin_rows WRAPPER src/jarkins_selector_names.c)
    tekken3_wrap_symbol(tmst_skin_row_label WRAPPER src/jarkins_selector_names.c)
endif()
# The frame's ordering table is the runtime's "the GPU is about to draw this
# frame": the add-on wraps it to put its own packet in.
#
# Another add-on may wrap the same routine - TMST's overlay does - and two
# definitions of __wrap_<sym> do not link at all: with both folders in, the
# build failed and the Expanded left BOTH add-ons out of the game.
#
# So nothing here looks at another add-on's source. The Expanded's own helper
# finds whoever holds __wrap_gpu_ws_prepass_linked_list once every add-on has
# been included, whatever its file is called, and compiles that definition under
# a name of ours (jarkins_next_prepass), which our wrapper calls on to; when no
# add-on wraps the routine at all, the helper wraps it for us and our chain calls
# the game's own (JARKINS_PREPASS_BRIDGED). TMST can rename, move or rewrite its
# overlay and this still builds - which is the point: a stale guess about its
# source text used to take both add-ons out of the game.
#
# Deferred, because add-ons are included in the order they are found and TMST's
# comes after this one; the deferred call is the only point at which "whoever
# holds it now" is a settled question.
set(JARKINS_CHAINS_TMST OFF)
set(_jarkins_video "${CMAKE_SOURCE_DIR}/addons/jarkins/src/jarkins_video.c")
if(NOT APPLE AND COMMAND tekken3_addon_chain)
    # A deferred call is replayed at the end of the directory, outside this
    # file's scope, so the path travels in a global property rather than as an
    # argument (the project path has spaces in it).
    set_property(GLOBAL PROPERTY JARKINS_VIDEO_SOURCE "${_jarkins_video}")
    function(jarkins_chain_prepass)
        get_property(video_c GLOBAL PROPERTY JARKINS_VIDEO_SOURCE)
        if(NOT video_c)
            message(FATAL_ERROR "Jarkins: the overlay's source path was lost")
        endif()
        tekken3_addon_chain(gpu_ws_prepass_linked_list
            WRAPPER "${video_c}" CHAIN jarkins_next_prepass BRIDGED _bridged)
        if(_bridged)
            # Nobody else wraps it: our chain is the game's own routine.
            set_property(SOURCE "${video_c}" APPEND PROPERTY
                COMPILE_DEFINITIONS JARKINS_PREPASS_BRIDGED)
        else()
            # Another add-on's wrapper now comes after ours, renamed.
            set_property(SOURCE "${video_c}" APPEND PROPERTY
                COMPILE_DEFINITIONS JARKINS_PREPASS_CHAINED)
        endif()
    endfunction()
    cmake_language(DEFER CALL jarkins_chain_prepass)
    message(STATUS "Jarkins: the frame's ordering table is chained with the other add-ons")
else()
    # Apple's ld64 route, and Expanded 1.5.0: the wrapper is ours and, when
    # TMST's overlay is in this build, its wrapper is compiled under a name of
    # ours and called from ours (JARKINS_CHAINS_TMST). Kept as it is until the
    # deferred ordering above is settled for the macOS emulation; either folder
    # still builds and runs on its own.
    tekken3_wrap_symbol(gpu_ws_prepass_linked_list WRAPPER src/jarkins_video.c)
    set(_jarkins_tmst_overlay "${CMAKE_SOURCE_DIR}/addons/tmst/src/core/tmst_overlay.c")
    list(FIND TEKKEN3_ADDONS_SKIP tmst _jarkins_tmst_skipped)
    if(EXISTS "${_jarkins_tmst_overlay}" AND _jarkins_tmst_skipped EQUAL -1)
        file(STRINGS "${_jarkins_tmst_overlay}" _jarkins_tmst_wrap
             REGEX "^void[ \t]+__wrap_gpu_ws_prepass_linked_list" LIMIT_COUNT 1)
        if(_jarkins_tmst_wrap)
            set(JARKINS_CHAINS_TMST ON)
            # Deferred: TMST sets its own definitions on this file when its addon.cmake
            # runs, and this must land after that, not be replaced by it. A deferred
            # call reads its arguments in the directory's scope, so the path is built
            # from CMAKE_SOURCE_DIR, not from a variable of this included file.
            cmake_language(DEFER CALL set_property
                SOURCE "${CMAKE_SOURCE_DIR}/addons/tmst/src/core/tmst_overlay.c"
                APPEND PROPERTY COMPILE_DEFINITIONS
                "__wrap_gpu_ws_prepass_linked_list=jarkins_tmst_prepass")
            message(STATUS "Jarkins: TMST's overlay chains through this add-on")
        endif()
    endif()
endif()

set(_jarkins_defs "JARKINS_VERSION=\"${JARKINS_VERSION}\"")
if(JARKINS_CHAINS_TMST)
    list(APPEND _jarkins_defs JARKINS_CHAINS_TMST)
endif()
if(_jarkins_selector_names_ok AND EXISTS "${CMAKE_SOURCE_DIR}/src/tekken3_t3_roster.h")
    list(APPEND _jarkins_defs JARKINS_T3_ROSTER)
endif()
set_source_files_properties(${_sources} PROPERTIES
    COMPILE_DEFINITIONS "${_jarkins_defs}")
# 2. Packages: addons/jarkins/mods/<package id>/<version>/manifest.toml, put
#    beside the game as mods/packages/<package id>/ (what the Mods page reads).
tekken3_addon_stage(FROM "${TEKKEN3_ADDON_DIR}/mods/jarkins.lab" TO "mods/packages/jarkins.lab")
# Skin mods: one folder per skin under mods/jarkins.skin.mods/ (its README.md is the
# contract). The folder name is the package id: the folder is staged as
# mods/packages/<folder>/ unchanged, its data/ as mods/skins/<folder>/ (what
# src/jarkins_skins.c reads), and one activation plugin named after the folder is
# generated below, so a switch in Jarkins > Skin Mods claims only that skin. A skin
# without data/ is staged and listed, and claims nothing. CONFIGURE_DEPENDS: a new
# folder needs a configure (Update & play), not an edit here.
file(GLOB _jarkins_skins LIST_DIRECTORIES true CONFIGURE_DEPENDS
     "${TEKKEN3_ADDON_DIR}/mods/jarkins.skin.mods/*")
set(_jarkins_skin_code "/* Generated by addons/jarkins/addon.cmake from mods/jarkins.skin.mods. */\n")
string(APPEND _jarkins_skin_code "#include \"mod_plugins.h\"\n\nextern void jarkins_skins_activate(const char *folder);\nextern void jarkins_skins_launch(void);\n\n")
set(_jarkins_skin_register "")
set(_jarkins_skin_index 0)
foreach(_jarkins_skin IN LISTS _jarkins_skins)
    if(IS_DIRECTORY "${_jarkins_skin}")
        get_filename_component(_jarkins_skin_name "${_jarkins_skin}" NAME)
        tekken3_addon_stage(FROM "${_jarkins_skin}" TO "mods/packages/${_jarkins_skin_name}")
        if(IS_DIRECTORY "${_jarkins_skin}/data")
            tekken3_addon_stage(FROM "${_jarkins_skin}/data" TO "mods/skins/${_jarkins_skin_name}")
        endif()
        string(APPEND _jarkins_skin_code "static void jarkins_skin_${_jarkins_skin_index}(void) { jarkins_skins_activate(\"${_jarkins_skin_name}\"); }\n")
        string(APPEND _jarkins_skin_register "    n += psx_mod_register_activation_plugin(\"${_jarkins_skin_name}\", jarkins_skin_${_jarkins_skin_index}) > 0;\n")
        math(EXPR _jarkins_skin_index "${_jarkins_skin_index} + 1")
    endif()
endforeach()
string(APPEND _jarkins_skin_code "int jarkins_skins_register(void) {\n    jarkins_skins_launch();\n    int n = 0;\n${_jarkins_skin_register}    return n;\n}\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/jarkins_skins_generated.c" "${_jarkins_skin_code}")
target_sources(psx-runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/jarkins_skins_generated.c")
# 2a. Guest character packs: one folder per pack under mods/guest-mods/, its
#     data/ holding the costume's TTT1 model files under the names the guest looks
#     its costume up by (src/tekken3_ttt1_roster.c): <Guest>-TTT1-arcade-P<n>.3dm
#     with its .tim/.acc/.face/.relocs. Staged as mods/jarkins-guests;
#     src/jarkins_skins.c copies a pack's files into mods/ttt1 at launch
#     (ensure_guest_models). A pack replaces that costume's model or adds one the
#     guest did not have (P2, P3), and its L1 gallery card, whose mask is the
#     costume's button, is what puts a fighter in it.
file(GLOB _jarkins_guests LIST_DIRECTORIES true CONFIGURE_DEPENDS
     "${TEKKEN3_ADDON_DIR}/mods/guest-mods/*")
set(_jarkins_guest_names "")
foreach(_jarkins_guest IN LISTS _jarkins_guests)
    if(IS_DIRECTORY "${_jarkins_guest}/data")
        file(GLOB _jarkins_guest_files LIST_DIRECTORIES false "${_jarkins_guest}/data/*.3dm")
        foreach(_jarkins_guest_file IN LISTS _jarkins_guest_files)
            get_filename_component(_jarkins_guest_file "${_jarkins_guest_file}" NAME)
            list(FIND _jarkins_guest_names "${_jarkins_guest_file}" _jarkins_guest_dup)
            if(NOT _jarkins_guest_dup EQUAL -1)
                # Expected: two packs of one costume. Each ships in its own folder
                # and the chosen L1 card installs one of them.
                message(STATUS "Jarkins: a second guest pack of ${_jarkins_guest_file}")
            endif()
            list(APPEND _jarkins_guest_names "${_jarkins_guest_file}")
        endforeach()
        get_filename_component(_jarkins_guest_name "${_jarkins_guest}" NAME)
        # Its launcher entry, under the guest's own Skin Mods section (the group
        # in its manifest). The switch is read from mods/state.toml where the
        # files are put in place, so it is a real one: off means its costume
        # model is not there.
        tekken3_addon_stage(FROM "${_jarkins_guest}"
                            TO "mods/packages/jarkins.guest.${_jarkins_guest_name}")
        message(STATUS "Jarkins: guest pack ${_jarkins_guest_name}")
    endif()
endforeach()
# A guest pack retired since the last build (renamed, merged, dropped) leaves its
# folder behind in an install that was built over: nothing stages it any more, so
# the launcher goes on listing it - a switch with no pack behind it. The pass that
# stages the packs clears those out: a stage whose FROM is not there empties its
# destination and copies nothing (tekken3_addon_stage, in the game's
# CMakeLists.txt), so a stage pointed at a pack's folder that is gone removes that
# pack's package - and if the folder comes back the same stage puts the pack back.
# A pack counts as here by its folder, not its data/: the setup writes data/ during
# the build, so a configure that runs before it must not call every pack retired.
get_target_property(_jarkins_game_dir psx-runtime RUNTIME_OUTPUT_DIRECTORY)
if(NOT _jarkins_game_dir)
    set(_jarkins_game_dir "${CMAKE_BINARY_DIR}")
endif()
file(GLOB _jarkins_guest_packages LIST_DIRECTORIES true
     "${_jarkins_game_dir}/mods/packages/jarkins.guest.*")
foreach(_jarkins_guest_package IN LISTS _jarkins_guest_packages)
    get_filename_component(_jarkins_guest_package_name "${_jarkins_guest_package}" NAME)
    string(REPLACE "jarkins.guest." "" _jarkins_guest_pack "${_jarkins_guest_package_name}")
    if(NOT IS_DIRECTORY "${TEKKEN3_ADDON_DIR}/mods/guest-mods/${_jarkins_guest_pack}")
        tekken3_addon_stage(FROM "${TEKKEN3_ADDON_DIR}/mods/guest-mods/${_jarkins_guest_pack}"
                            TO "mods/packages/${_jarkins_guest_package_name}")
        message(STATUS "Jarkins: guest pack ${_jarkins_guest_pack} is gone, removing its folder")
    endif()
endforeach()
# 2a. Guest cards at the selector: src/jarkins_skins.c installs the costume the
#     chosen L1 card names (mods/jarkins-data/guest-cards.txt), because one
#     costume holds one set of model files. The tick is registered under each
#     guest package's own id, so it runs while any of them is switched on - a
#     skin pack does not have to be.
set(_jarkins_guest_code "/* Generated by addons/jarkins/addon.cmake from mods/guest-mods. */\n")
string(APPEND _jarkins_guest_code "#include \"mod_plugins.h\"\nextern void jarkins_guest_tick(void);\n\nint jarkins_guests_register(void) {\n    int n = 0;\n")
foreach(_jarkins_guest IN LISTS _jarkins_guests)
    if(IS_DIRECTORY "${_jarkins_guest}/data")
        get_filename_component(_jarkins_guest_name "${_jarkins_guest}" NAME)
        string(APPEND _jarkins_guest_code "    n += psx_mod_register_vblank_plugin(\"jarkins.guest.${_jarkins_guest_name}\", jarkins_guest_tick) > 0;\n")
    endif()
endforeach()
string(APPEND _jarkins_guest_code "    return n;\n}\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/jarkins_guests_generated.c" "${_jarkins_guest_code}")
target_sources(psx-runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/jarkins_guests_generated.c")
# They are staged as the add-on's own data and not into mods/ttt1: the setup
# moves mods/ttt1 aside before every build and rebuilds it, so files put there
# by the build do not survive an update. src/jarkins_skins.c copies them into
# mods/ttt1 at launch (ensure_guest_models).
if(_jarkins_guest_names)
    # A top-level folder of its own: a stage empties its destination first, so
    # putting them under mods/jarkins-data would have it wiped by that folder's
    # own stage further down this file.
    tekken3_addon_stage(FROM "${TEKKEN3_ADDON_DIR}/mods/guest-mods"
                        TO "mods/jarkins-guests")
endif()

# 2a-2. The imported (stock) copy of every file these packs name, so a launch can
#       put the stock costume back: a pack replaces a costume's files and the
#       chosen L1 card installs one, but until a card is chosen the selector
#       should show the guest as the import has it (src/jarkins_skins.c reads
#       mods/jarkins-stock in ensure_guest_models).
#
#       A lasting copy lives in the add-on's own workspace (guest-stock): the
#       Expanded's "free up disk space" deletes the Expanded's workspace/ but not
#       addons/jarkins/workspace/. It is filled from the disc import when the
#       import is there, without overwriting a file it already holds, and a file
#       that matches a pack's .3dm and .tim of its costume is never taken as an
#       original (JOKER 2019 and CHECKERED SUIT share one .3dm). The build's
#       jarkins-stock is filled from it, so a rebuild without the import still
#       stages the originals instead of wiping them.
#
#       Copied at the end of a link with a copy that keeps files the folder
#       already holds, not staged: the runtime saves a costume's own file there
#       before a pack can replace it (jarkins_skins.c, guest_save_stock), and a
#       stage empties its destination before it copies.
set(_jarkins_stock_src "${CMAKE_SOURCE_DIR}/workspace/ttt1-import/roster")
set(_jarkins_stock_addon "${TEKKEN3_ADDON_DIR}/workspace/guest-stock")
set(_jarkins_stock_dir "${CMAKE_BINARY_DIR}/jarkins-stock")

# The files the guest packs name, once each: only these are guest costume stock files.
set(_jarkins_pack_names "")
foreach(_jarkins_guest IN LISTS _jarkins_guests)
    if(IS_DIRECTORY "${_jarkins_guest}/data")
        file(GLOB _jarkins_pack_entries LIST_DIRECTORIES false "${_jarkins_guest}/data/*")
        foreach(_jarkins_pack_entry IN LISTS _jarkins_pack_entries)
            get_filename_component(_jarkins_pack_name "${_jarkins_pack_entry}" NAME)
            list(FIND _jarkins_pack_names "${_jarkins_pack_name}" _jarkins_pack_seen)
            if(_jarkins_pack_seen EQUAL -1)
                list(APPEND _jarkins_pack_names "${_jarkins_pack_name}")
            endif()
        endforeach()
    endif()
endforeach()

# 1. Seed the add-on's lasting copy from the build's previous copy or from the game's
#    mods/jarkins-stock (an install that had stock copies before this version).
file(MAKE_DIRECTORY "${_jarkins_stock_addon}")
foreach(_jarkins_seed_dir "${CMAKE_BINARY_DIR}/jarkins-stock" "${CMAKE_BINARY_DIR}/mods/jarkins-stock")
    if(IS_DIRECTORY "${_jarkins_seed_dir}")
        foreach(_jarkins_pack_name IN LISTS _jarkins_pack_names)
            if(EXISTS "${_jarkins_seed_dir}/${_jarkins_pack_name}"
               AND NOT EXISTS "${_jarkins_stock_addon}/${_jarkins_pack_name}")
                file(COPY "${_jarkins_seed_dir}/${_jarkins_pack_name}" DESTINATION "${_jarkins_stock_addon}")
            endif()
        endforeach()
    endif()
endforeach()

# 2. Refresh it from the disc import when the import is there. A costume is taken
#    as a pack's (not an original) when its .3dm and .tim in the import both match
#    one pack of that costume.
if(IS_DIRECTORY "${_jarkins_stock_src}")
    set(_jarkins_roster_packs "")
    foreach(_jarkins_pack_name IN LISTS _jarkins_pack_names)
        get_filename_component(_jarkins_pack_ext "${_jarkins_pack_name}" EXT)
        if(_jarkins_pack_ext STREQUAL ".3dm" AND EXISTS "${_jarkins_stock_src}/${_jarkins_pack_name}")
            string(REGEX REPLACE "\.3dm$" "" _jarkins_stem "${_jarkins_pack_name}")
            file(SHA256 "${_jarkins_stock_src}/${_jarkins_pack_name}" _jarkins_3dm_hash)
            if(EXISTS "${_jarkins_stock_src}/${_jarkins_stem}.tim")
                file(SHA256 "${_jarkins_stock_src}/${_jarkins_stem}.tim" _jarkins_tim_hash)
                foreach(_jarkins_guest IN LISTS _jarkins_guests)
                    if(EXISTS "${_jarkins_guest}/data/${_jarkins_pack_name}"
                       AND EXISTS "${_jarkins_guest}/data/${_jarkins_stem}.tim")
                        file(SHA256 "${_jarkins_guest}/data/${_jarkins_pack_name}" _jarkins_pack_3dm)
                        file(SHA256 "${_jarkins_guest}/data/${_jarkins_stem}.tim" _jarkins_pack_tim)
                        if(_jarkins_pack_3dm STREQUAL _jarkins_3dm_hash
                           AND _jarkins_pack_tim STREQUAL _jarkins_tim_hash)
                            list(APPEND _jarkins_roster_packs "${_jarkins_stem}")
                        endif()
                    endif()
                endforeach()
            endif()
        endif()
    endforeach()
    foreach(_jarkins_pack_name IN LISTS _jarkins_pack_names)
        if(EXISTS "${_jarkins_stock_src}/${_jarkins_pack_name}"
           AND NOT EXISTS "${_jarkins_stock_addon}/${_jarkins_pack_name}")
            string(REGEX REPLACE "\.[^.]*$" "" _jarkins_stem "${_jarkins_pack_name}")
            list(FIND _jarkins_roster_packs "${_jarkins_stem}" _jarkins_is_pack)
            if(_jarkins_is_pack EQUAL -1)
                file(COPY "${_jarkins_stock_src}/${_jarkins_pack_name}" DESTINATION "${_jarkins_stock_addon}")
            endif()
        endif()
    endforeach()
    list(LENGTH _jarkins_roster_packs _jarkins_pack_count)
    if(_jarkins_pack_count GREATER 0)
        list(REMOVE_DUPLICATES _jarkins_roster_packs)
        list(LENGTH _jarkins_roster_packs _jarkins_pack_count)
        message(STATUS "Jarkins: ${_jarkins_pack_count} pack costume(s) in the import are not kept as stock")
    endif()
else()
    message(STATUS "Jarkins: no stock guest costume import at ${_jarkins_stock_src}; the add-on's own copy is used")
endif()

# 3. The build's jarkins-stock, filled from the add-on's lasting copy and copied
#    over the game's mods/jarkins-stock after the link.
set(_jarkins_stock_count 0)
foreach(_jarkins_pack_name IN LISTS _jarkins_pack_names)
    if(EXISTS "${_jarkins_stock_addon}/${_jarkins_pack_name}")
        math(EXPR _jarkins_stock_count "${_jarkins_stock_count} + 1")
    endif()
endforeach()
if(_jarkins_stock_count GREATER 0)
    file(REMOVE_RECURSE "${_jarkins_stock_dir}")
    file(MAKE_DIRECTORY "${_jarkins_stock_dir}")
    foreach(_jarkins_pack_name IN LISTS _jarkins_pack_names)
        if(EXISTS "${_jarkins_stock_addon}/${_jarkins_pack_name}")
            file(COPY "${_jarkins_stock_addon}/${_jarkins_pack_name}" DESTINATION "${_jarkins_stock_dir}")
        endif()
    endforeach()
    # A deferred call reads its arguments in the directory's scope: the paths
    # below are built from CMAKE_BINARY_DIR, not from a variable of this file.
    cmake_language(DEFER CALL add_custom_command TARGET psx-runtime POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:psx-runtime>/mods/jarkins-stock"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_BINARY_DIR}/jarkins-stock"
            "$<TARGET_FILE_DIR:psx-runtime>/mods/jarkins-stock"
        COMMENT "Staging the stock guest costume files"
        VERBATIM)
    message(STATUS "Jarkins: ${_jarkins_stock_count} stock guest costume files staged from the add-on's copy")
else()
    message(WARNING
        "Jarkins: no stock guest costume copy at ${_jarkins_stock_addon}.
"
        "mods/jarkins-stock is left as it is: not wiped, and no stock copy is
"
        "written. Run the Expanded's setup with the disc import to fill it.")
endif()

# 2b. L1 gallery cards: one card per skin pack. The game reads its gallery from
#     mods/outfit-menu/catalog.txt and <art>.rgba beside it, so the pack entries
#     (mods/jarkins-gallery/pack-cards.txt) are appended to the game's own catalog
#     and the art in cards/ is merged in - the stock cards and their artwork are
#     left as they are. The catalogue is an OUTPUT of a build step (cmake/
#     gallery_catalog.cmake) that depends on pack-cards.txt, the stock catalog
#     and the art, so editing a card (or adding one) regenerates and restages it
#     in the next build without a configure. The commands are deferred so they
#     register after the game's own staging, which recreates mods/outfit-menu.
set(_jarkins_gallery "${TEKKEN3_ADDON_DIR}/mods/jarkins-gallery")
if(EXISTS "${_jarkins_gallery}/pack-cards.txt")
    file(GLOB _jarkins_gallery_cards LIST_DIRECTORIES false CONFIGURE_DEPENDS
         "${_jarkins_gallery}/cards/*")
    set(_jarkins_stock_catalog "${CMAKE_SOURCE_DIR}/mods/assets/outfit-menu/catalog.txt")
    set(_jarkins_catalog_out "${CMAKE_BINARY_DIR}/jarkins_gallery_catalog.txt")
    add_custom_command(
        OUTPUT "${_jarkins_catalog_out}"
        COMMAND ${CMAKE_COMMAND}
            -DIN_STOCK=${_jarkins_stock_catalog}
            -DIN_CARDS=${_jarkins_gallery}/pack-cards.txt
            -DOUT=${_jarkins_catalog_out}
            -P ${TEKKEN3_ADDON_DIR}/cmake/gallery_catalog.cmake
        DEPENDS "${_jarkins_gallery}/pack-cards.txt" ${_jarkins_gallery_cards}
                "${_jarkins_stock_catalog}"
                "${TEKKEN3_ADDON_DIR}/cmake/gallery_catalog.cmake"
        COMMENT "Building the Jarkins gallery catalogue"
        VERBATIM)
    add_custom_target(jarkins-gallery-catalog DEPENDS "${_jarkins_catalog_out}")
    cmake_language(DEFER CALL add_dependencies psx-runtime jarkins-gallery-catalog)
    set_property(TARGET psx-runtime APPEND PROPERTY LINK_DEPENDS
                 ${_jarkins_gallery_cards} "${_jarkins_gallery}/pack-cards.txt")
    cmake_language(DEFER CALL add_custom_command TARGET psx-runtime POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/addons/jarkins/mods/jarkins-gallery/cards"
            "$<TARGET_FILE_DIR:psx-runtime>/mods/outfit-menu"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_BINARY_DIR}/jarkins_gallery_catalog.txt"
            "$<TARGET_FILE_DIR:psx-runtime>/mods/outfit-menu/catalog.txt"
        COMMENT "Staging the Jarkins gallery cards"
        VERBATIM)
endif()





# 2c. Skin previews: addons/jarkins/skin-previews.html, one gallery card picture
#     per skin pack with its costume name under it. tools/skin_previews.py reads
#     the gallery's own card list and cards, so the sheet follows a new or changed
#     pack on the next build, and a pack whose card picture is not saved yet stays
#     out. The target runs at every build; the script rewrites the file only when
#     its bytes change, so no stale preview can survive a build.
if(EXISTS "${TEKKEN3_ADDON_DIR}/tools/skin_previews.py")
    add_custom_target(jarkins-skin-previews
        COMMAND "${Python3_EXECUTABLE}" "${TEKKEN3_ADDON_DIR}/tools/skin_previews.py"
        COMMENT "Updating the Jarkins skin previews"
        VERBATIM)
    cmake_language(DEFER CALL add_dependencies tekken3_addons_stage jarkins-skin-previews)
endif()

# Selector Costume Names: its own package, on TMST's Skin Selector (a package
# dependency keeps it inert without tmst.ui.skin-selector). Staged only when
# its source is built, so the Mods page never offers a switch that does nothing.
if(_jarkins_selector_names_ok)
    tekken3_addon_stage(FROM "${TEKKEN3_ADDON_DIR}/mods/jarkins.selector-names" TO "mods/packages/jarkins.selector-names")
endif()

# ... and the files the mods read at run time. Staged under mods/ and not read
# from addons/ because that is the only part of an add-on the Android APK takes.
tekken3_addon_stage(FROM "${TEKKEN3_ADDON_DIR}/data" TO "mods/jarkins-data")

# 3. The setup step (TEKKEN3_ADDON_SETUP, addons/README.md): every pack's files,
#    written from the player's own discs before each build. A skin pack's art
#    and a guest pack's costume ship as patches (tools/data/pack-patches), and
#    tools/pack_patches.py writes them back out of those; without this step a
#    pack is a switch in the Mods page with nothing to draw, which is what a
#    player saw who updated with Update & play and never opened the add-on's
#    own window.
#
#    It runs before every build, from this folder, as:
#        <the Expanded's python> -u setup/jarkins_setup.py --no-build
#    It asks nothing (no window, no input) and exits 0; what it writes stays in
#    this folder (mods/<pack>/data, staged by this file below).
set(TEKKEN3_ADDON_SETUP setup/jarkins_setup.py)

message(STATUS "Jarkins ${JARKINS_VERSION} (add-on hook ${TEKKEN3_ADDON_API}): ${TEKKEN3_ADDON_ID}")
#
# The files this add-on ships, hashed together. The Expanded rebuilds when the digest
# of this file changes, so this line is what makes a new copy of the add-on build:
# without it, a fixed source file would leave the old compiled code in place.
# jarkins-release-fingerprint: 9ca8c22b43c94955a4cdc173b1424931ba20e3b3c8dd342636c5328dacabdb56
