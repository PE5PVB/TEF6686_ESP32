#include "comms.h"
#include "constants.h"
#include <EEPROM.h>
#include <ESPmDNS.h>
#include <lwip/sockets.h>

// XDR-GTK scan, bandwidth and login state
static bool MPXsetbyXDR = false;
static bool scanner_is_am = false;
static bool XDRGTKdata;
static byte BWsetRecall;
static int scanner_filter;
static int XDRBWset;
static int XDRBWsetold;
static String cryptedpassword;
static String salt;
static String saltkey = "                ";
static unsigned int freq_scan;
static unsigned int scanner_end;
static unsigned int scanner_start;
static unsigned int scanner_step;
static unsigned long signalstatustimer;
static uint8_t buff_pos;
extern mem presets[];

static char hostname[] = "tef";                                                                 // For mDNS, and given to the router with DHCP so the name also works where mDNS does not reach

static bool _wifiServicesUp = false;

// Output to the TCP client (XDR-GTK or RDS Spy) without ever blocking the main loop.
// NetworkClient::write() waits up to 10 s when the peer acknowledges slowly, as an
// Android hotspot does, which froze the display while the audio kept playing (#979).
// Data is sent with MSG_DONTWAIT; what does not fit is kept in a small pending
// buffer and goes out first next time. When that buffer is full as well, new data is
// dropped rather than queued, so after a frequency change the client is not fed
// several seconds of data from the previous station.
static String _tcpPending;
static const size_t TCP_PENDING_MAX = 1024;

static void tcpFlushPending() {
  int fd = RemoteClient.fd();
  if (fd < 0 || _tcpPending.length() == 0) return;
  int sent = send(fd, _tcpPending.c_str(), _tcpPending.length(), MSG_DONTWAIT);
  if (sent <= 0) return;
  _tcpPending.remove(0, sent);
}

void TcpPrint(const String &text) {
  if (!RemoteClient.connected()) {
    _tcpPending = "";
    return;
  }
  tcpFlushPending();
  if (_tcpPending.length() + text.length() > TCP_PENDING_MAX) return;  // peer too slow: drop
  _tcpPending += text;
  tcpFlushPending();
}

// Tell the XDR-GTK client (FM-DX webserver) where we are after a tune that it did not
// request itself, e.g. one that came in over UDP from TEF Logger or StationList (issue #982).
// RDS Spy gets a RESET line at every change of frequency that it did not make itself (the knob, XDR-GTK, StationList, a memory, seek ...)
static uint32_t RDSSpyKey() {
  if (band == BAND_FM) return (uint32_t)frequency * 10 + radio.getKHz(frequency);
  if (band == BAND_OIRT) return 0x1000000UL + (uint32_t)frequency_OIRT * 10 + radio.getKHz(frequency_OIRT);
  return 0x2000000UL + frequency_AM;
}
static uint32_t rdsSpyKey;

// The tool tuned itself: it resets its own data, no line from here
void RDSSpyAccept() {
  rdsSpyKey = RDSSpyKey();
}

void RDSSpyReset() {
  if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
  if (RDSSPYTCP) TcpPrint("G:\r\nRESET-------\r\n\r\n");
  rdsSpyKey = RDSSpyKey();
}

// Called right after the commands were handled, before any group is sent: a frequency that nobody reported yet gets its RESET
void RDSSpyCheck() {
  if ((RDSSPYUSB || RDSSPYTCP) && RDSSpyKey() != rdsSpyKey) RDSSpyReset();
}

void AnnounceFreq() {
  if (!(XDRGTKUSB || XDRGTKTCP)) return;
  if (band == BAND_FM) DataPrint("M0\nT" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
  else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10 + radio.getKHz(frequency_OIRT)) + "\n");
  else DataPrint("M1\nT" + String(frequency_AM) + "\n");
}

