#ifndef NTP_H
#define NTP_H

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiUdp.h>
#include <ESP32Time.h>              // https://github.com/fbiego/ESP32Time
#include <TimeLib.h>
#include "TEF668X.h"

static const char ntpServerName[] = "0.pool.ntp.org";
static const int localPort = 8944;
const int NTP_PACKET_SIZE = 48; // NTP time is in the first 48 bytes of message

extern ESP32Time rtc;
extern WiFiClient RemoteClient;
extern WiFiUDP Udp;
extern TEF6686 radio;

extern bool wifi;
extern bool NTPupdated;
extern bool rtcset;

void sendNTPpacket(IPAddress &address);
void NTPupdate();
void ntpPoll();
unsigned long ntpInterval();  // time to wait before the next NTPupdate()
#endif
