#include "linak_day.h"

#include <string.h>

static char letter(const linak_day_t *d)
{
    if (d->low_n == 0 && d->high_n == 0) {
        return '-';
    }
    return d->low_n >= d->high_n ? 's' : 't';
}

void linak_day_init(linak_day_t *d, uint32_t now_s)
{
    memset(d, 0, sizeof(*d));
    memset(d->slot, '-', sizeof(d->slot));
    d->start_s = now_s;
}

void linak_day_sample(linak_day_t *d, linak_day_pos_t pos, uint32_t now_s)
{
    while (now_s - d->start_s >= LINAK_DAY_SLOT_S) {
        d->slot[d->index % LINAK_DAY_SLOTS] = letter(d);
        d->index++;
        d->start_s += LINAK_DAY_SLOT_S;
        d->low_n = d->high_n = 0;
    }
    if (pos == LINAK_DAY_UNKNOWN) {
        return;
    }
    if (pos == LINAK_DAY_LOW) {
        d->low_n++;
    } else {
        d->high_n++;
    }
    if (pos != d->pos) {
        d->pos = pos;
        d->since_s = now_s;
    }
}

void linak_day_text(const linak_day_t *d, char out[LINAK_DAY_SLOTS + 1])
{
    /* The slot being filled takes the place of the oldest finished one. */
    for (uint32_t i = 0; i < LINAK_DAY_SLOTS - 1; i++) {
        out[i] = d->slot[(d->index + 1 + i) % LINAK_DAY_SLOTS];
    }
    out[LINAK_DAY_SLOTS - 1] = letter(d);
    out[LINAK_DAY_SLOTS] = '\0';
}