void Communication() {
  if (!menu) {
    if (wifi && _wifiServicesUp) {
      int packetSize = Udp.parsePacket();
      if (packetSize > 0) {
        char packetBuffer[256];             // Longer datagrams are truncated
        if (packetSize > (int)sizeof(packetBuffer) - 1) packetSize = sizeof(packetBuffer) - 1;
        Udp.read(packetBuffer, packetSize);
        packetBuffer[packetSize] = '\0';

        String packet = String(packetBuffer);

        if (packet.equals("from=StationList;freq=?;bandwidth=?")) {
          ShowFreq(0);
          return;
        }

        externaltune = true;

        if (packet.charAt(0) == '*') {
          if (afscreen) BuildAdvancedRDS();
          char command = packet.charAt(1);
          switch (command) {
            case 'U':
            case 'D':
              tunemode = TUNE_MAN;
              ShowTuneMode();
              if (command == 'U') TuneUp(); else TuneDown();
              ShowFreq(0);
              AnnounceFreq();
              break;

            case '>':
            case '<':
              if (command == '>') direction = true; else direction = false;
              Seek(direction);
              ShowFreq(0);
              break;

            case 'T':
              uint16_t freqtemp;
              freqtemp = packet.substring(2).toInt();
              if (band == BAND_FM) freqtemp -= ConverterSet * 100;
              if (seek) seek = false;
              radio.clearRDS(fullsearchrds);

              if (freqtemp >= LowEdgeOIRTSet && freqtemp <= HighEdgeOIRTSet) {
                frequency_OIRT = freqtemp;
                if (afscreen || advancedRDS) {
                  BuildDisplay();
                  SelectBand();
                }
                if (band != BAND_OIRT) {
                  band = BAND_OIRT;
                  SelectBand();
                }
                radio.SetFreq(frequency_OIRT);
              } else if (freqtemp >= FREQ_FM_LOW_EDGE_MIN && freqtemp <= FREQ_FM_HIGH_EDGE_MAX) {
                frequency = freqtemp;
                if (afscreen || advancedRDS) {
                  BuildDisplay();
                  SelectBand();
                }
                if (band != BAND_FM) {
                  band = BAND_FM;
                  SelectBand();
                }
                radio.SetFreq(frequency);
              }
              ShowFreq(0);
              AnnounceFreq();
              break;

            case 'S': if (!scandxmode) startFMDXScan(); break;
            case 'E': if (scandxmode) cancelDXScan(); break;

            case 'R': radio.clearRDS(fullsearchrds); break;
          }
          externaltune = false;
          return;
        }

        int symPos = packet.indexOf("freq=");

        if (symPos != -1) {
          String stlfreq = packet.substring(symPos + 5);
          int freqValue = stlfreq.toInt();

          if (afscreen) BuildAdvancedRDS();

          unsigned int tempfreq;
          if ((freqValue / 10000) >= FREQ_FM_LOW_EDGE_MIN && (freqValue / 10000) <= FREQ_FM_HIGH_EDGE_MAX) {
            tempfreq = freqValue / 10000;
            if (scandxmode) cancelDXScan();

            if (tempfreq >= FREQ_FM_OIRT_START && tempfreq <= FREQ_FM_OIRT_END) {
              frequency_OIRT = tempfreq;
              if (band != BAND_OIRT) {
                band = BAND_OIRT;
                SelectBand();
              }
              radio.SetFreq(frequency_OIRT);
            } else {
              frequency = tempfreq;
              if (band != BAND_FM) {
                band = BAND_FM;
                SelectBand();
              }
              radio.SetFreq(frequency);
            }
          }

          if ((freqValue / 1000) >= FREQ_LW_LOW_EDGE_MIN && (freqValue / 1000) <= FREQ_SW_END) {
            tempfreq = freqValue / 1000;
            if (scandxmode) cancelDXScan();
            if (afscreen || advancedRDS) {
              BuildDisplay();
              SelectBand();
            }

            if (tempfreq >= FREQ_LW_LOW_EDGE_MIN && tempfreq <= FREQ_LW_HIGH_EDGE_MAX) {
              frequency_LW = tempfreq;
              if (band != BAND_LW) {
                band = BAND_LW;
                SelectBand();
              } else {
                radio.SetFreqAM(frequency_LW);
                frequency_AM = frequency_LW;
              }
            } else if (tempfreq >= FREQ_MW_LOW_EDGE_MIN_9K && tempfreq <= FREQ_MW_HIGH_EDGE_MAX_9K) {
              frequency_MW = tempfreq;
              if (band != BAND_MW) {
                band = BAND_MW;
                SelectBand();
              } else {
                radio.SetFreqAM(frequency_MW);
                frequency_AM = frequency_MW;
              }
            } else {
              frequency_SW = tempfreq;
              if (band != BAND_SW) {
                band = BAND_SW;
                SelectBand();
              } else {
                radio.SetFreqAM(frequency_SW);
                frequency_AM = frequency_SW;
              }
            }
          }

          radio.clearRDS(fullsearchrds);
          ShowFreq(0);
          AnnounceFreq();
          store = true;
        }
        externaltune = false;                                               // Also after a packet that is no command, or the band limit checks stay off
      }
    }

    if (Server.hasClient()) {
      if (RemoteClient.connected()) {
        Server.accept().stop();
      } else {
        wificonnected = true;
        RemoteClient = Server.accept();
        RemoteClient.setTimeout(100);                                       // readStringUntil() waits at most 100 ms for a line end
        RemoteClient.setNoDelay(true);  // small lines go out at once, no Nagle wait
        _tcpPending = "";
        passwordcrypt();
        TcpPrint(saltkey + "\n");
      }
    }

    if (wificonnected && !RemoteClient.connected()) {
      wificonnected = false;
      RDSSPYTCP = false;
      XDRGTKTCP = false;
    }

    if (!RDSSPYTCP && !XDRGTKTCP && RemoteClient.available()) {
      String data_str = RemoteClient.readStringUntil('\n');
      if (data_str.indexOf("?F") != -1 || data_str.indexOf("*F") != -1) {
        RDSSPYTCP = true;
        RDSSPYUSB = false;
      } else {
        if (data_str.equals(cryptedpassword)) {
          radio.setFMABandw();
          if (band != BAND_FM) {
            band = BAND_FM;
            SelectBand();
          }
          XDRGTKTCP = true;
          if (XDRGTKMuteScreen) MuteScreen(1);
          TcpPrint("o1,0\n");
          TcpPrint("G" + String(!EQset) + String(!iMSset) + "\n");
          store = true;
        } else {
          TcpPrint("a0\n");
        }
      }
    }

    if (RDSSPYTCP && RemoteClient.available()) {
      String data_str = RemoteClient.readStringUntil('\n');
      int symPos = data_str.indexOf("*F");
      if (symPos >= 5) {
        String freq = data_str.substring(0, symPos);
        freq = freq.substring(0, freq.length() - 1);
        long newfreq = freq.toInt();
        if (newfreq < (long)LowEdgeSet * 10 || newfreq > (long)HighEdgeSet * 10) return;   // Outside the FM band edges
        frequency = newfreq;
        if (scandxmode) cancelDXScan();
        radio.SetFreq(frequency);
        if (afscreen) BuildAdvancedRDS();
        radio.clearRDS(fullsearchrds);
        if (band != BAND_FM) {
          band = BAND_FM;
          SelectBand();
        }
        ShowFreq(0);
        store = true;
        RDSSpyAccept();                                                                         // RDS Spy tuned itself and resets its own data
      }
    }

    if (!RDSSPYUSB && !XDRGTKUSB && Serial.available()) {
      String data_str = Serial.readStringUntil('\n');
      if (data_str.indexOf("?F") != -1 || data_str.indexOf("*F") != -1) {
        RDSSPYUSB = true;
        RDSSPYTCP = false;
      } else if (data_str.charAt(0) == 'x') {
        radio.setFMABandw();
        if (band != BAND_FM) {
          band = BAND_FM;
          SelectBand();
        }
        Serial.print("OK\n");
        if (band == BAND_FM) Serial.print("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
        else if (band == BAND_OIRT) Serial.print("T" + String(frequency_OIRT * 10 + radio.getKHz(frequency_OIRT)) + "\n");
        else Serial.print("T" + String(frequency_AM) + "\n");
        Serial.print("G" + String(!EQset) + String(!iMSset) + "\n");
        XDRGTKUSB = true;
        if (XDRGTKMuteScreen) MuteScreen(1);
      } else if (data_str.charAt(0) == 's') {
        Serial.print("r:0\n");
        Serial.print("v:" + String(VERSION) + "\n");
        Serial.print("m:" + String(EE_PRESETS_CNT) + "\n");
        Serial.print("s:" + String(EE_PRESETS_FREQUENCY) + "\n");
        Serial.print("o:" + String(ConverterSet) + "\n");
        Serial.print("a:" + String(FREQ_LW_LOW_EDGE_MIN) + "," + String(FREQ_SW_END) + "\n");
        Serial.print("f:" + String((TEF == 205 ? 64000 : 65000)) + "," + String(108000) + "\n");

        for (byte x = 0; x < EE_PRESETS_CNT; x++) {
          Serial.print(x + 1);
          Serial.print(",");
          Serial.print(presets[x].frequency);
          if (presets[x].band == BAND_FM || presets[x].band == BAND_OIRT) Serial.print("0");
          Serial.print(",");
          Serial.print(presets[x].bw);
          Serial.print(",");
          Serial.print(presets[x].ms);
          Serial.print(",");
          Serial.print(String(presets[x].RDSPI).substring(0, 4));
          Serial.print(",");
          Serial.print(String(presets[x].RDSPS).substring(0, 8));
          Serial.print("\n");
        }
      } else if (data_str.startsWith("S")) {
        byte mempos = 0;
        byte memband = 0;
        unsigned int memfreq = 0;
        byte membw;
        byte memms;
        byte error = 0;
        data_str.remove(0, 1);
        int commaPos = data_str.indexOf(',');

        if (commaPos != -1) {
          mempos = data_str.substring(0, commaPos).toInt() - 1;

          data_str.remove(0, commaPos + 1);
          commaPos = data_str.indexOf(',');

          if (commaPos != -1) {
            memfreq = data_str.substring(0, commaPos).toInt();
            data_str.remove(0, commaPos + 1);
            commaPos = data_str.indexOf(',');

            if (commaPos != -1) {
              membw = data_str.substring(0, commaPos).toInt();
              data_str.remove(0, commaPos + 1);
              commaPos = data_str.indexOf(',');

              if (commaPos != -1) {
                memms = data_str.substring(0, commaPos).toInt();
                data_str.remove(0, commaPos + 1);
                commaPos = data_str.indexOf(',');

                if (commaPos != -1) {
                  String rdsPiStr = data_str.substring(0, commaPos);
                  char rdsPi[5] = {0};                                        // All five bytes are stored
                  rdsPiStr.toCharArray(rdsPi, sizeof(rdsPi));
                  data_str.remove(0, commaPos + 1);

                  String rdsPs = data_str;

                  if (memfreq >= FREQ_LW_LOW_EDGE_MIN && memfreq <= FREQ_LW_HIGH_EDGE_MAX) {
                    memband = BAND_LW;
                  } else if (memfreq > FREQ_LW_HIGH_EDGE_MAX && memfreq <= FREQ_MW_HIGH_EDGE_MAX_10K) {
                    memband = BAND_MW;
                  } else if (memfreq > FREQ_MW_HIGH_EDGE_MAX_10K && memfreq <= FREQ_SW_END) {
                    memband = BAND_SW;
                  } else if (ConverterSet == 0 && memfreq > FREQ_AIR_LOW_EDGE_MIN && memfreq <= FREQ_AIR_HIGH_EDGE_MAX && membw >= 1 && membw <= 4 && rdsPi[0] == '\0') {   // FM can be used here too: the other bandwidths and a PI code tell them apart
                    memband = BAND_AIR;
                    if (!AirBandAvailable()) error |= (1 << 0);
                  } else if (ConverterSet != 0 && memfreq >= FREQ_FM_OIRT_START * 10 && memfreq <= FREQ_FM_OIRT_END * 10) {
                    memband = BAND_OIRT;
                    memfreq /= 10;
                  } else if ((ConverterSet != 0 && memfreq > FREQ_FM_OIRT_START * 10) || (ConverterSet == 0 && (memfreq > FREQ_FM_OIRT_END * 10 || (memfreq >= FREQ_FM_LOW_EDGE_MIN * 10 && memfreq < FREQ_FM_OIRT_START * 10)) && memfreq <= FREQ_FM_HIGH_EDGE_MAX * 10)) {
                    memband = BAND_FM;
                    memfreq /= 10;
                  } else if (memfreq == EE_PRESETS_FREQUENCY) {
                    memband = BAND_FM;
                  } else {
                    error |= (1 << 0);
                  }

                  if (mempos == 0 && memfreq == EE_PRESETS_FREQUENCY) error |= (1 << 4);

                  if (mempos >= EE_PRESETS_CNT) error |= (1 << 1);

                  if (memband != BAND_FM && memband != BAND_OIRT) {
                    if (membw < 1 || membw > AM_FILTERS) error |= (1 << 2);
                  } else if (membw > FM_FILTERS) {
                    error |= (1 << 2);
                  }

                  if (memms > 1) error |= (1 << 3);

                  if (rdsPi[0] != '\0') {
                    for (int i = 0; i < 4; i++) {
                      char c = rdsPi[i];
                      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                        error |= (1 << 5);
                        break;
                      }
                    }
                  }

                  if (error == 0) {
                    error |= (1 << 7);
                    memorypos = mempos;
                    presets[mempos].band = memband;
                    presets[mempos].frequency = memfreq;
                    presets[mempos].bw = membw;
                    presets[mempos].ms = memms;
                    presets[mempos].demod = 255;                                // The mode of the band
                    EEPROM.writeByte(mempos + EE_PRESET_DEMOD_START, 0);

                    EEPROM.writeByte(mempos + EE_PRESETS_BAND_START, memband);
                    EEPROM.writeByte(mempos + EE_PRESET_BW_START, membw);
                    EEPROM.writeByte(mempos + EE_PRESET_MS_START, memms);
                    EEPROM.writeUInt((mempos * 4) + EE_PRESETS_FREQUENCY_START, memfreq);

                    for (int i = 0; i < 5; i++) {
                      presets[mempos].RDSPI[i] = rdsPi[i];
                      EEPROM.writeByte((mempos * 5) + i + EE_PRESETS_RDSPI_START, rdsPi[i]);
                    }

                    for (int i = 0; i < 9; i++) {
                      if (i < 8 && i < (int)rdsPs.length()) {                 // Byte 8 is the terminator
                        presets[mempos].RDSPS[i] = rdsPs.charAt(i);
                      } else {
                        presets[mempos].RDSPS[i] = '\0';
                      }
                      EEPROM.writeByte((mempos * 9) + i + EE_PRESETS_RDSPS_START, presets[mempos].RDSPS[i]);
                    }

                    EEPROM.commit();
                  }
                  Serial.print("S:" + String(error, DEC) + "\n");
                }
              }
            }
          }
        }
      } else if (data_str.startsWith("l") || data_str.startsWith("L")) {
        printLogbookCSV();
      }
    }

    if (RDSSPYUSB && Serial.available()) {
      String data_str = Serial.readStringUntil('\n');
      int symPos = data_str.indexOf("*F");
      if (symPos >= 5) {
        String freq = data_str.substring(0, symPos);
        freq = freq.substring(0, freq.length() - 1);
        long newfreq = freq.toInt();
        if (newfreq < (long)LowEdgeSet * 10 || newfreq > (long)HighEdgeSet * 10) return;   // Outside the FM band edges
        frequency = newfreq;
        if (scandxmode) cancelDXScan();
        radio.SetFreq(frequency);
        if (afscreen) BuildAdvancedRDS();
        radio.clearRDS(fullsearchrds);
        if (band != BAND_FM) {
          band = BAND_FM;
          SelectBand();
        }
        ShowFreq(0);
        store = true;
        RDSSpyAccept();                                                                         // RDS Spy tuned itself and resets its own data
      }
    }

    if (XDRGTKUSB || XDRGTKTCP) XDRGTKRoutine();
  }
}

