#pragma once
/*
 * The last 24 hours at the desk: low (sitting height), high (standing
 * height) or no data, in 10-minute slots. Plain C, no clock of its own, host
 * tested (tests/host/test_linak_day.cpp). In RAM only: a restart empties it.
 * It knows the desk's height, not whether anybody is there.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LINAK_DAY_SLOTS 144
#define LINAK_DAY_SLOT_S 600

typedef enum { LINAK_DAY_UNKNOWN, LINAK_DAY_LOW, LINAK_DAY_HIGH } linak_day_pos_t;

typedef struct {
    char slot[LINAK_DAY_SLOTS]; /* ring of finished slots: 's' low, 't' high, '-' no data */
    uint32_t index;             /* number of the slot being filled */
    uint32_t start_s;
    uint16_t low_n, high_n;     /* samples in the slot being filled */
    linak_day_pos_t pos;        /* last known position */
    uint32_t since_s;           /* when it was first seen there */
} linak_day_t;

void linak_day_init(linak_day_t *d, uint32_t now_s);
/* Call every few seconds. Pass UNKNOWN while the desk moves or is not
 * connected: passing through the middle is not a change of position. */
void linak_day_sample(linak_day_t *d, linak_day_pos_t pos, uint32_t now_s);
/* Oldest first; the last letter is the slot being filled. */
void linak_day_text(const linak_day_t *d, char out[LINAK_DAY_SLOTS + 1]);

#ifdef __cplusplus
}
#endif
