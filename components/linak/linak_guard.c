#include "linak_guard.h"

void linak_guard_stop(linak_guard_t *g, uint32_t client, uint32_t n)
{
    if (client == 0) {
        return;
    }
    int at = 0;
    for (int i = 0; i < LINAK_GUARD_CLIENTS; i++) {
        if (g->c[i].client == client) {
            at = i;
            break;
        }
        if (g->c[i].used < g->c[at].used) {
            at = i;  /* free (used 0) or least recently used */
        }
    }
    if (g->c[at].client != client) {
        g->c[at].client = client;
        g->c[at].stop_n = 0;
    }
    if (n > g->c[at].stop_n) {
        g->c[at].stop_n = n;
    }
    g->c[at].used = ++g->clock;
}

bool linak_guard_move_ok(const linak_guard_t *g, uint32_t client, uint32_t n)
{
    for (int i = 0; client != 0 && i < LINAK_GUARD_CLIENTS; i++) {
        if (g->c[i].client == client) {
            return n > g->c[i].stop_n;
        }
    }
    return true;
}