void XDRGTKRoutine() {
  if (XDRGTKUSB) {
    while (Serial.available() > 0) {
      char c = Serial.read();
      if (buff_pos < 16 && c != '\n') {
        buff[buff_pos++] = c;
      } else {
        buff[buff_pos] = '\0';
        buff_pos = 0;
        XDRGTKdata = true;
        break;
      }
    }
  }

  if (XDRGTKTCP && RemoteClient.available() > 0) {
    while (RemoteClient.available() > 0) {
      char c = RemoteClient.read();
      if (buff_pos < 16 && c != '\n') {
        buff[buff_pos++] = c;
      } else {
        buff[buff_pos] = '\0';
        buff_pos = 0;
        XDRGTKdata = true;
        break;
      }
    }
  }

  if (XDRGTKdata) {
    switch (buff[0])
    {
      case 'A':
        int AGC;
        AGC = atol(buff + 1);
        DataPrint("A" + String(AGC) + "\n");
        switch (AGC) {
          case 0: if (band == BAND_FM || band == BAND_OIRT) radio.setAGC(92); else radio.setAMAGC(102); break;
          case 1: if (band == BAND_FM || band == BAND_OIRT) radio.setAGC(90); else radio.setAMAGC(99); break;
          case 2: if (band == BAND_FM || band == BAND_OIRT) radio.setAGC(87); else radio.setAMAGC(96); break;
          case 3: if (band == BAND_FM || band == BAND_OIRT) radio.setAGC(84); else radio.setAMAGC(94); break;
        }
        break;

      case 'B':
        byte stmo;
        stmo = atol(buff + 1);
        DataPrint("B" + String(stmo) + "\n");
        if (stmo == 0) {
          StereoToggle = false;
          if (MPXsetbyXDR) {
            radio.setAudio(false);
            MPXsetbyXDR = false;
          }
          doStereoToggle();
        } else if (stmo == 1) {
          StereoToggle = true;
          if (MPXsetbyXDR) {
            radio.setAudio(false);
            MPXsetbyXDR = false;
          }
          doStereoToggle();
        } else {
          MPXsetbyXDR = true;
          StereoToggle = false;
          doStereoToggle();
          radio.setAudio(true);
        }
        break;

      case 'C':
        if (afscreen || advancedRDS) {
          BuildDisplay();
          SelectBand();
        }
        byte scanmethod;
        scanmethod = atol(buff + 1);

        if (band < BAND_GAP) {
          stepsize = 0;
          ShowStepSize();
        }

        if (scanmethod == 1) {
          DataPrint("C1\n");
          direction = false;
          Seek(direction);
          ShowFreq(0);
        } else if (scanmethod == 2) {
          DataPrint("C2\n");
          direction = true;
          Seek(direction);
          ShowFreq(0);
        }
        DataPrint("C0\n");
        break;

      case 'D':
        byte demp;
        demp = atol(buff + 1);
        DataPrint("D" + String(demp) + "\n");
        switch (demp) {
          case 0: DeEmphasis = 1; break;
          case 1: DeEmphasis = 2; break;
          case 2: DeEmphasis = 0; break;
        }
        radio.setDeemphasis(DeEmphasis);
        break;

      case 'F':
        XDRBWset = atol(buff + 1);
        DataPrint("F" + String(XDRBWset) + "\n");
        if (XDRBWset < 0) {
          XDRBWsetold = XDRBWset;
          BWset = 0;
        } else if (XDRBWset < 16) {
          BWset = XDRBWset + 1;
          XDRBWsetold = XDRBWset;
        } else {
          XDRBWset = XDRBWsetold;
        }
        doBW();
        break;

      case 'G':
        byte offsetg;
        offsetg = atol(buff + 1);
        if (offsetg == 0) {
          iMSset = 1;
          EQset = 1;
          DataPrint("G00\n");
        } else if (offsetg == 10) {
          iMSset = 1;
          EQset = 0;
          DataPrint("G10\n");
        } else if (offsetg == 1) {
          iMSset = 0;
          EQset = 1;
          DataPrint("G01\n");
        } else if (offsetg == 11) {
          iMSset = 0;
          EQset = 0;
          DataPrint("G11\n");
        }
        updateiMS();
        updateEQ();
        break;

      case 'H':
        byte autosq_read;
        autosq_read = atol(buff + 1);
        if (autosq_read == 0) {
          autosquelch = false;
          DataPrint("H0\n");
        } else if (autosq_read == 1) {
          autosquelch = true;
          DataPrint("H1\n");
        } else {
          autosquelch = !autosquelch;
        }

        if (autosquelch) {
          DataPrint("H1\n");
          if (!screenmute) {
            tftPrint(ALEFT, "SQ:", 212, 145, ActiveColor, ActiveColorSmooth, 16);
            showAutoSquelch(1);
          }
        } else {
          DataPrint("H0\n");
          if (!screenmute) {
            if (!usesquelch) {
              tftPrint(ALEFT, "SQ:", 212, 145, BackgroundColor, BackgroundColor, 16);
              showAutoSquelch(0);
            } else {
              Squelch = -150;
            }
          }
        }
        break;

      case 'I':
        byte fmscansenstemp;
        fmscansenstemp = atol(buff + 1);
        if (fmscansenstemp > 0 && fmscansenstemp < 31) {
          fmscansens = fmscansenstemp;
          EEPROM.writeByte(EE_BYTE_FMSCANSENS, fmscansens);
          EEPROM.commit();
        }
        DataPrint("I" + String(fmscansens) + "\n");
        break;

      case 'J':
        byte scandxtemp;
        scandxtemp = atol(buff + 1);
        if (scandxtemp == 0 && scandxmode) cancelDXScan();
        if (scandxtemp == 1 && !scandxmode) startFMDXScan();
        DataPrint("J" + String(scandxtemp) + "\n");
        break;

      case 'K':
        byte scanholdtemp;
        scanholdtemp = atol(buff + 1);
        if (scanholdtemp < 31) {
          scanhold = scanholdtemp;
          EEPROM.writeByte(EE_BYTE_SCANHOLD, scanhold);
          EEPROM.commit();
        }
        DataPrint("K" + String(scanhold) + "\n");
        break;

      case 'M':
        if (scandxmode) cancelDXScan();
        byte XDRband;
        XDRband = atol(buff + 1);
        if (XDRband == 0) DataPrint("M0\n"); else DataPrint("M1\n");
        if (XDRband == 1) {
          if (band == BAND_AIR) {                                                                 // Already in AM
            DataPrint("T" + String(frequency_AM) + "\n");
            break;
          }
          if (frequency_AM > SWHighEdgeSet) frequency_AM = frequency_MW;                          // Was on the air band before FM
          if (frequency_AM >= LWLowEdgeSet && frequency_AM <= LWHighEdgeSet) {
            if (band != BAND_LW) {
              band = BAND_LW;
              SelectBand();
            }
          }
          if (frequency_AM >= MWLowEdgeSet && frequency_AM <= MWHighEdgeSet) {
            if (band != BAND_MW) {
              band = BAND_MW;
              SelectBand();
            }
          }
          if (frequency_AM >= SWLowEdgeSet && frequency_AM <= SWHighEdgeSet) {
            if (band != BAND_SW) {
              band = BAND_SW;
              SelectBand();
            }
          }
          radio.SetFreqAM(frequency_AM);
          DataPrint("M1\n");
          DataPrint("T" + String(frequency_AM) + "\n");
        } else {
          if (band != BAND_FM) {
            band = BAND_FM;
            SelectBand();
          }
          DataPrint("M0\n");
          DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
          radio.SetFreq(frequency);
          radio.clearRDS(fullsearchrds);
          RDSstatus = false;
        }
        store = true;
        break;

      case 'T':
        if (scandxmode) cancelDXScan();
        unsigned int freqtemp;
        freqtemp = atoi(buff + 1);

        if (band == BAND_FM) freqtemp -= ConverterSet * 1000;
        if (seek) seek = false;
        radio.clearRDS(fullsearchrds);

#ifdef HAS_AIR_BAND
        if (band == BAND_AIR && freqtemp >= AIRLowEdgeSet && freqtemp <= AIRHighEdgeSet) {        // On any other band this is an FM frequency
          frequency_AIR = freqtemp;
          frequency_AM = freqtemp;
          radio.SetFreqAIR(frequency_AIR);
        } else
#endif
        if (freqtemp >= LWLowEdgeSet && freqtemp <= LWHighEdgeSet) {
          frequency_LW = freqtemp;
          frequency_AM = freqtemp;
          if (afscreen || advancedRDS) {
            BuildDisplay();
            SelectBand();
          }
          if (band != BAND_LW) {
            band = BAND_LW;
            SelectBand();
            DataPrint("M1\n");
          }
          radio.SetFreqAM(frequency_LW);
        } else if (freqtemp >= MWLowEdgeSet && freqtemp <= MWHighEdgeSet) {
          frequency_AM = freqtemp;
          frequency_MW = freqtemp;
          if (afscreen || advancedRDS) {
            BuildDisplay();
            SelectBand();
          }
          if (band != BAND_MW) {
            band = BAND_MW;
            SelectBand();
            DataPrint("M1\n");
          }
          radio.SetFreqAM(frequency_MW);
        } else if (freqtemp >= SWLowEdgeSet && freqtemp <= SWHighEdgeSet) {
          frequency_SW = freqtemp;
          frequency_AM = freqtemp;
          if (afscreen || advancedRDS) {
            BuildDisplay();
            SelectBand();
          }
          if (band != BAND_SW) {
            band = BAND_SW;
            SelectBand();
            DataPrint("M1\n");
          }
          radio.SetFreqAM(frequency_SW);
        } else if (freqtemp >= LowEdgeOIRTSet * 10 && freqtemp <= HighEdgeOIRTSet * 10) {
          frequency_OIRT = freqtemp / 10;
          if (afscreen || advancedRDS) {
            BuildDisplay();
            SelectBand();
          }
          if (band != BAND_OIRT) {
            band = BAND_OIRT;
            SelectBand();
            DataPrint("M0\n");
          }
          radio.SetFreq(frequency_OIRT, freqtemp % 10);
        } else if (freqtemp >= FREQ_FM_LOW_EDGE_MIN * 10 && freqtemp <= FREQ_FM_HIGH_EDGE_MAX * 10) {
          frequency = freqtemp / 10;
          if (afscreen || advancedRDS) {
            BuildDisplay();
            SelectBand();
          }
          if (band != BAND_FM) {
            band = BAND_FM;
            SelectBand();
            DataPrint("M0\n");
          }
          radio.SetFreq(frequency, freqtemp % 10);
        }

        if (band == BAND_FM) {
          DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
        } else if (band == BAND_OIRT) {
          DataPrint("T" + String(frequency_OIRT * 10 + radio.getKHz(frequency_OIRT)) + "\n");
        } else {
          DataPrint("T" + String(frequency_AM) + "\n");
        }
        ShowFreq(0);
        RDSstatus = false;
        store = true;
        aftest = true;
        aftimer = millis();
        break;

      case 'Q':
        Squelch = atoi(buff + 1);
        if (Squelch == -1) {
          DataPrint("Q-1\n");
        } else {
          Squelch *= 10;
          DataPrint("Q");
          DataPrint(String(Squelch / 10));
          DataPrint("\n");
        }
        break;

      case 'S':
        if (scandxmode) cancelDXScan();
        if (!XDRScan) BWsetRecall = BWset;
        XDRScan = true;
        Data_Accelerator = true;

        switch (buff[1]) {
          case 'a': scanner_is_am = atol(buff + 2) <= FREQ_SW_END; scanner_start = scanner_is_am ? atol(buff + 2) : (atol(buff + 2) + 5) / 10; break;
          case 'b': scanner_end   = scanner_is_am ? atol(buff + 2) : (atol(buff + 2) + 5) / 10; break;
          case 'c': scanner_step  = scanner_is_am ? max(1L, atol(buff + 2)) : max(1L, (atol(buff + 2) + 5) / 10); break;
          case 'f':
            scanner_filter = atol(buff + 2);
            switch (scanner_filter) {
              case 0: BWset = 1; break;
              case 26: BWset = 2; break;
              case 1: BWset = 3; break;
              case 28: BWset = 4; break;
              case 29: BWset = 5; break;
              case 3: BWset = 6; break;
              case 4: BWset = 7; break;
              case 5: BWset = 8; break;
              case 7: BWset = 9; break;
              case 8: BWset = 10; break;
              case 9: BWset = 11; break;
              case 10: BWset = 12; break;
              case 11: BWset = 13; break;
              case 12: BWset = 14; break;
              case 13: BWset = 15; break;
              case 15: BWset = 16; break;
            }
            doBW();
            break;
          case 'w':
            unsigned int bwtemp;
            bwtemp = atoi(buff + 2);
            switch (bwtemp) {
              case 0: BWset = 0; break;
              case 56000: BWset = 1; break;
              case 64000: BWset = 2; break;
              case 72000: BWset = 3; break;
              case 84000: BWset = 4; break;
              case 97000: BWset = 5; break;
              case 114000: BWset = 6; break;
              case 133000: BWset = 7; break;
              case 151000: BWset = 8; break;
              case 168000: BWset = 9; break;
              case 184000: BWset = 10; break;
              case 200000: BWset = 11; break;
              case 217000: BWset = 12; break;
              case 236000: BWset = 13; break;
              case 254000: BWset = 14; break;
              case 287000: BWset = 15; break;
              case 311000: BWset = 16; break;
              case 48000: BWset = 17; break;
              case 42000: BWset = 18; break;
              case 36000: BWset = 19; break;
              case 32000: BWset = 20; break;
              case 28000: BWset = 21; break;
            }
            doBW();
            break;

          case '\0':
            radio.setMute();
            if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
            if (!screenmute) {
              tft.drawRoundRect(10, 30, 300, 170, 5, ActiveColor);
              tft.fillRoundRect(12, 32, 296, 166, 5, BackgroundColor);
              tftPrint(ACENTER, textUI(34), 160, 100, ActiveColor, ActiveColorSmooth, 28);
            }

            if (scanner_step == 0) scanner_step = 1;
            DataPrint("U");
            frequencyold = frequency;

            byte bandold = band;
            if (!scanner_is_am && bandold > BAND_GAP) {
              band = BAND_FM;
              SelectBand();
              delay(50);
            }

            for (freq_scan = scanner_start; freq_scan <= scanner_end; freq_scan += scanner_step) {
              if (scanner_is_am) {
                radio.SetFreqAM(freq_scan, true);
                delay(8);
              } else {
                radio.SetFreq(freq_scan);
                delay(5);
              }
              DataPrint(String(scanner_is_am ? freq_scan : freq_scan * 10, DEC));
              DataPrint(" = ");
              if (!scanner_is_am) radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN); else radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
              DataPrint(String((SStatus / 10) + 10, DEC));
              DataPrint(", ");
            }
            DataPrint("\n");

            if (bandold == BAND_AIR) radio.SetFreqAIR(frequency_AM);
            else if (bandold > BAND_GAP) radio.SetFreqAM(frequency_AM);
            else radio.SetFreq(frequencyold);
            band = bandold;
            BuildDisplay();
            SelectBand();
            BWset = BWsetRecall;
            doBW();
            XDRScan = false;
            if (!XDRMute) {
              radio.setUnMute();
              if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
              radio.setVolume(VolSet);
            }
            break;
        }
        Data_Accelerator = false;
        break;

      case 'W':
        unsigned int bwtemp;
        bwtemp = atoi(buff + 1);
        switch (bwtemp) {
          case 0: BWset = 0; break;
          case 56000: BWset = 1; break;
          case 64000: BWset = 2; break;
          case 72000: BWset = 3; break;
          case 84000: BWset = 4; break;
          case 97000: BWset = 5; break;
          case 114000: BWset = 6; break;
          case 133000: BWset = 7; break;
          case 151000: BWset = 8; break;
          case 168000: BWset = 9; break;
          case 184000: BWset = 10; break;
          case 200000: BWset = 11; break;
          case 217000: BWset = 12; break;
          case 236000: BWset = 13; break;
          case 254000: BWset = 14; break;
          case 287000: BWset = 15; break;
          case 311000: BWset = 16; break;
          case 48000: BWset = 17; break;
          case 42000: BWset = 18; break;
          case 36000: BWset = 19; break;
          case 32000: BWset = 20; break;
          case 28000: BWset = 21; break;
        }
        doBW();
        DataPrint("W" + String(bwtemp) + "\n");
        break;

      case 'Y':
        int xdrvol;
        xdrvol = atoi(buff + 1);
        if (xdrvol == 0) {
          VolSet = 0;
          radio.setMute();
          if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
          XDRMute = true;
          SQ = true;
        } else {
          radio.setUnMute();
          if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
          // VolSet is the volume in dB that the menu shows and stores: keep it equal to the level applied
          VolSet = (xdrvol - 40) / 10;
          if (VolSet > VOL_MAX) VolSet = VOL_MAX;
          if (VolSet < VOL_MIN) VolSet = VOL_MIN;
          radio.setVolume(VolSet);
          XDRMute = false;
        }
        DataPrint("Y" + String(xdrvol) + "\n");
        break;

      case 'x':
        DataPrint("OK\n");
        if (band == BAND_FM) {
          DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
        } else if (band == BAND_OIRT) {
          DataPrint("T" + String(frequency_OIRT * 10 + radio.getKHz(frequency_OIRT)) + "\n");
        } else {
          DataPrint("T" + String(frequency_AM) + "\n");
        }
        if (StereoToggle) DataPrint("B0\n"); else DataPrint("B1\n");
        if (XDRGTKMuteScreen) MuteScreen(1);
        break;

      case 'X':
        XDRGTKTCP = false;
        XDRGTKUSB = false;
        store = true;
        XDRMute = false;
        radio.setUnMute();
        if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
        VolSet = EEPROM.readByte(EE_BYTE_VOLSET);
        LowLevelSet = EEPROM.readByte(EE_BYTE_LOWLEVELSET);
        softmuteam = EEPROM.readByte(EE_BYTE_SOFTMUTEAM);
        softmutefm = EEPROM.readByte(EE_BYTE_SOFTMUTEFM);
        radio.setVolume(VolSet);
        radio.setSoftmuteFM(softmutefm);
        radio.setSoftmuteAM(softmuteam);
        {                                                                 // Restore what the client may have changed without persisting it
          if (MPXsetbyXDR) {
            radio.setAudio(false);
            MPXsetbyXDR = false;
          }
          bool storedstereo = EEPROM.readByte(EE_BYTE_STEREO);
          if (StereoToggle != storedstereo) {
            StereoToggle = !storedstereo;                                 // doStereoToggle() flips it to the stored value
            doStereoToggle();
          }
          if (tunemode == TUNE_MAN) stepsize = EEPROM.readByte(EE_BYTE_STEPSIZE); else stepsize = 0;
          if (!screenmute) ShowStepSize();
          radio.setDeemphasis(fmdeemphasis);
          if (band < BAND_GAP) radio.setAGC(fmagc); else radio.setAMAGC(amagc);
          BWsetFM = EEPROM.readByte(EE_BYTE_BWSET_FM);
          BWLoad();
          BWset = band < BAND_GAP ? BWsetFM : BWsetOfBand();
          doBW();
        }
        if (!usesquelch) radio.setUnMute();
        if (XDRGTKMuteScreen) MuteScreen(0);
        break;

      case 'Z':
        byte ANT;
        ANT = atol(buff + 1);
        switch (ANT) {
          case 0:
            if (band == BAND_FM || band == BAND_OIRT) radio.setCoax(2); else radio.setCoax(0);
            break;

          case 1:
            if (band == BAND_FM || band == BAND_OIRT) radio.setCoax(3); else radio.setCoax(1);
            break;

          case 2:
            // Antenna C
            break;

          case 3:
            // Antenna D
            break;
        }
        DataPrint("Z" + String(ANT) + "\n");
        break;
    }
    XDRGTKdata = false;
  }

  if (millis() >= signalstatustimer + 66) {
    if (band > BAND_GAP) {
      DataPrint("Sm");
    } else {
      if (!StereoToggle) {
        DataPrint("SM");
      } else if (Stereostatus) {
        DataPrint("Ss");
      } else {
        DataPrint("Sm");
      }
    }

    DataPrint(String(((SStatus * 100) + 10875) / 1000) + "." + String(((SStatus * 100) + 10875) / 100 % 10) + "," + String(WAM / 10) + "," + String(USN / 10) + "," + String(BW) + "\n\n");
    signalstatustimer = millis();
  }
}

