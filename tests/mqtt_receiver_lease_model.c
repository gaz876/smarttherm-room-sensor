/* Offline synthetic receiver freshness model. Not a wire protocol or firmware.
 * Single owner, local monotonic clock, authenticated current-session metadata
 * supplied by the caller. A sensor must measure AFTER receiving the request.
 * Session identity must never repeat across receiver resets in real integration.
 */
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint64_t session, ticket, deadline, last_now;
    bool active, pending, valid;
} receiver;

static void invalidate(receiver *r) {
    r->active = r->pending = r->valid = false;
}
static bool clock_ok(receiver *r, uint64_t now) {
    if (now < r->last_now) { invalidate(r); return false; }
    r->last_now = now;
    if (now >= r->deadline) r->pending = r->valid = false;
    return true;
}
static bool start(receiver *r, uint64_t session, uint64_t now) {
    invalidate(r);
    if (!clock_ok(r, now) || session <= r->session) return false;
    r->session = session; r->ticket = 0; r->active = true;
    return true;
}
static bool request(receiver *r, uint64_t now, uint64_t ttl) {
    if (!clock_ok(r, now) || !r->active) return false;
    if (!ttl || ttl > UINT64_MAX - now || r->ticket == UINT64_MAX) {
        invalidate(r); return false;
    }
    r->valid = false; r->pending = true; ++r->ticket;
    r->deadline = now + ttl;
    return true;
}
static bool receive(receiver *r, uint64_t now, uint64_t session,
                    uint64_t ticket, bool authenticated) {
    if (!clock_ok(r, now) || !r->active || !r->pending || !authenticated ||
        session != r->session || ticket != r->ticket) return false;
    r->pending = false; r->valid = true; return true;
}
static bool usable(receiver *r, uint64_t now) {
    return clock_ok(r, now) && r->active && r->valid;
}
int main(void) {
    receiver r = {0};
    assert(start(&r, 1, 10)); assert(!usable(&r, 10));
    assert(request(&r, 10, 20));
    assert(!receive(&r, 11, 1, 1, false));
    assert(!receive(&r, 11, 2, 1, true));
    assert(!receive(&r, 11, 1, 2, true));
    assert(receive(&r, 29, 1, 1, true));
    assert(usable(&r, 29)); assert(!receive(&r, 29, 1, 1, true));
    assert(!usable(&r, 30)); assert(!usable(&r, 31));
    assert(request(&r, 31, 10));
    assert(!receive(&r, 41, 1, 2, true));
    assert(!usable(&r, 41));
    assert(request(&r, 42, 10)); assert(request(&r, 43, 10));
    assert(!receive(&r, 44, 1, 3, true));
    assert(receive(&r, 44, 1, 4, true));
    invalidate(&r); assert(!usable(&r, 45));
    assert(!receive(&r, 45, 1, 4, true));
    assert(!start(&r, 1, 45)); assert(start(&r, 2, 45));
    assert(request(&r, 45, 5));
    assert(!receive(&r, 46, 1, 1, true));
    assert(receive(&r, 46, 2, 1, true));
    assert(!usable(&r, 45)); assert(!usable(&r, 47));
    assert(start(&r, 3, 47)); assert(!request(&r, 47, 0));
    assert(start(&r, 4, 47)); assert(!request(&r, 47, UINT64_MAX));
    assert(start(&r, 5, 48)); r.ticket = UINT64_MAX;
    assert(!request(&r, 48, 1)); assert(!usable(&r, 48));
    assert(start(&r, 6, UINT64_MAX-1));
    assert(request(&r, UINT64_MAX-1, 1));
    assert(receive(&r, UINT64_MAX-1, 6, 1, true));
    assert(!usable(&r, UINT64_MAX));
    puts("RECEIVER_LEASE_MODEL_PASS"); return 0;
}
