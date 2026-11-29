/* Offline synthetic contract model; not firmware or a wire protocol.
 * Epoch uniqueness and authenticated association are external assumptions.
 * Times use receiver-local synthetic ticks; no cross-device clock comparison.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define MAX_TTL UINT64_C(100) /* test bound only, not an operational setting */

typedef struct { uint64_t receiver_epoch, sensor_epoch, association; } binding;
typedef struct { binding link; uint64_t ticket; } request_id;
typedef struct { request_id id; uint64_t acquisition; } sample;
typedef struct {
    binding link;
    uint64_t highest_association, ticket, deadline, last_now, last_acquisition;
    bool active, pending, valid, fault;
} receiver;
typedef struct {
    binding link;
    request_id pending;
    uint64_t highest_association, last_ticket, acquisition;
    bool active, acquiring;
} producer;

static bool same_binding(binding a, binding b) {
    return a.receiver_epoch == b.receiver_epoch && a.sensor_epoch == b.sensor_epoch &&
           a.association == b.association;
}
static bool same_request(request_id a, request_id b) {
    return same_binding(a.link, b.link) && a.ticket == b.ticket;
}
static bool binding_ok(binding b) {
    return b.receiver_epoch && b.sensor_epoch && b.association;
}
static void disconnect(receiver *r) {
    r->active = r->pending = r->valid = false;
}
static bool tick(receiver *r, uint64_t now) {
    if (r->fault) return false;
    if (now < r->last_now) { disconnect(r); r->fault = true; return false; }
    r->last_now = now;
    if (now >= r->deadline) r->pending = r->valid = false;
    return true;
}
static bool bind_receiver(receiver *r, binding b, uint64_t now) {
    disconnect(r);
    if (!tick(r, now) || !binding_ok(b) || b.receiver_epoch != r->link.receiver_epoch ||
        b.association <= r->highest_association) return false;
    r->link = b; r->highest_association = b.association;
    r->ticket = r->last_acquisition = 0; r->active = true;
    return true;
}
static bool issue(receiver *r, uint64_t now, uint64_t ttl, request_id *out) {
    if (!tick(r, now) || !r->active) return false;
    if (!ttl || ttl > MAX_TTL || ttl > UINT64_MAX - now || r->ticket == UINT64_MAX) {
        disconnect(r); return false;
    }
    r->pending = true; r->valid = false; r->deadline = now + ttl;
    *out = (request_id){r->link, ++r->ticket}; return true;
}
static bool accept(receiver *r, uint64_t now, binding authenticated_link, sample s) {
    if (!tick(r, now) || !r->active || !r->pending ||
        !same_binding(r->link, authenticated_link) ||
        !same_request((request_id){r->link, r->ticket}, s.id) ||
        s.acquisition <= r->last_acquisition) return false;
    r->last_acquisition = s.acquisition; r->pending = false; r->valid = true; return true;
}
static bool usable(receiver *r, uint64_t now) {
    return tick(r, now) && r->active && r->valid;
}
static bool bind_producer(producer *p, binding b) {
    p->active = p->acquiring = false;
    if (!binding_ok(b) || b.sensor_epoch != p->link.sensor_epoch ||
        b.association <= p->highest_association) return false;
    p->link = b; p->highest_association = b.association;
    p->last_ticket = 0; p->active = true; return true;
}
static bool begin_acquisition(producer *p, binding authenticated_link, request_id req,
                              uint64_t *acquisition) {
    if (!p->active || !same_binding(p->link, authenticated_link) ||
        !same_binding(p->link, req.link) || req.ticket <= p->last_ticket) return false;
    if (p->acquisition == UINT64_MAX) { p->active = p->acquiring = false; return false; }
    p->pending = req; p->last_ticket = req.ticket; p->acquiring = true;
    *acquisition = ++p->acquisition; return true;
}
static bool complete_acquisition(producer *p, uint64_t acquisition, bool measurement_ok, sample *out) {
    if (!p->active || !p->acquiring || acquisition != p->acquisition) return false;
    p->acquiring = false;
    if (!measurement_ok) return false;
    *out = (sample){p->pending, acquisition}; return true;
}

