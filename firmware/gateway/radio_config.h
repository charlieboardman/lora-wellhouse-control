#pragma once
#include "protocol.h"

typedef struct { uint8_t sf; int8_t dbm; } gw_profile;
static const gw_profile gw_defaults = {LORA_SF, TX_POWER_DBM};
static inline bool gw_sf_valid(int sf) { return sf >= 7 && sf <= 12; }
static inline bool gw_dbm_valid(int dbm) { return dbm >= -9 && dbm <= 22; }
static inline bool gw_same(gw_profile a, gw_profile b) {
    return a.sf == b.sf && a.dbm == b.dbm;
}
static inline void gw_pack_profile(uint8_t *p, gw_profile v) {
    p[0] = v.sf; p[1] = (uint8_t)(v.dbm + 9);
}
static inline bool gw_unpack_profile(const uint8_t *p, gw_profile *v) {
    if (!gw_sf_valid(p[0]) || !gw_dbm_valid((int)p[1] - 9)) return false;
    v->sf = p[0]; v->dbm = (int8_t)((int)p[1] - 9);
    return true;
}

enum gw_rx_phase { GW_STABLE, GW_STAGED, GW_TRIAL, GW_PROBED };
enum gw_radio_event { GW_NO_EVENT, GW_CONFIRMED, GW_FALLBACK, GW_RECOVERY };
typedef struct {
    gw_profile active, good;
    enum gw_rx_phase phase;
    enum gw_radio_event event;
} gw_radio_report;
#define GW_REPORT_SIZE 6
static inline void gw_pack_report(uint8_t *p, const gw_radio_report *r) {
    gw_pack_profile(p,r->active); gw_pack_profile(p+2,r->good);
    p[4]=(uint8_t)r->phase; p[5]=(uint8_t)r->event;
}
static inline bool gw_unpack_report(const uint8_t *p, gw_radio_report *r) {
    if (p[4]>GW_PROBED || p[5]>GW_RECOVERY ||
        !gw_unpack_profile(p,&r->active) || !gw_unpack_profile(p+2,&r->good)) return false;
    r->phase=(enum gw_rx_phase)p[4]; r->event=(enum gw_radio_event)p[5];
    return true;
}

/* One versioned record per board/pair. No native struct layout in flash. */
#define GW_RECORD_SIZE 16u
enum gw_record_role { GW_PICO=1, GW_ESP };
static inline void gw_record_encode(uint8_t *p, enum gw_record_role role, gw_profile good) {
    p[0]='R'; p[1]='F'; p[2]=1; p[3]=(uint8_t)role;
    gw_put64(p+4,GW_LINK_ID); gw_pack_profile(p+12,good);
    uint16_t crc=gw_crc(p,14); p[14]=(uint8_t)crc; p[15]=(uint8_t)(crc>>8);
}
static inline gw_profile gw_record_decode(const uint8_t *p, size_t n, enum gw_record_role role) {
    gw_profile v;
    if (n==GW_RECORD_SIZE && p[0]=='R' && p[1]=='F' && p[2]==1 && p[3]==role &&
        gw_get64(p+4)==GW_LINK_ID && !gw_crc(p,n) && gw_unpack_profile(p+12,&v)) return v;
    return gw_defaults;
}
