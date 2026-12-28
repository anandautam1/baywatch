# Pure C (no ESP-IDF includes): Linak desk protocol, units and move safety.
# Used by apps/desk only; the camera image does not reference it.
idf_component_register(SRCS "linak.c" "linak_move.c"
                       INCLUDE_DIRS "include")