int main(void) {
    unsigned cases = 0;
    /* Exhaustive small delivery-delay/TTL matrix; queued replies cannot extend deadline. */
    for (uint64_t ttl = 1; ttl <= 8; ++ttl) {
        for (uint64_t delay = 0; delay <= 12; ++delay) {
            binding b = {1, 1, 1}; receiver r = {.link.receiver_epoch = 1};
            producer p = {.link.sensor_epoch = 1}; request_id q; sample s; uint64_t id;
            assert(bind_receiver(&r,b,10) && bind_producer(&p,b));
            assert(issue(&r,10,ttl,&q)); assert(begin_acquisition(&p,b,q,&id));
            assert(complete_acquisition(&p,id,true,&s));
            assert(accept(&r,10+delay,b,s) == (delay < ttl));
            assert(usable(&r,10+delay) == (delay < ttl));
            assert(!accept(&r,10+delay,b,s));
            assert(!usable(&r,10+(delay > ttl ? delay : ttl))); ++cases;
        }
    }
    binding b = {1, 1, 1}, b2 = {1, 1, 2}, reboot = {2, 1, 3}, sensor_reboot = {2, 2, 4};
    receiver r = {.link.receiver_epoch = 1}; producer p = {.link.sensor_epoch = 1};
    request_id q, q2; sample old, fresh; uint64_t id, id2;
    assert(bind_receiver(&r,b,10) && bind_producer(&p,b));
    assert(issue(&r,10,10,&q)); assert(begin_acquisition(&p,b,q,&id));
    assert(!begin_acquisition(&p,b,q,&id2));
    assert(issue(&r,11,10,&q2)); assert(begin_acquisition(&p,b,q2,&id2));
    assert(!complete_acquisition(&p,id,true,&old)); /* superseded ADC completion */
    assert(complete_acquisition(&p,id2,true,&old));
    assert(!accept(&r,11,b2,old)); assert(accept(&r,11,b,old));
    disconnect(&r); assert(!usable(&r,12));
    assert(bind_receiver(&r,b2,12) && bind_producer(&p,b2));
    assert(issue(&r,12,10,&q)); assert(!accept(&r,12,b2,old));
    assert(begin_acquisition(&p,b2,q,&id)); assert(!complete_acquisition(&p,id,false,&fresh));
    assert(!complete_acquisition(&p,id,true,&fresh)); assert(!usable(&r,13));
    assert(issue(&r,13,10,&q)); assert(begin_acquisition(&p,b2,q,&id));
    assert(complete_acquisition(&p,id,true,&old));
    r = (receiver){.link.receiver_epoch = 2}; /* external unique boot epoch */
    assert(bind_receiver(&r,reboot,0) && bind_producer(&p,reboot));
    assert(issue(&r,0,10,&q)); assert(!accept(&r,1,reboot,old));
    assert(begin_acquisition(&p,reboot,q,&id)); assert(complete_acquisition(&p,id,true,&old));
    p = (producer){.link.sensor_epoch = 2};
    assert(bind_receiver(&r,sensor_reboot,2) && bind_producer(&p,sensor_reboot));
    assert(issue(&r,2,10,&q)); assert(!accept(&r,3,sensor_reboot,old));
    assert(begin_acquisition(&p,sensor_reboot,q,&id)); assert(complete_acquisition(&p,id,true,&fresh));
    assert(accept(&r,3,sensor_reboot,fresh)); assert(!usable(&r,2));
    assert(!bind_receiver(&r,(binding){2,2,5},4)); /* clock rollback latches until reset */
    r = (receiver){.link.receiver_epoch = 3};
    assert(bind_receiver(&r,(binding){3,2,1},0)); assert(!issue(&r,0,MAX_TTL+1,&q));
    assert(!bind_receiver(&r,(binding){3,2,1},1)); /* association reuse */
    assert(bind_receiver(&r,(binding){3,2,2},UINT64_MAX-1));
    assert(!issue(&r,UINT64_MAX-1,2,&q));
    assert(bind_receiver(&r,(binding){3,2,3},UINT64_MAX-1)); r.ticket = UINT64_MAX;
    assert(!issue(&r,UINT64_MAX-1,1,&q));
    p.acquisition = UINT64_MAX; assert(bind_producer(&p,(binding){3,2,5}));
    assert(!begin_acquisition(&p,p.link,(request_id){p.link,1},&id));
    printf("RECEIVER_SESSION_MODEL_PASS delay_cases=%u\n",cases); return 0;
}
