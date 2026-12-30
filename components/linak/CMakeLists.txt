# Pure C (no ESP-IDF includes): Linak desk protocol, units, move safety and
# the 24-hour log.
# Used by apps/desk only; the camera image does not reference it.
idf_component_register(SRCS "linak.c" "linak_move.c" "linak_guard.c" "linak_day.c"
                       INCLUDE_DIRS "include")
