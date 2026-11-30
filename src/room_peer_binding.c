#include "room_peer_binding.h"
bool room_peer_receiver_init(room_peer_receiver *r,uint64_t boot,uint64_t ttl,uint64_t now){
    if(!r)return false;
    *r=(room_peer_receiver){0};return room_lease_init(&r->lease,boot,ttl,now);
}
bool room_peer_receiver_connect(room_peer_receiver *r,uint64_t local,uint64_t gen,uint64_t peer,uint64_t now,room_lease_link *out){
    if(!out)return false;
    *out=(room_lease_link){0};
    if(!r||!local||local!=r->lease.boot||gen<=r->generation)return false;
    room_lease_disconnect(&r->lease,r->lease.link,now);
    r->generation=gen;
    if(!peer||peer<r->peer_high||!room_lease_bind(&r->lease,peer,now,out))return false;
    r->peer_high=peer;return true;
}
void room_peer_receiver_disconnect(room_peer_receiver *r,uint64_t local,uint64_t gen,uint64_t now){
    if(r&&local&&local==r->lease.boot&&gen&&gen>=r->generation){
        r->generation=gen;room_lease_disconnect(&r->lease,r->lease.link,now);
    }
}
bool room_peer_receiver_link(const room_peer_receiver *r,uint64_t local,uint64_t gen,room_lease_link *out){
    if(!out)return false;
    *out=(room_lease_link){0};
    if(!r||!local||local!=r->lease.boot||!gen||gen!=r->generation||!r->lease.active||r->lease.fault)return false;
    *out=r->lease.link;return true;
}
bool room_peer_sensor_init(room_peer_sensor *s,uint64_t boot){
    if(!s)return false;
    *s=(room_peer_sensor){.boot=boot};return boot!=0;
}
bool room_peer_sensor_connect(room_peer_sensor *s,uint64_t local,uint64_t gen,uint64_t peer,room_lease_link link){
    if(!s||!local||local!=s->boot||gen<=s->generation)return false;
    s->generation=gen;s->active=false;s->link=(room_lease_link){0};
    if(!peer||peer<s->peer_high||link.receiver_boot!=peer||link.sensor_boot!=local||!link.association||
       (peer==s->peer_high&&link.association<=s->association_high))return false;
    s->peer_high=peer;s->association_high=link.association;s->link=link;s->active=true;return true;
}
void room_peer_sensor_disconnect(room_peer_sensor *s,uint64_t local,uint64_t gen){
    if(s&&local&&local==s->boot&&gen&&gen>=s->generation){s->generation=gen;s->active=false;s->link=(room_lease_link){0};}
}
bool room_peer_sensor_link(const room_peer_sensor *s,uint64_t local,uint64_t gen,room_lease_link *out){
    if(!out)return false;
    *out=(room_lease_link){0};
    if(!s||!local||local!=s->boot||!gen||gen!=s->generation||!s->active)return false;
    *out=s->link;return true;
}
