# The L1 gallery catalogue: the game's own mods/assets/outfit-menu/catalog.txt
# with this add-on's pack cards (mods/jarkins-gallery/pack-cards.txt) appended.
#
# Run from addon.cmake as a build-time step, not at configure time: the file is
# an OUTPUT of that step and depends on pack-cards.txt, the stock catalog and
# cards/, so a changed card list (a pack's confirm mask, a new card, new art)
# lands in every build without a configure. Written through copy_if_different so
# an unchanged catalogue keeps its timestamp and stages nothing.
#
# Inputs: IN_STOCK (the game's catalog.txt), IN_CARDS (pack-cards.txt), OUT.
if(NOT IN_CARDS)
    message(FATAL_ERROR "gallery_catalog.cmake: IN_CARDS is not set")
endif()

set(_catalog "")
if(EXISTS "${IN_STOCK}")
    file(READ "${IN_STOCK}" _catalog)
    if(NOT _catalog MATCHES "\n$")
        string(APPEND _catalog "\n")
    endif()
endif()
file(READ "${IN_CARDS}" _cards)
string(APPEND _catalog "${_cards}")

file(WRITE "${OUT}.tmp" "${_catalog}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${OUT}.tmp" "${OUT}")
file(REMOVE "${OUT}.tmp")