void passwordcrypt() {
  int generated = 0;
  while (generated < 16)
  {
    byte randomValue = random(0, 26);
    char letter = randomValue + 'a';
    saltkey.setCharAt(generated, letter);
    generated ++;
  }
  salt = saltkey + XDRGTK_key;
  cryptedpassword = String(sha1(salt));
}

// Wi-Fi connection state machine, never blocks
static uint8_t  _wifiConnState   = 0;  // 0=idle, 1=connecting
static unsigned long _wifiConnMs = 0;
static uint8_t  _wifiConnRetry   = 0;
static bool     _wifiHandlersSet = false;
static bool     _ntpInitPending  = false;
static const uint8_t  WIFI_MAX_RETRIES       = 3;
static const unsigned long WIFI_TIMEOUT_MS   = 10000;  // 10s per attempt
static const unsigned long WIFI_RECONNECT_MS = 30000;  // 30s between reconnect cycles

static void wifiStartServices() {
  Server.begin();
  Udp.begin(9031);
  if (!_wifiHandlersSet) {
    webserver.on("/", handleRoot);
    webserver.on("/downloadCSV", HTTP_GET, handleDownloadCSV);
    webserver.on("/logo.png", handleLogo);
    _wifiHandlersSet = true;
  }
  webserver.begin();
  MDNS.begin(hostname);
  _ntpInitPending = true;
  remoteip = IPAddress(WiFi.localIP()[0], WiFi.localIP()[1], WiFi.localIP()[2], subnetclient);
  _wifiServicesUp = true;
  if (menu && menupage == CONNECTIVITY) BuildMenu();
}

