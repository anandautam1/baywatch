# Build step (not configure): tune.conf -> desk_tune.h, written only when the
# content changes, so only the files that include it are rebuilt.
#   cmake -DIN=tune.conf -DOUT=build/tune/desk_tune.h -P gen-tune.cmake
file(STRINGS "${IN}" lines REGEX "^[A-Z][A-Z0-9_]*=")
set(body "/* Generated from apps/desk/tune.conf by tools/gen-tune.cmake. Do not edit. */\n#pragma once\n")
foreach(line IN LISTS lines)
    string(REGEX MATCH "^([A-Z][A-Z0-9_]*)=(.*)$" _ "${line}")
    string(STRIP "${CMAKE_MATCH_2}" value)
    string(APPEND body "#define DESK_TUNE_${CMAKE_MATCH_1} ${value}\n")
endforeach()
file(WRITE "${OUT}.tmp" "${body}")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
