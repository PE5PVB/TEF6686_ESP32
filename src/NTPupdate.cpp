#include "NTPupdate.h"
#include "rtc_rx8010.h"

static WiFiUDP ntpUdp;                 // Own socket, so NTP replies and control-protocol packets on port 9031 never get mixed up
static bool    ntpUdpStarted = false;

void sendNTPpacket(IPAddress &address) {
  byte packetBuffer[NTP_PACKET_SIZE] = {0};

  packetBuffer[0] = 0b11100011; // LI, Version, Mode
  packetBuffer[2] = 6;          // Polling interval
  packetBuffer[3] = 0xEC;       // Peer clock precision

  packetBuffer[12] = 49;        // Reference identifier
  packetBuffer[13] = 0x4E;
  packetBuffer[14] = 49;
  packetBuffer[15] = 52;

  if (!ntpUdp.beginPacket(address, 123)) return;
  ntpUdp.write(packetBuffer, NTP_PACKET_SIZE);
  ntpUdp.endPacket();
}

static uint8_t       _ntpState   = 0;  // 0=idle, 1=waiting for reply
static unsigned long _ntpSendMs  = 0;
static uint8_t       _ntpFailures = 0; // consecutive failed syncs, for the retry back-off
static const unsigned long NTP_TIMEOUT_MS = 3000;

// Time to wait before the next request: 30 minutes after a good sync. After a failed
// one 30 s, doubling up to 32 minutes, so a sync that fails right after connecting
// (DNS not ready yet, no reply in time) is retried soon without hammering the server.
unsigned long ntpInterval() {
  if (NTPupdated) return 1800000UL;
  return 30000UL << (_ntpFailures < 6 ? _ntpFailures : 6);
}

static void ntpFailed() {
  NTPupdated = false;
  radio.rds.ctupdate = true;
  if (_ntpFailures < 255) _ntpFailures++;
}

// Starts an NTP request; ntpPoll() in the main loop takes the reply
void NTPupdate() {
  if (_ntpState == 1) return;  // a request is still in flight
  if (!wifi || WiFi.status() != WL_CONNECTED) {
    NTPupdated = false;
    return;
  }

  IPAddress ntpServerIP;

  if (!ntpUdpStarted) ntpUdpStarted = ntpUdp.begin(localPort);
  if (!ntpUdpStarted) {
    ntpFailed();
    return;
  }

  while (ntpUdp.parsePacket() > 0);     // Drop replies that came in too late

  if (!WiFi.hostByName(ntpServerName, ntpServerIP)) {
    ntpFailed();
    return;
  }

  sendNTPpacket(ntpServerIP);
  _ntpState  = 1;
  _ntpSendMs = millis();
}

void ntpPoll() {
  if (_ntpState != 1) return;

  byte packetBuffer[NTP_PACKET_SIZE];

  int packetSize = ntpUdp.parsePacket();
  if (packetSize >= NTP_PACKET_SIZE && ntpUdp.remotePort() == 123) {
    ntpUdp.read(packetBuffer, NTP_PACKET_SIZE);

    uint64_t secsSince1900 =            // Transmit timestamp, bytes 40-43
      ((uint32_t)packetBuffer[40] << 24) |
      ((uint32_t)packetBuffer[41] << 16) |
      ((uint32_t)packetBuffer[42] << 8)  |
      (uint32_t)packetBuffer[43];
    if (secsSince1900 < 2208988800ULL) secsSince1900 += (1ULL << 32);   // NTP era 1 starts on 7 Feb 2036

    time_t currentTime = (time_t)(secsSince1900 - 2208988800ULL);      // Seconds from 1900 to 1970

    rtc.setTime(currentTime);
    struct tm *t = localtime(&currentTime);
    rx8010_setTime(t);
    rtcset = true;
    NTPupdated = true;
    radio.rds.ctupdate = false;
    _ntpFailures = 0;
    _ntpState = 0;
    return;
  }

  if (millis() - _ntpSendMs >= NTP_TIMEOUT_MS) {
    ntpFailed();
    _ntpState = 0;
  }
}