static void wifiStopServices() {
  _wifiServicesUp = false;
  MDNS.end();
  Server.end();
  webserver.stop();
  Udp.stop();
}

void tryWiFi() {
  ResetBatteryIndicator();                                                                      // The corner shows Wi-Fi or the battery
  if (!wifi) {
    _wifiConnState = 0;
    if (_wifiServicesUp) wifiStopServices();
    WiFi.mode(WIFI_OFF);
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    _wifiConnState = 0;
    if (!_wifiServicesUp) wifiStartServices();
    return;
  }

  WiFi.setHostname(hostname);
  WiFi.mode(WIFI_STA);
  setWiFiCountryWorldwide();
  if (wifiStaticIP) {
    WiFi.config(IPAddress(wifiIP), IPAddress(wifiGateway), IPAddress(wifiSubnet), IPAddress(wifiGateway));
  } else {
    WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));
  }
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  WiFi.enableIPv6();
#endif
  WiFi.begin();
  _wifiConnState  = 1;
  _wifiConnMs     = millis();
  _wifiConnRetry  = 0;
  _wifiServicesUp = false;
}

void wifiPoll() {
  if (_ntpInitPending) {
    _ntpInitPending = false;
    NTPupdate();
  }

  if (!wifi) return;

  if (_wifiConnState == 1) {
    if (WiFi.status() == WL_CONNECTED) {
      _wifiConnState = 0;
      wifiStartServices();
      return;
    }

    if (millis() - _wifiConnMs >= WIFI_TIMEOUT_MS) {
      _wifiConnRetry++;
      if (_wifiConnRetry < WIFI_MAX_RETRIES) {
        WiFi.begin();
        _wifiConnMs = millis();
      } else {
        _wifiConnState = 0;
        _wifiConnMs = millis();  // start of the wait before the next round
      }
    }
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (!_wifiServicesUp) wifiStartServices();
    return;
  }

  if (_wifiServicesUp) wifiStopServices();

  if (millis() - _wifiConnMs >= WIFI_RECONNECT_MS) {
    WiFi.mode(WIFI_STA);
    setWiFiCountryWorldwide();
    WiFi.begin();
    _wifiConnState = 1;
    _wifiConnMs    = millis();
    _wifiConnRetry = 0;
  }
}