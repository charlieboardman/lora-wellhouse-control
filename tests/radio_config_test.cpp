#include <cassert>
#include <cstdio>
#include <climits>
#include <initializer_list>
#include "../firmware/gateway/sender.c"
#include "../firmware/gateway/receiver.c"
#include "../firmware/gateway/frontend.h"
#include "../firmware/sender/status.h"

void gw_deliver(uint32_t,uint16_t,const uint8_t *,size_t,uint8_t) { assert(false); }
void gw_control_done(uint32_t,bool ok) { assert(ok); }
static gw_sender s;
static gw_receiver r;
static uint64_t now;
static const gw_profile saved={12,22}; // persisted starting point, independent of compiled defaults
static gw_packet next(uint8_t kind) {
    gw_packet p={};
    assert(gw_sender_next(&s,now,&p) && p.kind==kind);
    return p;
}
static gw_packet deliver(gw_packet p) {
    uint8_t wire[255]; gw_packet q,ack;
    assert(s.radio.active.sf==r.radio.active.sf);
    size_t n=gw_encode(&p,wire);
    assert(n && gw_decode(&q,wire,n));
    assert(gw_receiver_request(&r,&q,now*1000,&ack)==1);
    return ack;
}
static void exchange(uint8_t kind,bool lose_ack=false) {
    uint8_t old_sf=r.radio.active.sf;
    gw_packet ack=deliver(next(kind));
    assert(ack.kind==kind && r.radio.active.sf==old_sf); // ACK encoded on current settings
    gw_receiver_sent(&r,&ack,now);
    if(lose_ack)gw_sender_timeout(&s,now);
    else assert(gw_sender_reply(&s,&ack,now*1000));
}
static void init() {
    now=100;
    gw_receiver_init(&r,456);gw_sender_init(&s,123,now);
    s.radio.active=s.radio.good=r.radio.active=r.radio.good=saved;
    assert(gw_sender_setting(&s,GW_RECEIVER_POWER,10,now)==503);
    exchange(GW_HELLO);
}
static void tick(uint64_t t) {
    now=t;
    gw_sender_radio_tick(&s,now);
    gw_receiver_radio_tick(&r,now);
}
static void change(enum gw_setting setting,int v) {
    assert(gw_sender_setting(&s,setting,v,now)==202);
    exchange(GW_PROPOSE);
    exchange(GW_PROBE);
    exchange(GW_COMMIT);
    assert(s.radio.change==GW_IDLE && r.radio.phase==GW_STABLE);
    assert(gw_same(s.radio.remote.good,r.radio.good) && r.radio.good.sf==s.radio.good.sf);
}
static void success() {
    init();
    for(int bad:{INT_MIN,-10,23,278,INT_MAX})
        for(auto setting:{GW_SENDER_POWER,GW_RECEIVER_POWER})assert(gw_sender_setting(&s,setting,bad,now)==400);
    for(int bad:{-1,6,13,263,INT_MAX})assert(gw_sender_setting(&s,GW_SF,bad,now)==400);
    change(GW_RECEIVER_POWER,-9);
    assert(r.radio.good.dbm==-9 && s.radio.good.dbm==22);
    s.on_pending=s.grounded=true;
    gw_packet pending=next(GW_ON);
    assert(gw_sender_setting(&s,GW_SENDER_POWER,-9,now)==202);
    tick(now);assert(s.radio.active.dbm==22); // never change under an exchange
    gw_packet ack=deliver(pending);
    assert(gw_sender_reply(&s,&ack,now*1000));
    tick(now);assert(s.radio.active.dbm==-9 && s.radio.good.dbm==22);
    exchange(GW_RADIO_STATUS);assert(s.radio.good.dbm==-9);
    assert(gw_sender_setting(&s,GW_SF,7,now)==202);
    assert(gw_sender_setting(&s,GW_RECEIVER_POWER,22,now)==503);
    assert(gw_sender_control(&s,true,1,now));exchange(GW_PAUSE);
    exchange(GW_PROPOSE);assert(s.radio.good.sf==12 && r.radio.good.sf==12);
    exchange(GW_PROBE,true);assert(r.radio.phase==GW_PROBED && r.radio.good.sf==12);
    tick(now+RADIO_RETRY_MS);
    exchange(GW_PROBE);
    exchange(GW_COMMIT,true);
    tick(now+RADIO_RETRY_MS);
    exchange(GW_COMMIT); // idempotent, same ID, new profile
    assert(s.radio.good.sf==7 && r.radio.good.sf==7 && s.radio.remote.good.dbm==-9);
    assert(s.radio.event==GW_CONFIRMED && r.radio.event==GW_CONFIRMED);
    change(GW_SF,12);change(GW_RECEIVER_POWER,22);
}
static void failures() {
    init();change(GW_SF,9);change(GW_RECEIVER_POWER,8);
    assert(gw_sender_setting(&s,GW_SF,7,now)==202);
    gw_packet p=next(GW_PROPOSE),ack=deliver(p);
    gw_receiver_sent(&r,&ack,now);gw_sender_timeout(&s,now);
    assert(s.radio.active.sf==9 && r.radio.active.sf==7 && s.radio.change==GW_ACK_UNKNOWN);
    assert(!gw_sender_reply(&s,&ack,now*1000));
    tick(now+59999);assert(r.radio.active.sf==7 && s.radio.change==GW_ACK_UNKNOWN);
    tick(now+1);assert(s.radio.active.sf==9 && r.radio.active.sf==9 && r.radio.active.dbm==8);
    assert(s.radio.event==GW_FALLBACK && r.radio.event==GW_FALLBACK);
    exchange(GW_HELLO);assert(s.radio.remote.event==GW_FALLBACK);
    assert(deliver(p).kind==GW_ERROR); // replay after fallback cannot start a second trial
    for(auto setting:{GW_RECEIVER_POWER,GW_SF}) {
        assert(gw_sender_setting(&s,setting,7,now)==202);
        exchange(GW_PROPOSE);
        if(setting==GW_SF)assert(s.radio.active.sf==7 && r.radio.active.sf==7);
        else assert(r.radio.active.dbm==7 && r.radio.good.dbm==8);
        // DATA reaches receiver, but no ACK gets back at its new TX setting/SF.
        exchange(GW_PROBE,true);
        uint64_t deadline=s.radio.until;
        tick(deadline-10000);exchange(GW_PROBE,true);
        assert(s.radio.until==deadline && r.trial_until==deadline);
        tick(deadline-1);assert(r.radio.phase==GW_PROBED && s.radio.change==GW_VERIFYING);
        tick(deadline);assert(s.radio.change==GW_IDLE && r.radio.phase==GW_STABLE);
        assert(s.radio.active.sf==9 && r.radio.active.sf==9 && r.radio.active.dbm==8);
        exchange(GW_HELLO);
    }
    assert(gw_sender_setting(&s,GW_SENDER_POWER,-9,now)==202);
    tick(now);exchange(GW_RADIO_STATUS,true);
    tick(now+60000);assert(s.radio.active.dbm==22 && s.radio.event==GW_FALLBACK);
    exchange(GW_HELLO);
    // Partition across the final COMMIT ACK: last-resort rendezvous, even
    // with non-default previous good settings and no float/Modbus traffic.
    assert(gw_sender_setting(&s,GW_SF,10,now)==202);
    exchange(GW_PROPOSE);exchange(GW_PROBE);exchange(GW_COMMIT,true);
    tick(now+60000);assert(s.radio.good.sf==9 && r.radio.good.sf==10);
    bool rx_needs_recovery=!gw_same(r.radio.good,gw_defaults);
    tick(now+RADIO_RECOVERY_MS);
    assert(gw_same(r.radio.good,gw_defaults) && gw_same(s.radio.good,gw_defaults));
    exchange(GW_HELLO);assert(!rx_needs_recovery || s.radio.remote.event==GW_RECOVERY);
    tick(now+RADIO_STATUS_MS);exchange(GW_RADIO_STATUS);
}
static void invalid_frames() {
    init();
    assert(gw_sender_setting(&s,GW_SF,7,now)==202);
    gw_packet p=next(GW_PROPOSE),bad=p;
    bad.data[1]=32;assert(deliver(bad).kind==GW_ERROR);
    bad=p;bad.data[0]=6;assert(deliver(bad).kind==GW_ERROR);
    bad=p;--bad.length;assert(deliver(bad).kind==GW_ERROR);
    assert(r.radio.phase==GW_STABLE);
    gw_packet ack=deliver(p); // TX failed: no sent callback, no retune
    bad=ack;++bad.data[0];assert(!gw_sender_reply(&s,&bad,now*1000));
    bad=ack;bad.data[2+5]=255;assert(!gw_sender_reply(&s,&bad,now*1000));
    bad=p;bad.kind=GW_COMMIT;assert(deliver(bad).kind==GW_ERROR);
    gw_sender_timeout(&s,now);tick(now+60000);
    assert(r.radio.phase==GW_STABLE && gw_same(r.radio.good,saved));
    assert(!gw_sender_reply(&s,&ack,now*1000));
    uint8_t wire[255];size_t n=gw_encode(&p,wire);wire[1]=1;wire[2]=GW_ON;
    assert(!gw_decode(&p,wire,n)); // version 1 pump traffic is incompatible too
}
static void records() {
    uint8_t rec[GW_RECORD_SIZE];gw_profile v={7,-9};
    gw_record_encode(rec,GW_PICO,v);assert(gw_same(gw_record_decode(rec,sizeof(rec),GW_PICO),v));
    for(size_t i=0;i<sizeof(rec);++i) {
        rec[i]^=2;assert(gw_same(gw_record_decode(rec,sizeof(rec),GW_PICO),gw_defaults));rec[i]^=2;
        assert(gw_same(gw_record_decode(rec,i,GW_PICO),gw_defaults));
    }
    assert(gw_same(gw_record_decode(rec,sizeof(rec),GW_ESP),gw_defaults));
    gw_record_encode(rec,GW_ESP,v);assert(gw_same(gw_record_decode(rec,sizeof(rec),GW_ESP),v));
    // Correct CRC cannot legitimize an out-of-range PA value.
    rec[13]=32;uint16_t crc=gw_crc(rec,14);rec[14]=(uint8_t)crc;rec[15]=(uint8_t)(crc>>8);
    assert(gw_same(gw_record_decode(rec,sizeof(rec),GW_ESP),gw_defaults));
}
static void http() {
    const char *get="GET /radio/status HTTP/1.1\r\n\r\n";
    assert(gw_http(get,strlen(get))==HTTP_RADIO);
    const char *paths[]={"sender-power","receiver-power","sf"};
    const enum gw_http_route routes[]={HTTP_SENDER_POWER,HTTP_RECEIVER_POWER,HTTP_SF};
    for(unsigned i=0;i<3;i++){
        char req[180];int val;
        for(const char *bad:{"","-","+","--9","12x","22&x=1","2.2","99999999999999999999"}){
            snprintf(req,sizeof(req),"POST /radio/%s?value=%s HTTP/1.1\r\n\r\n",paths[i],bad);
            assert(gw_http(req,strlen(req))==routes[i] && !gw_http_radio_value(req,&val));
        }
        snprintf(req,sizeof(req),"POST /radio/%s?value=%s HTTP/1.1\r\n\r\n",paths[i],i==2?"12":"-9");
        assert(gw_http(req,strlen(req))==routes[i] && gw_http_radio_value(req,&val) && val==(i==2?12:-9));
        snprintf(req,sizeof(req),"GET /radio/%s?value=8 HTTP/1.1\r\n\r\n",paths[i]);
        assert(gw_http(req,strlen(req))==HTTP_UNKNOWN);
    }
}
int main(int argc,char **) {
    if(argc==2) {
        char buf[PUMP_JSON_CAP];printf("%zu\n",sizeof(buf));
        gw_sender_init(&s,123,0);assert(pump_json(buf,sizeof(buf),&s,100,false));puts(buf);
        init();change(GW_RECEIVER_POWER,-9);
        assert(pump_json(buf,sizeof(buf),&s,now,true));puts(buf);
        assert(gw_sender_setting(&s,GW_SF,7,now)==202);exchange(GW_PROPOSE);exchange(GW_PROBE);
        assert(pump_json(buf,sizeof(buf),&s,now,true));puts(buf);
        assert(!pump_json(buf,64,&s,now,true));
        exchange(GW_COMMIT);
        assert(gw_sender_setting(&s,GW_RECEIVER_POWER,8,now)==202);exchange(GW_PROPOSE);exchange(GW_PROBE);
        assert(pump_json(buf,sizeof(buf),&s,now,true));puts(buf);
        tick(now+RADIO_TRIAL_MS);exchange(GW_HELLO);
        assert(pump_json(buf,sizeof(buf),&s,now,true));puts(buf);
        return 0;
    }
    success();failures();invalid_frames();records();http();
    puts("PASS coordinated radio trials, lost ACKs, rollback/recovery, bounds, profile records and HTTP");
}
