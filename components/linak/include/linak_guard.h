#pragma once
/*
 * Stop beats an earlier Go, whatever order they arrive in. Plain C, host
 * tested (tests/host/test_linak_guard.cpp).
 *
 * A browser sends every request on its own connection, so a Stop pressed
 * right after Go can reach the hub first; the desk would then start moving
 * after the Stop. Each page numbers its commands: a random client id and a
 * counter. A move with a lower number than that client's last Stop is old
 * and must be refused. Moves without a number (curl, scripts) always pass.
 * The caller provides the lock.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LINAK_GUARD_CLIENTS 8

typedef struct {
    struct {
        uint32_t client;    /* 0 = free */
        uint32_t stop_n;
        uint32_t used;      /* higher = more recent */
    } c[LINAK_GUARD_CLIENTS];
    uint32_t clock;
} linak_guard_t;

/* Remember a Stop. client 0 = no number: ignored. */
void linak_guard_stop(linak_guard_t *g, uint32_t client, uint32_t n);
/* False: this move was sent before the client's last Stop. */
bool linak_guard_move_ok(const linak_guard_t *g, uint32_t client, uint32_t n);

#ifdef __cplusplus
}
#endif
