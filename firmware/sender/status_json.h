#pragma once
#include "../gateway/sender.h"

static inline const char *u64_fmt(uint64_t v,char buf[21]) {
    char *p=buf+20;*p=0;
    do {*--p=(char)('0'+(v%10));v/=10;} while(v);
    return p;
}
static inline int pump_status_json(char *json,size_t size,const gw_sender *s,uint64_t now,bool connected) {
    char b0[21],b1[21],b2[21],b3[21],b4[21],b5[21],b6[21],b7[21],local_age[21],remote_age[21];
    char lr[12],ls[12],rr[12],rs[12];
    return snprintf(json,size,
        "{\"float_grounded\":%s,\"receiver_commanded_on\":%s,\"receiver_status_age_ms\":%s,"
        "\"receiver_pause_remaining_ms\":%s,\"last_on_ack_ms\":%s,\"receiver_session\":%s,"
        "\"wifi\":%s,\"pause_remaining_ms\":%s,\"clock_synced\":%s,\"utc_us\":%s,"
        "\"receiver_clock_synced\":%s,\"receiver_clock_sync_age_ms\":%s,\"clock_sync_age_ms\":%s,\"queued\":%u,"
        "\"local_rssi_dbm\":%s,\"local_snr_db\":%s,\"local_signal_age_ms\":%s,"
        "\"remote_rssi_dbm\":%s,\"remote_snr_db\":%s,\"remote_signal_age_ms\":%s}",
        s->grounded?"true":"false",s->receiver_on?"true":"false",
        u64_fmt(s->receiver_status_ms?now-s->receiver_status_ms:0,b0),
        u64_fmt(s->receiver_pause_until_ms>now?s->receiver_pause_until_ms-now:0,b1),
        u64_fmt(s->last_on_ack_ms,b2),u64_fmt(s->peer,b3),connected?"true":"false",
        u64_fmt(s->pause_until_ms>now?s->pause_until_ms-now:0,b4),s->clock.valid?"true":"false",
        u64_fmt(gw_utc(&s->clock,now*1000),b5),s->receiver_clock_synced?"true":"false",
        u64_fmt(s->receiver_clock_synced?now-s->receiver_clock_sync_ms:0,b6),
        u64_fmt(s->clock.valid?now-s->clock.synced_ms:0,b7),s->count,
        gw_rssi_fmt(s->local_signal,lr),gw_snr_fmt(s->local_signal,ls),
        s->local_signal.known?u64_fmt(now-s->local_signal_ms,local_age):"null",
        gw_rssi_fmt(s->remote_signal,rr),gw_snr_fmt(s->remote_signal,rs),
        s->remote_signal.known?u64_fmt(now-s->receiver_status_ms,remote_age):"null");
}
