#pragma once
#include "../gateway/sender.h"
#include "../gateway/frontend.h"

/* Called only after gw_http validated the method, path prefix and request line.
 * Apply the entire query or nothing. Settings remain local to this boot. */
static inline bool gw_http_speed_config(gw_sender *s,const char *request,uint64_t now) {
    gw_speed_config c=s->speed.config;
    const char *p=request+sizeof("POST " GW_SPEED_PATH)-1;
    struct {const char *key;unsigned *value;} fields[]={
        {"enabled=",&c.enabled},{"min_run_s=",&c.min_run_s},{"min_centi_hz=",&c.min_centi_hz},
        {"low_reads=",&c.low_reads},{"poll_s=",&c.poll_s}
    };
    unsigned seen=0;
    for(;;) {
        unsigned i=0;
        for(;i<sizeof(fields)/sizeof(fields[0]);i++) {
            size_t len=strlen(fields[i].key);
            if(!strncmp(p,fields[i].key,len)){p+=len;break;}
        }
        if(i==sizeof(fields)/sizeof(fields[0]) || (seen&(1u<<i)) || *p<'0' || *p>'9')return false;
        seen|=1u<<i;
        unsigned n=0;
        do {n=n*10u+(unsigned)(*p++-'0');if(n>65535)return false;} while(*p>='0' && *p<='9');
        *fields[i].value=n;
        if(*p==' ')return gw_sender_speed_config(s,&c,now);
        if(*p++!='&')return false;
    }
}

/* Don't rely on Pico printf's optional long long or floating point support. */
static inline const char *u64_fmt(uint64_t v,char buf[21]) {
    char *p=buf+20;*p=0;
    do {*--p=(char)('0'+(v%10));v/=10;} while(v);
    return p;
}
static inline const char *hz_fmt(uint16_t centi_hz,char buf[8]) {
    snprintf(buf,8,"%u.%02u",centi_hz/100u,centi_hz%100u);
    return buf;
}
static inline const char *json_bool(bool v) {return v?"true":"false";}
#define PUMP_STATUS_SIZE 1280
static inline bool gw_pump_status(char *json,size_t size,const gw_sender *s,bool connected,uint64_t now) {
    const gw_speed_check *v=&s->speed;
    const bool valid=v->result==SPEED_OK;
    static const char *const results[]={"never","ok","timeout","read_error","bad_reply","exception"};
    char b0[21],b1[21],b2[21],b3[21],b4[21],b5[21],b6[21],b7[21],bp[21],hz[8],min_hz[8];
    char trip[108]="null",fault[64]="null";
    if(v->trip_count)snprintf(trip,sizeof(trip),"{\"time_ms\":%s,\"output_hz\":%s,\"reason\":\"speed_not_reached\"}",
                              u64_fmt(v->trip_ms,b0),hz_fmt(v->trip_centi_hz,hz));
    if(v->last_fault)snprintf(fault,sizeof(fault),"{\"time_ms\":%s,\"code\":%u}",u64_fmt(v->fault_ms,b0),v->last_fault);
    int n=snprintf(json,size,
        "{\"float_grounded\":%s,\"receiver_commanded_on\":%s,\"receiver_status_age_ms\":%s,"
        "\"receiver_pause_remaining_ms\":%s,\"last_on_ack_ms\":%s,\"receiver_session\":%s,"
        "\"wifi\":%s,\"pause_remaining_ms\":%s,\"clock_synced\":%s,\"utc_us\":%s,"
        "\"receiver_clock_synced\":%s,\"receiver_clock_sync_age_ms\":%s,\"clock_sync_age_ms\":%s,\"queued\":%u,"
        "\"speed_check\":{\"enabled\":%s,\"unit\":%u,\"min_run_s\":%u,\"min_hz\":%s,\"low_reads\":%u,\"poll_s\":%u,"
        "\"last_poll_ms\":%s,\"result\":\"%s\",\"error_code\":%u,\"running\":%s,\"fault\":%s,\"output_hz\":%s,"
        "\"low_count\":%u,\"last_fault\":%s,\"last_trip\":%s,\"trip_count\":%u}}",
        json_bool(s->grounded),json_bool(s->receiver_on),u64_fmt(s->receiver_status_ms?now-s->receiver_status_ms:0,b0),
        u64_fmt(s->receiver_pause_until_ms>now?s->receiver_pause_until_ms-now:0,b1),u64_fmt(s->last_on_ack_ms,b2),
        u64_fmt(s->peer,b3),json_bool(connected),u64_fmt(s->pause_until_ms>now?s->pause_until_ms-now:0,b4),
        json_bool(s->clock.valid),u64_fmt(gw_utc(&s->clock,now*1000),b5),json_bool(s->receiver_clock_synced),
        u64_fmt(s->receiver_clock_synced?now-s->receiver_clock_sync_ms:0,b6),
        u64_fmt(s->clock.valid?now-s->clock.synced_ms:0,b7),s->count,
        json_bool(v->config.enabled),VFD_SLAVE_ADDRESS,v->config.min_run_s,hz_fmt(v->config.min_centi_hz,min_hz),
        v->config.low_reads,v->config.poll_s,v->result==SPEED_NEVER?"null":u64_fmt(v->poll_ms,bp),results[v->result],
        v->error,valid?json_bool(v->running):"null",valid?json_bool(v->fault):"null",valid?hz_fmt(v->centi_hz,hz):"null",
        (unsigned)v->low_count,fault,trip,(unsigned)v->trip_count);
    return n>=0 && (size_t)n<size;
}
