#pragma once
#include "../gateway/sender.h"
#include <stdio.h>

enum { PUMP_JSON_CAP = 1320 }; /* Worst-case field widths checked by status_test.py. */

/* Pico's small printf does not require long-long formatting support. */
static inline const char *u64_fmt(uint64_t v,char buf[21]) {
    char *p=buf+20;*p=0;
    do {*--p=(char)('0'+(v%10));v/=10;} while(v);
    return p;
}
static inline const char *radio_event(enum gw_radio_event event) {
    static const char *const names[]={"none","confirmed","fallback","defaults"};
    return names[event];
}
static inline int radio_json(char *out,size_t cap,const gw_sender_radio *r,uint64_t now) {
    static const char *const phases[]={"idle","local queued","local test","proposing",
        "verifying","committing","ACK unknown"};
    static const char *const rx_phases[]={"stable","ACK staged","trial","probed"};
    char b0[21],b1[21],b2[21],b3[21],remote[240]="null",target[80]="null";
    if(r->observed)snprintf(remote,sizeof(remote),
        "{\"sf\":%u,\"dbm\":%d,\"good_sf\":%u,\"good_dbm\":%d,\"state\":\"%s\",\"event\":\"%s\",\"age_ms\":%s}",
        r->remote.active.sf,r->remote.active.dbm,r->remote.good.sf,r->remote.good.dbm,
        rx_phases[r->remote.phase],radio_event(r->remote.event),
        u64_fmt(now>=r->observed_ms?now-r->observed_ms:0,b0));
    if(r->change!=GW_IDLE)snprintf(target,sizeof(target),"{\"side\":\"%s\",\"sf\":%u,\"dbm\":%d}",
        r->change==GW_LOCAL_QUEUED || r->change==GW_LOCAL_TEST?"sender":"receiver",r->target.sf,r->target.dbm);
    return snprintf(out,cap,"{\"sender\":{\"sf\":%u,\"dbm\":%d,\"good_sf\":%u,\"good_dbm\":%d},"
        "\"receiver\":%s,\"state\":\"%s\",\"target\":%s,\"remaining_ms\":%s,"
        "\"event\":\"%s\",\"last_confirmed_ms\":%s,\"last_fallback_ms\":%s}",
        r->active.sf,r->active.dbm,r->good.sf,r->good.dbm,remote,phases[r->change],target,
        u64_fmt(r->change!=GW_IDLE && r->until>now?r->until-now:0,b1),radio_event(r->event),
        u64_fmt(r->confirmed_ms,b2),u64_fmt(r->fallback_ms,b3));
}
/* Returns false rather than serving partial JSON if a future status field no longer fits. */
static inline bool pump_json(char *out,size_t cap,const gw_sender *s,uint64_t now,bool wifi) {
    char b0[21],b1[21],b2[21],b3[21],b4[21],b5[21],b6[21],b7[21];
    int n=snprintf(out,cap,
        "{\"float_grounded\":%s,\"receiver_commanded_on\":%s,\"receiver_status_age_ms\":%s,"
        "\"receiver_pause_remaining_ms\":%s,\"last_on_ack_ms\":%s,\"receiver_session\":%s,"
        "\"wifi\":%s,\"pause_remaining_ms\":%s,\"clock_synced\":%s,\"utc_us\":%s,"
        "\"receiver_clock_synced\":%s,\"receiver_clock_sync_age_ms\":%s,\"clock_sync_age_ms\":%s,\"queued\":%u,\"radio\":",
        s->grounded?"true":"false",s->receiver_on?"true":"false",
        u64_fmt(s->receiver_status_ms?now-s->receiver_status_ms:0,b0),
        u64_fmt(s->receiver_pause_until_ms>now?s->receiver_pause_until_ms-now:0,b1),
        u64_fmt(s->last_on_ack_ms,b2),u64_fmt(s->peer,b3),wifi?"true":"false",
        u64_fmt(s->pause_until_ms>now?s->pause_until_ms-now:0,b4),s->clock.valid?"true":"false",
        u64_fmt(gw_utc(&s->clock,now*1000),b5),s->receiver_clock_synced?"true":"false",
        u64_fmt(s->receiver_clock_synced?now-s->receiver_clock_sync_ms:0,b6),
        u64_fmt(s->clock.valid?now-s->clock.synced_ms:0,b7),s->count);
    if(n<0 || (size_t)n>=cap)return false;
    int m=radio_json(out+n,cap-n,&s->radio,now);
    if(m<0 || (size_t)m+2>cap-n)return false;
    memcpy(out+n+m,"}",2);
    return true;
}
