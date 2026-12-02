#include <cassert>
#include <cstdio>
#include <string>
#include "../firmware/gateway/sender.c"
#include "../firmware/sender/pump_http.h"

static gw_sender s;
static gw_packet p;
static unsigned deliveries;
void gw_control_done(uint32_t,bool) {}
void gw_deliver(uint32_t client,uint16_t,const uint8_t *,size_t,uint8_t) {
    assert(client==123); // No internal read may reach a TCP/HTTP callback.
    ++deliveries;
}
static void init() {
    gw_sender_init(&s,1,0);
    const gw_speed_config config={1,60,4000,2,30}; // Independent of the installation's defaults.
    assert(gw_sender_speed_config(&s,&config,0));
    s.peer=s.known_peer=2;
    deliveries=0;
}
static void next(uint64_t ms,int kind) {
    assert(gw_sender_next(&s,ms,&p) && p.kind==kind);
}
static void ack(uint64_t ms) {
    p.length=9;
    memset(p.data,0,p.length);
    assert(gw_sender_reply(&s,&p,ms*1000));
}
static void begin_poll(uint64_t ms) {
    gw_sender_sample(&s,true,ms);
    if(s.on_pending){next(ms,GW_ON);ack(ms);}
    next(ms,GW_REQUEST);
    const uint8_t read[]={VFD_SLAVE_ADDRESS,3,0x21,0,0,4};
    assert(p.length==sizeof(read) && !memcmp(p.data,read,sizeof(read)));
    assert(s.speed.inflight && s.active && !s.count);
}
static void result(uint64_t ms,const uint8_t *data,size_t n) {
    p.kind=GW_RESULT;
    p.length=16+n;
    memset(p.data,0,16);
    p.data[1]=(uint8_t)n;p.data[15]=1;
    memcpy(p.data+16,data,n);
    assert(gw_sender_reply(&s,&p,ms*1000));
}
static void measurement(uint64_t ms,unsigned status,unsigned hz,unsigned fault=0) {
    // Warning, direction, keypad lock and 60 Hz command must not affect the decision.
    uint8_t data[]={VFD_SLAVE_ADDRESS,3,8,17,(uint8_t)fault,8,(uint8_t)(0x18|status),
                    0x17,0x70,(uint8_t)(hz>>8),(uint8_t)hz};
    result(ms,data,sizeof(data));
}
static void poll(uint64_t ms,unsigned status=3,unsigned hz=3999,unsigned fault=0) {
    begin_poll(ms);measurement(ms,status,hz,fault);
}
static std::string status(uint64_t now) {
    char json[PUMP_STATUS_SIZE];
    assert(gw_pump_status(json,sizeof(json),&s,true,now));
    assert(strstr(json,"\"float_grounded\":") && strstr(json,"\"queued\":"));
    const char *speed=strstr(json,"\"speed_check\":");
    assert(speed);
    return speed;
}
static bool configure(const char *query,uint64_t now) {
    std::string r=std::string("POST " GW_SPEED_PATH)+query+" HTTP/1.1\r\n\r\n";
    assert(gw_http(r.c_str(),r.size())==HTTP_SPEED);
    return gw_http_speed_config(&s,r.c_str(),now);
}
static void one_low() {
    init();
    poll(30000);poll(60000);
    assert(!s.speed.low_count && !s.control_pending);
    poll(90000);
    assert(s.speed.low_count==1 && !s.control_pending);
}
int main() {
    gw_sender_init(&s,1,0);
    const auto &defaults=s.speed.config;
    assert(defaults.enabled==SPEED_CHECK_ENABLED && defaults.min_run_s==SPEED_CHECK_MIN_RUN_S &&
           defaults.min_centi_hz==SPEED_CHECK_MIN_CENTI_HZ && defaults.low_reads==SPEED_CHECK_LOW_READS &&
           defaults.poll_s==SPEED_CHECK_POLL_S);
    init();
    assert(status(0)=="\"speed_check\":{\"enabled\":true,\"unit\":"+std::to_string(VFD_SLAVE_ADDRESS)+
           ",\"min_run_s\":60,\"min_hz\":40.00,"
           "\"low_reads\":2,\"poll_s\":30,\"last_poll_ms\":null,\"result\":\"never\",\"error_code\":0,"
           "\"running\":null,\"fault\":null,\"output_hz\":null,\"low_count\":0,"
           "\"last_fault\":null,\"last_trip\":null,\"trip_count\":0}}");
    one_low();
    poll(120000,3,4000); // Equality breaks the streak without restarting the RUN timer.
    assert(!s.speed.low_count && !s.control_pending);
    poll(150000);assert(s.speed.low_count==1);
    poll(180000);
    assert(s.speed.trip_count==1 && s.control_pending && s.control_kind==GW_PAUSE && !s.control_client);
    assert(status(180000).find("\"last_trip\":{\"time_ms\":180000,\"output_hz\":39.99,"
                                "\"reason\":\"speed_not_reached\"},\"trip_count\":1}}")!=std::string::npos);
    next(180000,GW_PAUSE);
    uint64_t expiry=s.pause_until_ms;
    assert(gw_get64(p.data)==PAUSE_MS && expiry==180000+PAUSE_MS);
    gw_sender_timeout(&s,180500);
    next(181000,GW_PAUSE);ack(181000); // Same pause path, no second event or extension.
    gw_sender_sample(&s,true,expiry-1);
    assert(!gw_sender_next(&s,expiry-1,&p) && s.speed.trip_count==1 && s.pause_until_ms==expiry);
    poll(expiry);
    assert(!s.speed.low_count && !s.control_pending);
    poll(expiry+30000);poll(expiry+60000);poll(expiry+90000);
    assert(s.speed.trip_count==2 && !deliveries);

    for(unsigned stopped:{0u,1u,2u}) {
        one_low();poll(120000,stopped);poll(150000);
        assert(!s.speed.low_count && !s.speed.trip_count && s.speed.run_since_ms==150000);
    }
    one_low();poll(120000,3,1,49);
    assert(!s.control_pending && !s.speed.trip_count && !s.speed.low_count);
    assert(status(120000).find("\"running\":true,\"fault\":true,\"output_hz\":0.01")!=std::string::npos);
    poll(150000);
    assert(!s.speed.low_count && status(150000).find("\"last_fault\":{\"time_ms\":120000,\"code\":49}")!=std::string::npos);

    const uint8_t exception[]={VFD_SLAVE_ADDRESS,0x83,2},bad[]={VFD_SLAVE_ADDRESS,3,6};
    for(unsigned error=0;error<4;error++) {
        one_low();begin_poll(120000);
        if(error==0){result(120000,exception,sizeof(exception));assert(s.speed.result==SPEED_EXCEPTION && s.speed.error==2);}
        if(error==1){result(120000,bad,sizeof(bad));assert(s.speed.result==SPEED_BAD_REPLY);}
        if(error==2){p.kind=GW_ERROR;p.length=1;p.data[0]=11;assert(gw_sender_reply(&s,&p,120000000));assert(s.speed.result==SPEED_READ_ERROR);}
        if(error==3){gw_sender_timeout(&s,120000);assert(s.speed.result==SPEED_TIMEOUT && !s.retry_pending);}
        assert(status(120000).find("\"running\":null,\"fault\":null,\"output_hz\":null,\"low_count\":0")!=std::string::npos);
        poll(150000);assert(!s.speed.low_count && !s.control_pending);
    }

    // Policy, control and float changes during the last read invalidate its evidence.
    one_low();begin_poll(120000);
    assert(configure("enabled=0",120001));measurement(120002,3,1);
    assert(!s.speed.trip_count && !s.control_pending);
    gw_sender_sample(&s,true,150000);next(150000,GW_ON);ack(150000);
    assert(!gw_sender_next(&s,150000,&p));
    assert(!configure("enabled=1&poll_s=14",150000) && !s.speed.config.enabled);
    for(const char *bad_query:{"enabled=-1","low_reads=0","min_run_s=3601","min_centi_hz=60001","poll_s=999999999",
                               "enabled=1&enabled=0","unknown=1","enabled=1x","enabled=1&",""})
        assert(!configure(bad_query,150000));
    assert(configure("low_reads=1&enabled=1&min_centi_hz=4501&poll_s=15&min_run_s=1",150000));
    poll(165000,3,4500);
    assert(!s.control_pending);poll(180000,3,4500);assert(s.control_pending);
    one_low();begin_poll(120000);
    gw_sender_sample(&s,false,120001);gw_sender_sample(&s,true,120002);measurement(120003,3,1);
    assert(!s.control_pending && !s.speed.tracking);
    gw_sender_sample(&s,false,150000);assert(!gw_sender_next(&s,150000,&p));
    one_low();begin_poll(120000);
    assert(gw_sender_control(&s,false,123,120001));measurement(120002,3,1);
    next(120002,GW_RESUME);assert(!s.speed.trip_count);

    // A due poll never occupies a waiting slot or displaces a client's last-result.
    init();gw_sender_sample(&s,true,30000);
    const uint8_t client[]={7,3,0,5,0,1},answer[]={7,3,2,0,1};
    for(unsigned i=0;i<GW_QUEUE_SIZE;i++)assert(!gw_sender_submit(&s,123,i,client,sizeof(client),30000));
    next(30000,GW_ON);ack(30000);
    for(unsigned i=0;i<GW_QUEUE_SIZE;i++) {
        next(30000,GW_REQUEST);
        assert(!s.speed.inflight && p.data[0]==7 && s.job.tcp_id==i);
        result(30000,answer,sizeof(answer));
    }
    assert(s.speed.result==SPEED_NEVER && deliveries==GW_QUEUE_SIZE);
    uint32_t id=s.completed_id;
    begin_poll(30000); // The queue just drained with the check still due.
    for(unsigned i=0;i<GW_QUEUE_SIZE;i++)assert(!gw_sender_submit(&s,123,i,client,sizeof(client),30001));
    gw_sender_timeout(&s,30002);
    assert(s.completed_id==id && s.last_unit==7 && !s.retry_pending && deliveries==GW_QUEUE_SIZE);
    next(30002,GW_REQUEST);assert(p.data[0]==7 && !s.speed.inflight);

    // Every due time falls inside a client exchange, with another client waiting.
    // The idle dispatch after BOTH clients must still build a single run/low streak.
    init();
    for(unsigned i=0;i<4;i++) {
        uint64_t due=30000+i*32000;
        gw_sender_sample(&s,true,due-100);
        if(s.on_pending){next(due-100,GW_ON);ack(due-100);}
        for(unsigned j=0;j<2;j++)assert(!gw_sender_submit(&s,123,j,client,sizeof(client),due-100));
        next(due-100,GW_REQUEST);assert(!s.speed.inflight && s.count==1);
        result(due+100,answer,sizeof(answer));
        gw_sender_sample(&s,true,due+100);
        if(s.on_pending){next(due+100,GW_ON);ack(due+100);}
        next(due+100,GW_REQUEST);assert(!s.speed.inflight && s.job.tcp_id==1);
        result(due+2000,answer,sizeof(answer));
        poll(due+2000);
        assert(s.control_pending==(i==3));
        if(i<3)assert(s.speed.run_since_ms==32000 && s.speed.low_count==(i==2?1u:0u));
    }
    assert(deliveries==8 && s.speed.trip_count==1 && s.control_kind==GW_PAUSE);

    // The gap is between completed supervisor reads, not due times or dispatches.
    one_low();assert(configure("enabled=1",179999)); // Reapplying the same setting is not a discontinuity.
    poll(180000);assert(s.speed.trip_count==1); // Exactly 3 intervals is valid.
    one_low();begin_poll(180000);measurement(180001,3,3999);
    assert(!s.control_pending && !s.speed.low_count && s.speed.run_since_ms==180001);
    one_low();begin_poll(180000);gw_sender_sample(&s,true,180001);
    assert(!s.speed.tracking && !s.speed.low_count);
    measurement(180002,3,3999); // An in-flight fresh read can start qualification again.
    assert(!s.control_pending && s.speed.tracking && s.speed.run_since_ms==180002);

    init();gw_sender_sample(&s,true,30000);next(30000,GW_ON);ack(30000);
    gw_sender_ntp(&s,30000000,UINT64_C(1800000000000000));next(30000,GW_SYNC);
    gw_sender_timeout(&s,31000);next(31000,GW_SYNC); // Due sync and its retry both go first.
    init();gw_sender_sample(&s,true,30000);next(30000,GW_ON);ack(30000);
    gw_sender_ntp(&s,30000000,UINT64_C(1800000000000000));
    s.sync_retry_ms=31000;assert(!gw_sender_next(&s,30000,&p)); // Don't overlap a scheduled sync.
    s.sync_retry_ms=90000;begin_poll(30000); // Long backoff leaves this idle slot available.
    init();gw_sender_sample(&s,true,30000);next(30000,GW_ON);ack(30000);
    assert(!gw_sender_next(&s,50000,&p)); // Too close to the next ON's 60s deadline.
    assert(gw_sender_control(&s,true,123,50000));next(50000,GW_PAUSE);ack(50000);
    assert(!gw_sender_next(&s,51000,&p) && s.speed.result==SPEED_NEVER);
    puts("PASS GS30 supervision: register decoding, trip/re-arm, faults, errors, client deferral, gap expiry, HTTP settings and status JSON");
}
