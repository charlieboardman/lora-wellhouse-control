#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/* Preserve the SX1262's half-dBm RSSI and signed quarter-dB SNR resolution. */
typedef struct { uint8_t rssi_raw; int8_t snr_qdb; bool known; } gw_signal;
static inline gw_signal gw_signal_decode(uint8_t rssi,uint8_t snr) {
    gw_signal s={rssi,(int8_t)(snr<128?(int)snr:(int)snr-256),true};
    return s;
}
/* Exact decimal numbers for JSON and HEALTH, without float printf on Pico. */
static inline const char *gw_db_fmt(int16_t quarters,char buf[12]) {
    unsigned mag=(unsigned)(quarters<0?-quarters:quarters);
    snprintf(buf,12,"%s%u.%02u",quarters<0?"-":"",mag/4,(mag%4)*25);
    return buf;
}
static inline const char *gw_rssi_fmt(gw_signal s,char buf[12]) {
    return s.known?gw_db_fmt(-2*s.rssi_raw,buf):"null";
}
static inline const char *gw_snr_fmt(gw_signal s,char buf[12]) {
    return s.known?gw_db_fmt(s.snr_qdb,buf):"null";
}
