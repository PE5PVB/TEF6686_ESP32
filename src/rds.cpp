#include "rds.h"
#include "spectrum.h"
#include "Tuner_Interface.h"
#include "audiocues.h"
#include "constants.h"
#include "rtc_rx8010.h"
#include "icons.h"
extern void drawIcon(int x, int y, const uint8_t *mask, int w, int h, int color);
#include <TimeLib.h>

String HexStringold;
float smoothBER = 0;

int RadiotextWidth, PSLongWidth, AIDWidth, afstringWidth, eonstringWidth, rtplusstringWidth, lengths[7];
String afstringold, eonstringold, rtplusstringold, stationNameLongOld, AIDStringold;
bool rtABold;
bool psCharErrorOld[8];
bool pisquelchblockold;
bool eontaactiveold;

void ShowAdvancedRDS() {
  if (!dropout) {
    if (radio.rds.rdsAerror) tft.fillCircle(86, 41, 5, SignificantColor); else tft.fillCircle(86, 41, 5, InsignificantColor);
    if (radio.rds.rdsBerror) tft.fillCircle(124, 41, 5, SignificantColor); else tft.fillCircle(124, 41, 5, InsignificantColor);
    if (radio.rds.rdsCerror) tft.fillCircle(162, 41, 5, SignificantColor); else tft.fillCircle(162, 41, 5, InsignificantColor);
    if (radio.rds.rdsDerror) tft.fillCircle(200, 41, 5, SignificantColor); else tft.fillCircle(200, 41, 5, InsignificantColor);
  }

  if (radio.rds.hasDynamicPTY != dynamicPTYold) {
    if (radio.rds.hasDynamicPTY) tft.fillCircle(310, 137, 5, InsignificantColor); else tft.fillCircle(310, 137, 5, SignificantColor);
    dynamicPTYold = radio.rds.hasDynamicPTY;
  }

  if (radio.rds.hasArtificialhead != artheadold) {
    if (radio.rds.hasArtificialhead) tft.fillCircle(310, 153, 5, InsignificantColor); else tft.fillCircle(310, 153, 5, SignificantColor);
    artheadold = radio.rds.hasArtificialhead;
  }

  if (radio.rds.hasCompressed != compressedold) {
    if (radio.rds.hasCompressed) tft.fillCircle(310, 168, 5, InsignificantColor); else tft.fillCircle(310, 168, 5, SignificantColor);
    compressedold = radio.rds.hasCompressed;
  }

  if (radio.rds.hasStereo != rdsstereoold) {
    if (radio.rds.hasStereo) tft.fillCircle(310, 183, 5, InsignificantColor); else tft.fillCircle(310, 183, 5, SignificantColor);
    rdsstereoold = radio.rds.hasStereo;
  }

  if (ptynold != radio.rds.PTYN || rdsreset) {
    if (!screenmute) {
      if (ptynold != "PTYN N/A" || radio.rds.hasPTYN) {
        tftPrint(ALEFT, "PTYN N/A", 216, 109, BackgroundColor, BackgroundColor, 16);
        tftPrint(ALEFT, ptynold, 216, 109, BackgroundColor, BackgroundColor, 16);
      }
      if (!radio.rds.hasPTYN) radio.rds.PTYN = "PTYN N/A";
      tftPrint(ALEFT, String(radio.rds.PTYN), 216, 109, RDSColor, RDSColorSmooth, 16);
      ptynold = radio.rds.PTYN;
    }
  }

  if (licold != radio.rds.LIC || rdsreset) {
    if (!screenmute) {
      if (radio.rds.hasLIC) LICString = (radio.rds.LICtext.length() == 0 ? textUI(73) : radio.rds.LICtext); else LICString = "N/A";
      if (LICString != LIColdString) {
        tftPrint(ALEFT, "N/A", 242, 208, BackgroundColor, BackgroundColor, 16);
        tftPrint(ALEFT, LIColdString, 242, 208, BackgroundColor, BackgroundColor, 16);
      }
      tftPrint(ALEFT, LICString, 242, 208, RDSColor, RDSColorSmooth, 16);
      LIColdString = LICString;
      licold = radio.rds.LIC;
    }
  }

  String pinstring = String(radio.rds.pinDay) + " " + String(radio.rds.pinHour) + ":" + (radio.rds.pinMin < 10 ? "0" : "") + String(radio.rds.pinMin);
  if (pinstringold != pinstring) {
    if (!screenmute)  {
      tftPrint(ALEFT, "N/A", 242, 223, BackgroundColor, BackgroundColor, 16);
      tftPrint(ALEFT, pinstringold, 242, 223, BackgroundColor, BackgroundColor, 16);

      if (radio.rds.hasPIN) tftPrint(ALEFT, pinstring, 242, 223, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "N/A", 242, 223, RDSColor, RDSColorSmooth, 16);
      pinstringold = pinstring;
    }
  }

  String afstring;
  if (radio.rds.hasAF && radio.af_counter > 0) for (byte i = 0; i < radio.af_counter; i++) afstring += String(radio.af[i].frequency / 100) + "." + String((radio.af[i].frequency % 100) / 10) + (i == radio.af_counter - 1 ? "        " : " | "); else afstring = textUI(87);
  if (hasafold != radio.rds.hasAF) {
    if (!screenmute) {
      if (radio.rds.hasAF) tftPrint(ALEFT, "AF", 50, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "AF", 50, 51, GreyoutColor, BackgroundColor, 16);
    }
    hasafold = radio.rds.hasAF;
  }

  if (afstring != afstringold) {
    afstringWidth = RDSSprite.textWidth(afstring);
    afstringold = afstring;
  }

  if (RDSSprite.textWidth(radio.trimTrailingSpaces(afstring)) < 165) {
    xPos2 = 0;
    RDSSprite.fillSprite(BackgroundColor);
    if (RDSstatus) RDSSprite.setTextColor(RDSColor, RDSColorSmooth, false); else RDSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
    RDSSprite.drawString(afstring, xPos2, 2);
    RDSSprite.pushSprite(35, 197);
  } else {
    if (millis() - afticker >= 5) {
      if (xPos2 < -afstringWidth) xPos2 = 0;
      if (xPos2 == 0) {
        if (millis() - aftickerhold >= 2000) {
          xPos2 --;
          aftickerhold = millis();
        }
      } else {
        xPos2 --;
        aftickerhold = millis();
      }
      RDSSprite.fillSprite(BackgroundColor);
      if (RDSstatus) RDSSprite.setTextColor(RDSColor, RDSColorSmooth, false); else RDSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
      RDSSprite.drawString(afstring, xPos2, 2);
      RDSSprite.drawString(afstring, xPos2 + afstringWidth, 2);
      RDSSprite.pushSprite(35, 197);
      afticker = millis();
    }
  }

  String eonstring;
  if (radio.eon_counter > 0) for (byte i = 0; i < radio.eon_counter; i++) eonstring += String(radio.eon[i].picode) + (radio.eon[i].ps.length() > 0 ? String(": " + String(radio.eon[i].ps)) : "") + (radio.eon[i].mappedfreq > 0 ? String(" " + String(radio.eon[i].mappedfreq / 100) + "." + String((radio.eon[i].mappedfreq % 100) / 10))  : "") + (radio.eon[i].mappedfreq2 > 0 ? String(" / " + String(radio.eon[i].mappedfreq2 / 100) + "." + String((radio.eon[i].mappedfreq2 % 100) / 10))  : "") + (radio.eon[i].mappedfreq3 > 0 ? String(" /  " + String(radio.eon[i].mappedfreq3 / 100) + "." + String((radio.eon[i].mappedfreq3 % 100) / 10))  : "") + (i == radio.eon_counter - 1 ? "        " : " | "); else eonstring = textUI(88);
  if (haseonold != radio.rds.hasEON || eontaactiveold != eontaactive) {
    if (!screenmute)  {
      if (eontaactive) tftPrint(ALEFT, "EON", 153, 51, ActiveColor, ActiveColorSmooth, 16);     // Tuned to another network for its announcement
      else if (radio.eon_counter > 0) tftPrint(ALEFT, "EON", 153, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "EON", 153, 51, GreyoutColor, BackgroundColor, 16);
    }
    haseonold = radio.rds.hasEON;
    eontaactiveold = eontaactive;
  }

  if (eonstring != eonstringold) {
    eonstringWidth = RDSSprite.textWidth(eonstring);
    eonstringold = eonstring;
  }

  if (eonstringWidth < 165) {
    xPos3 = 0;
    RDSSprite.fillSprite(BackgroundColor);
    if (RDSstatus) RDSSprite.setTextColor(RDSColor, RDSColorSmooth, false); else RDSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
    RDSSprite.drawString(eonstring, xPos3, 2);
    RDSSprite.pushSprite(35, 172);
  } else {
    if (millis() - eonticker >= 5) {
      if (xPos3 < -eonstringWidth) xPos3 = 0;
      if (xPos3 == 0) {
        if (millis() - eontickerhold >= 2000) {
          xPos3 --;
          eontickerhold = millis();
        }
      } else {
        xPos3 --;
        eontickerhold = millis();
      }
      RDSSprite.fillSprite(BackgroundColor);
      if (RDSstatus) RDSSprite.setTextColor(RDSColor, RDSColorSmooth, false); else RDSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
      RDSSprite.drawString(eonstring, xPos3, 2);
      RDSSprite.drawString(eonstring, xPos3 + eonstringWidth, 2);
      RDSSprite.pushSprite(35, 172);
      eonticker = millis();
    }
  }

  String rtplusstring;
  if (radio.rds.hasRDSplus) rtplusstring = (radio.rds.rdsplusTag1 != 169 ? String(textUI(radio.rds.rdsplusTag1)) + ": " + String(radio.rds.RTContent1) : "") + (radio.rds.rdsplusTag2 != 169 ? " - " + String(textUI(radio.rds.rdsplusTag2)) + ": " + String(radio.rds.RTContent2) : "") + "        "; else rtplusstring = textUI(89);
  if (hasrtplusold != radio.rds.hasRDSplus) {
    if (!screenmute) {
      if (radio.rds.hasRDSplus) tftPrint(ALEFT, "RT+", 123, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "RT+", 123, 51, GreyoutColor, BackgroundColor, 16);
    }
    hasrtplusold = radio.rds.hasRDSplus;
  }

  if (rtplusstring != rtplusstringold) {
    rtplusstringWidth = RDSSprite.textWidth(rtplusstring);
    rtplusstringold = rtplusstring;
  }

  if (rtplusstringWidth < 165) {
    xPos4 = 0;
    RDSSprite.fillSprite(BackgroundColor);
    if (RDSstatus) RDSSprite.setTextColor(RDSColor, RDSColorSmooth, false); else RDSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
    RDSSprite.drawString(rtplusstring, xPos4, 2);
    RDSSprite.pushSprite(35, 146);
  } else {
    if (millis() - rtplusticker >= 5) {
      if (xPos4 < -rtplusstringWidth) xPos4 = 0;
      if (xPos4 == 0) {
        if (millis() - rtplustickerhold >= 2000) {
          xPos4 --;
          rtplustickerhold = millis();
        }
      } else {
        xPos4 --;
        rtplustickerhold = millis();
      }
      RDSSprite.fillSprite(BackgroundColor);
      if (RDSstatus) RDSSprite.setTextColor(RDSColor, RDSColorSmooth, false); else RDSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
      RDSSprite.drawString(rtplusstring, xPos4, 2);
      RDSSprite.drawString(rtplusstring, xPos4 + rtplusstringWidth, 2);
      RDSSprite.pushSprite(35, 146);
      rtplusticker = millis();
    }
  }

  if (TPold != radio.rds.hasTP) {
    if (!screenmute) {
      if (radio.rds.hasTP) tftPrint(ALEFT, "TP", 2, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "TP", 2, 51, GreyoutColor, BackgroundColor, 16);
    }
    TPold = radio.rds.hasTP;
  }

  if (TAold != radio.rds.hasTA) {
    if (!screenmute) {
      if (radio.rds.hasTA) tftPrint(ALEFT, "TA", 24, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "TA", 24, 51, GreyoutColor, BackgroundColor, 16);
    }
    TAold = radio.rds.hasTA;
  }

  if (afmethodBold != radio.afmethodB || rdsreset) {
    if (!screenmute) {
      if (radio.afmethodB) tftPrint(ALEFT, "-B", 68, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "-B", 68, 51, GreyoutColor, BackgroundColor, 16);
    }
    afmethodBold = radio.afmethodB;
  }

  if (MSold != radio.rds.MS) {
    if (!screenmute) {
      switch (radio.rds.MS) {
        case 0:
          tftPrint(ALEFT, "M", 196, 51, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "S", 185, 51, GreyoutColor, BackgroundColor, 16);
          break;

        case 1:
          tftPrint(ALEFT, "M", 196, 51, RDSColor, RDSColorSmooth, 16);
          tftPrint(ALEFT, "S", 185, 51, GreyoutColor, BackgroundColor, 16);
          break;

        case 2:
          tftPrint(ALEFT, "M", 196, 51, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "S", 185, 51, RDSColor, RDSColorSmooth, 16);
          break;
      }
    }
    MSold = radio.rds.MS;
  }

  if (rdsblockold != radio.rdsblock) {
    if (rdsblockold < 33) tft.fillCircle((6 * rdsblockold) + 10, 133, 2, SignificantColor);
    if (radio.rdsblock < 33) tft.fillCircle((6 * radio.rdsblock) + 10, 133, 2, InsignificantColor);
    rdsblockold = radio.rdsblock;
  }

  if (hastmcold != radio.rds.hasTMC) {
    if (!screenmute) {
      if (radio.rds.hasTMC) tftPrint(ALEFT, "TMC", 88, 51, RDSColor, RDSColorSmooth, 16); else tftPrint(ALEFT, "TMC", 88, 51, GreyoutColor, BackgroundColor, 16);
    }
    hastmcold = radio.rds.hasTMC;
  }

  // rdsreset is cleared by ShowErrors(), which GetData() calls after this function
}

void doAF() {
  if (radio.af_counter != af_counterold && radio.rds.hasAF) {
    if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";AF=");

      byte afsent = 0;
      for (byte af_scan = 0; af_scan < radio.af_counter && afsent < 25; af_scan++) {
        int afcode = ((int)radio.af[af_scan].frequency - 8750) / 10;        // AF code 1..204 = 87.6..107.9 MHz
        if (afcode < 1 || afcode > 204) continue;
        if (afcode < 0x10) Udp.print("0");
        Udp.print(String(afcode, HEX));
        afsent++;
      }

      for (int i = afsent; i < 25; i++) Udp.print("00");
      Udp.endPacket();
    }
    af_counterold = radio.af_counter;
  }
}

void showECC() {
  if (ECCold != radio.rds.ECC) {
    if (advancedRDS) {
      if (!screenmute) {
        if (radio.rds.hasECC) ECCString = (radio.rds.ECCtext.length() == 0 ? textUI(73) : radio.rds.ECCtext); else ECCString = "N/A";
        if (ECCString != ECColdString) {
          tftPrint(ALEFT, "N/A", 242, 193, BackgroundColor, BackgroundColor, 16);
          tftPrint(ALEFT, ECColdString, 242, 193, BackgroundColor, BackgroundColor, 16);
        }
        tftPrint(ALEFT, ECCString, 242, 193, RDSColor, RDSColorSmooth, 16);
      }
      ECColdString = ECCString;
    }

    if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";ECC=");
      if (radio.rds.ECC < 0x10) Udp.print("0");
      Udp.print(String(radio.rds.ECC, HEX));
      Udp.endPacket();
    }
    ECCold = radio.rds.ECC;
  }
}

// PI or PTY was drawn in the dropout colour while no RDS came in, but not in a dropout. That happens after a band
// change, when the screen starts without one; the recovery below must then draw them again in the normal colour
static bool dimmedOutsideDropout = false;

void readRds() {
  if (band >= BAND_GAP) return;

  radio.readRDS(showrdserrors);
  RDSstatus = radio.rds.hasRDS;
  ShowRDSLogo(RDSstatus);

  if (!screenmute && !afscreen) {
    if (!RDSstatus) {
      // A memory channel carries its stored PI in correctPI before anything is received; the
      // dropout must start for it as well, or the memory search by PI never runs (issue #990).
      if ((radio.rds.piLocked || radio.rds.correctPI != 0) && !dropout) {
        if (!rdsstatscreen) {
          if (radio.rds.region == 0) {
            tftPrint(ACENTER, PIold, 275, advancedRDS ? 77 : 189,
                     RDSDropoutColor, RDSDropoutColorSmooth, 28);
          } else {
            tftPrint(ALEFT, PIold, 240, advancedRDS ? 72 : 184,
                     RDSDropoutColor, RDSDropoutColorSmooth, 16);
            tftPrint(ALEFT, stationIDold, 240, advancedRDS ? 89 : 201,
                     RDSDropoutColor, RDSDropoutColorSmooth, 16);
            tftPrint( 1, stationStateold, 318, advancedRDS ? 89 : 201,
                      RDSDropoutColor, RDSDropoutColorSmooth, 16);
          }

          if (!radio.rds.hasLongPS) {
            PSSprite.fillSprite(BackgroundColor);
            PSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
            PSSprite.drawString(PSold, 0, 4);
            PSSprite.pushSprite(36, advancedRDS ? 72 : 185);
          }

          if (!SpectrumCovers()) tftPrint(ALEFT, PTYold, 34, advancedRDS ? 109 : 163,
                   RDSDropoutColor, RDSDropoutColorSmooth, 16);

        }

        if (rdsstatscreen && berPercentold != 100) {
          tftReplace(ARIGHT, String(berPercentold) + "%", "100%",
                     318, 34, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
          berPercentold = 100;
        }

        if (advancedRDS || rdsstatscreen) {
          tft.fillCircle( 86, 41, 5, SignificantColor);
          tft.fillCircle(124, 41, 5, SignificantColor);
          tft.fillCircle(162, 41, 5, SignificantColor);
          tft.fillCircle(200, 41, 5, SignificantColor);
        }
        dropout = true;
      }
    } else {
      if (dropout || memreset || dimmedOutsideDropout) {
        if (!rdsstatscreen) {
          if (radio.rds.region == 0) {
            tftPrint(ACENTER, PIold, 275, advancedRDS ? 77 : 189,
                     RDSColor, RDSColorSmooth, 28);
          } else {
            tftPrint(ALEFT, PIold, 240, advancedRDS ? 72 : 184,
                     RDSColor, RDSColorSmooth, 16);
            tftPrint(ALEFT, stationIDold, 240, advancedRDS ? 89 : 201,
                     RDSColor, RDSColorSmooth, 16);
            tftPrint( 1, stationStateold, 318, advancedRDS ? 89 : 201,
                      advancedRDS ? RDSColor : RDSDropoutColor,
                      advancedRDS ? RDSColorSmooth : RDSDropoutColorSmooth, 16);
          }

          if (!radio.rds.hasLongPS) {
            PSSprite.fillSprite(BackgroundColor);
            bool psHasCharError = false;
            for (uint8_t i = 0; i < 8; i++) if (psCharErrorOld[i]) { psHasCharError = true; break; }
            if (psHasCharError && radio.ps_process) {
              for (uint8_t i = 0; i < 8; i++) {
                PSSprite.setTextColor(psCharErrorOld[i] ? RDSDropoutColor : RDSColor,
                                      RDSColorSmooth, false);
                PSSprite.drawString(radio.rds.stationName.substring(i, i + 1),
                                    i == 0 ? 0 : lengths[i - 1], 4);
              }
            } else {
              PSSprite.setTextColor(RDSColor, RDSColorSmooth, false);
              PSSprite.drawString(PSold, 0, 4);
            }
            PSSprite.pushSprite(36, advancedRDS ? 72 : 185);
          }

          if (!SpectrumCovers()) tftPrint(ALEFT, PTYold, 34, advancedRDS ? 109 : 163,
                   RDSColor, RDSColorSmooth, 16);

          if (!advancedRDS) {
            tft.fillCircle(314, 223, 2, GreyoutColor);
            tft.fillCircle(314, 234, 2, GreyoutColor);
          } else {
            tft.fillCircle(203, 223, 2, GreyoutColor);
            tft.fillCircle(203, 234, 2, GreyoutColor);
          }
        }
        dropout = false;
        memreset = false;
        dimmedOutsideDropout = false;
      }
    }
  }

  if (radio.rds.hasCompleteGroup && (!radio.rds.rdsAerror || !radio.rds.rdsBerror || !radio.rds.rdsCerror || !radio.rds.rdsDerror)) {
    char hexbuf[5];

    if (RDSSPYUSB || RDSSPYTCP) {
      RDSSPYRDS = F("G:\r\n");
      uint16_t blocks[4] = {radio.rds.rdsA, radio.rds.rdsB,
                            radio.rds.rdsC, radio.rds.rdsD
                           };
      bool errors[4] = {radio.rds.rdsAerror, radio.rds.rdsBerror,
                        radio.rds.rdsCerror, radio.rds.rdsDerror
                       };

      for (uint8_t i = 0; i < 4; i++) {
        if (errors[i]) {
          RDSSPYRDS += F("----");
        } else {
          sprintf(hexbuf, "%04X", blocks[i]);
          RDSSPYRDS += hexbuf;
        }
      }
      RDSSPYRDS += F("\r\n\r\n");

      if (RDSSPYUSB) Serial.print(RDSSPYRDS);
      if (RDSSPYTCP) TcpPrint(RDSSPYRDS);
    }

    if (XDRGTKUSB || XDRGTKTCP) {
      XDRGTKRDS = F("R");
      sprintf(hexbuf, "%04X", radio.rds.rdsB); XDRGTKRDS += hexbuf;
      sprintf(hexbuf, "%04X", radio.rds.rdsC); XDRGTKRDS += hexbuf;
      sprintf(hexbuf, "%04X", radio.rds.rdsD); XDRGTKRDS += hexbuf;

      uint8_t erroutput = 0;                                                  // Error levels of blocks B, C and D in the order XDR-GTK expects
      erroutput |= ((radio.rds.rdsErr >> 8) & 0b00110000) >> 4;
      erroutput |= ((radio.rds.rdsErr >> 8) & 0b00001100);
      erroutput |= ((radio.rds.rdsErr >> 8) & 0b00000011) << 4;

      sprintf(hexbuf, "%X%X", (erroutput >> 4) & 0xF, erroutput & 0xF);
      XDRGTKRDS += hexbuf;
      XDRGTKRDS += '\n';

      if (XDRGTKRDS != XDRGTKRDSold) {
        uint8_t piError = radio.rds.rdsErr >> 14;
        if (piError < 3 && radio.rds.piLocked) {                              // Skip while TEF6686::processRDSGroup() is still feeding piBuffer itself (pre-lock), to avoid double-counting the same sample
          uint8_t piState = radio.rds.piBuffer.add(radio.rds.rdsA, piError);
          if (piState != RdsPiBuffer::STATE_INVALID) {
            DataPrint(F("P"));
            sprintf(hexbuf, "%04X", radio.rds.rdsA);
            DataPrint(hexbuf);
            while (piState--) DataPrint(F("?"));
            DataPrint(F("\n"));
          }
        }
        XDRGTKRDSold = XDRGTKRDS;
        DataPrint(XDRGTKRDS);
      }
    }
    radio.rds.hasCompleteGroup = false;                                       // Consumed; readRDS() only sets it again when a new group arrives
  }
}

void ShowErrors() {
  uint8_t calc = 4;
  if (RDSstatus && !rdsreset) {
    if (!radio.rds.rdsAerror) calc--;
    if (!radio.rds.rdsBerror) calc--;
    if (!radio.rds.rdsCerror) calc--;
    if (!radio.rds.rdsDerror) calc--;

    SAvg3 = (((SAvg3 * 9) + 5) / 10) + calc;
    calc = SAvg3 / 10;
  }

  rdsreset = false;

  if (calc != rdsqualityold || BWreset) {
    switch (calc) {
      case 0:
        tft.fillRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, RDSBarInsignificantColor);
        tft.fillRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, RDSBarInsignificantColor);
        tft.fillRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, RDSBarInsignificantColor);
        tft.fillRoundRect(187, (advancedRDS ? 92 : 204), 4, 8, 2, RDSBarInsignificantColor);
        break;

      case 1:
        tft.fillRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, BackgroundColor);
        tft.drawRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, GreyoutColor);

        tft.fillRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, RDSBarInsignificantColor);
        tft.fillRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, RDSBarInsignificantColor);
        tft.fillRoundRect(187, (advancedRDS ? 92 : 204), 4, 8, 2, RDSBarInsignificantColor);
        break;

      case 2:
        tft.fillRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, BackgroundColor);
        tft.drawRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, GreyoutColor);

        tft.fillRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, BackgroundColor);
        tft.drawRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, GreyoutColor);

        tft.fillRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, RDSBarSignificantColor);
        tft.fillRoundRect(187, (advancedRDS ? 92 : 204), 4, 8, 2, RDSBarSignificantColor);
        break;

      case 3:
        tft.fillRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, BackgroundColor);
        tft.drawRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, GreyoutColor);

        tft.fillRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, BackgroundColor);
        tft.drawRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, GreyoutColor);

        tft.fillRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, BackgroundColor);
        tft.drawRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, GreyoutColor);

        tft.fillRoundRect(187, (advancedRDS ? 92 : 204), 4, 8, 2, RDSBarSignificantColor);
        break;

      case 4:
        tft.fillRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, BackgroundColor);
        tft.drawRoundRect(205, (advancedRDS ? 74 : 186), 4, 26, 2, GreyoutColor);

        tft.fillRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, BackgroundColor);
        tft.drawRoundRect(199, (advancedRDS ? 80 : 192), 4, 20, 2, GreyoutColor);

        tft.fillRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, BackgroundColor);
        tft.drawRoundRect(193, (advancedRDS ? 86 : 198), 4, 14, 2, GreyoutColor);

        tft.fillRoundRect(187, (advancedRDS ? 92 : 204), 4, 8, 2, BackgroundColor);
        tft.drawRoundRect(187, (advancedRDS ? 92 : 204), 4, 8, 2, GreyoutColor);
        break;
    }
    rdsqualityold = calc;
  }
}

void showPI() {
  if (pisquelchblock != pisquelchblockold || (radio.rds.region != 0 && (String(radio.rds.picode) != PIold || radio.rds.stationIDtext != stationIDold || radio.rds.stationStatetext != stationStateold)) || (radio.rds.region == 0 && String(radio.rds.picode) != PIold)) {
    if (!rdsstatscreen && !afscreen && !radio.rds.rdsAerror && !radio.rds.rdsBerror && !radio.rds.rdsCerror && !radio.rds.rdsDerror && radio.rds.piLocked && radio.rds.rdsA != radio.rds.correctPI && PIold.length() > 1) {
      radio.clearRDS(fullsearchrds);
      RDSSpyReset();
    }

    if (!screenmute) {
      if (!RDSstatus && !dropout) dimmedOutsideDropout = true;
      if (advancedRDS) {
        if (radio.rds.region == 0) {
          if (!RDSstatus || pisquelchblock) {
            tftReplace(ACENTER, PIold, radio.rds.picode, 275, 77, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 28);
          } else {
            tftReplace(ACENTER, PIold, radio.rds.picode, 275, 77, RDSColor, RDSColorSmooth, BackgroundColor, 28);
          }
        } else {
          if (!RDSstatus || pisquelchblock) {
            if (pisquelchblock != pisquelchblockold || String(radio.rds.picode) != PIold) tftReplace(ALEFT, PIold, radio.rds.picode, 240, 72, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
            tftReplace(ALEFT, stationIDold, radio.rds.stationIDtext, 240, 89, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
          } else {
            if (pisquelchblock != pisquelchblockold || String(radio.rds.picode) != PIold) tftReplace(ALEFT, PIold, radio.rds.picode, 240, 72, RDSColor, RDSColorSmooth, BackgroundColor, 16);
            tftReplace(ALEFT, stationIDold, radio.rds.stationIDtext, 240, 89, RDSColor, RDSColorSmooth, BackgroundColor, 16);
          }
          tftReplace(ARIGHT, stationStateold, radio.rds.stationStatetext, 318, 89, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
        }
      } else if (afscreen) {
        tftReplace(ALEFT, PIold, radio.rds.picode, 30, 201, BWAutoColor, BWAutoColorSmooth, BackgroundColor, 16);
      } else if (!rdsstatscreen) {
        if (radio.rds.region == 0) {
          if (!RDSstatus || pisquelchblock) {
            tftReplace(ACENTER, PIold, radio.rds.picode, 275, 189, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 28);
          } else {
            tftReplace(ACENTER, PIold, radio.rds.picode, 275, 189, RDSColor, RDSColorSmooth, BackgroundColor, 28);
          }
        } else {
          if (!RDSstatus || pisquelchblock) {
            if (pisquelchblock != pisquelchblockold || String(radio.rds.picode) != PIold || radio.rds.stationIDtext != stationIDold || radio.rds.stationStatetext != stationStateold) {
              tftReplace(ALEFT, PIold, radio.rds.picode, 240, 184, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
              tftReplace(ALEFT, stationIDold, radio.rds.stationIDtext, 240, 201, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
              tftReplace(ARIGHT, stationStateold, radio.rds.stationStatetext, 318, 201, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
            }
          } else {
            if (pisquelchblock != pisquelchblockold || String(radio.rds.picode) != PIold || radio.rds.stationIDtext != stationIDold) {
              tftReplace(ALEFT, PIold, radio.rds.picode, 240, 184, RDSColor, RDSColorSmooth, BackgroundColor, 16);
              tftReplace(ALEFT, stationIDold, radio.rds.stationIDtext, 240, 201, RDSColor, RDSColorSmooth, BackgroundColor, 16);
              tftReplace(ARIGHT, stationStateold, radio.rds.stationStatetext, 318, 201, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
            }
          }
        }
      }
      PIold = radio.rds.picode;
      pisquelchblockold = pisquelchblock;
      stationIDold = radio.rds.stationIDtext;
      stationStateold = radio.rds.stationStatetext;
    }

    if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";PI=" + String(radio.rds.picode, 4));
      Udp.endPacket();
    }
  }
}

void showPTY() {
  if (strcmp(radio.rds.stationType, programTypePrevious)) {
    String PTYString = String(radio.rds.stationTypeCode) + "/" + (radio.rds.region != 0 ? radio.rds.stationType : textUI(228 + radio.rds.stationTypeCode));

    if (radio.rds.stationTypeCode == 32) PTYString = "";

    if (!screenmute) {
      if (!RDSstatus && !dropout) dimmedOutsideDropout = true;
      if (advancedRDS) {
        if (!RDSstatus) {
          tftReplace(ALEFT, PTYold, PTYString, 34, 109, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
        } else {
          tftReplace(ALEFT, PTYold, PTYString, 34, 109, RDSColor, RDSColorSmooth, BackgroundColor, 16);
        }
      } else {
        if (!RDSstatus) {
          if (!SpectrumCovers()) tftReplace(ALEFT, PTYold, PTYString, 34, 163, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
        } else {
          if (!SpectrumCovers()) tftReplace(ALEFT, PTYold, PTYString, 34, 163, RDSColor, RDSColorSmooth, BackgroundColor, 16);
        }
      }
    }
    PTYold = PTYString;

    if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";PTY=");
      Udp.print(String(radio.rds.stationTypeCode, HEX));
      Udp.endPacket();
    }
    strcpy(programTypePrevious, radio.rds.stationType);
  }
}

static void drawRTString(TFT_eSprite &spr, const String &text, int x, int y, int color, int smooth);

void showPS() {
  bool psCharErrorChanged = false;
  for (uint8_t i = 0; i < 8; i++) {
    if (psCharErrorOld[i] && !radio.rds.psCharError[i]) { psCharErrorChanged = true; break; }
  }

  if ((radio.rds.stationName != PSold) ||
      (RDSstatus && psCharErrorChanged) ||
      (radio.rds.hasLongPS && showlongps)) {

    if (afscreen) {
      if (!screenmute && radio.rds.stationName != PSold) {                                      // Long PS and error flags would redraw it every pass otherwise
        tftReplace(ACENTER, PSold, radio.rds.stationName, 160, 201, BWAutoColor, BWAutoColorSmooth, BackgroundColor, 16);
      }
      for (uint8_t i = 0; i < 8; i++) {
        if (psCharErrorOld[i]) psCharErrorOld[i] = radio.rds.psCharError[i];
      }
      if (PSold != radio.rds.stationName) {
        for (uint8_t i = 0; i < 8; i++) psCharErrorOld[i] = true;
      }
    } else if (!rdsstatscreen) {
      if (radio.rds.hasLongPS && showlongps) {
        // With RT buffering off the long PS is shown raw, control codes included (discussion #993)
        String longPS = radio.rds.rtbuffer ? radio.rds.stationNameLong : radio.rds.stationNameLongCodes;
        if (showlongps == 2 && radio.rds.stationName.length() > 0) longPS = radio.trimTrailingSpaces(radio.rds.stationName) + " | " + longPS;   // PS and long PS together
        String stationNameLongString = longPS + "     ";                // Gap between the end and the start while scrolling
        if (stationNameLongString != stationNameLongOld) {
          PSLongWidth = PSSprite.textWidth(stationNameLongString);
          stationNameLongOld = stationNameLongString;
        }

        if (PSSprite.textWidth(radio.trimTrailingSpaces(longPS)) < 150) {
          xPos5 = 0;
          PSSprite.fillSprite(BackgroundColor);
          drawRTString(PSSprite, stationNameLongString, xPos5, 4, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
        } else {
          if (millis() - pslongticker >= 5) {
            if (xPos5 < -PSLongWidth) xPos5 = 0;
            if (xPos5 == 0) {
              if (millis() - pslongtickerhold >= 2000) {
                xPos5--;
                pslongtickerhold = millis();
              }
            } else {
              xPos5--;
              pslongtickerhold = millis();
            }
            pslongticker = millis();

            PSSprite.fillSprite(BackgroundColor);
            drawRTString(PSSprite, stationNameLongString, xPos5, 4, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
            drawRTString(PSSprite, stationNameLongString, xPos5 + PSLongWidth, 4, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
          }
        }
      } else {
        xPos5 = 0;
        PSSprite.fillSprite(BackgroundColor);

        // Position of every character, so each can be drawn in its own colour with the normal spacing
        int trailerWidth = PSSprite.textWidth(" ");
        for (int i = 0; i < 7; i++) {
          lengths[i] = PSSprite.textWidth(radio.rds.stationName.substring(0, i + 1) + " ") - trailerWidth;
        }

        for (uint8_t i = 0; i < 8; i++) {
          if (psCharErrorOld[i]) psCharErrorOld[i] = radio.rds.psCharError[i];
        }

        bool psHasCharError = false;
        for (uint8_t i = 0; i < 8; i++) if (psCharErrorOld[i]) { psHasCharError = true; break; }

        if (!RDSstatus || band >= BAND_GAP) {
          PSSprite.setTextColor(RDSDropoutColor, RDSDropoutColorSmooth, false);
          PSSprite.drawString(radio.rds.stationName, 0, 4);
        } else if (psHasCharError && radio.ps_process) {
          for (int i = 0; i < 8; i++) {
            PSSprite.setTextColor(psCharErrorOld[i] ? RDSDropoutColor : RDSColor,
                                  RDSColorSmooth, false);
            PSSprite.drawString(radio.rds.stationName.substring(i, i + 1), i == 0 ? 0 : lengths[i - 1], 4);
          }
        } else {
          PSSprite.setTextColor(RDSColor, RDSColorSmooth, false);
          PSSprite.drawString(radio.rds.stationName, 0, 4);
        }

        if (PSold != radio.rds.stationName) {
          for (uint8_t i = 0; i < 8; i++) psCharErrorOld[i] = true;
        }
      }

      if (!screenmute) {
        PSSprite.pushSprite(36, advancedRDS ? 72 : 185);
      }

      if (wifi && remoteip != IPAddress(0, 0, 0, 0) && radio.rds.stationName.length() > 0 && PSold != radio.rds.stationName && Udp.beginPacket(remoteip, 9030)) {
        Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";PS=");
        char PShex[9];
        radio.rds.stationName.toCharArray(PShex, 9);
        size_t PSlen = strlen(PShex);
        for (int i = 0; i < 8; i++) {
          uint8_t c = i < (int)PSlen ? (uint8_t)PShex[i] : 0x20;             // Pad short names with spaces; unsigned so UTF-8 bytes stay two digits
          if (c == 0x20) c = '_';
          if (c < 0x10) Udp.print("0");
          Udp.print(String(c, HEX));
        }
        Udp.endPacket();
      }
    }

    PSold = radio.rds.stationName;
  }
}

// 24 hour clock: the time ends where the date below it ends, with a small clock at the left end of the date that is grey while there is no time. With the AM/PM
// clock the time is as wide as the date and stays centred, without the icon. rds_clockold is emptied whenever a page is built, so this is drawn again then
static int clockRight, clockIconX;

static void ShowClock24(bool known, int color, int smooth) {
  const int ICON = 11;
  const String date = known ? rds_date : String("00-00-00");                     // Where they would be, for the icon
  const String clock = known ? rds_clock : String("00:00");
  const int dateWidth = tftTextWidth(date, 16);
  const int right = 134 - dateWidth / 2 + dateWidth;                             // The date is centred on 134
  if (clockRight) {                                                              // What was drawn last time
    tftPrint(ARIGHT, rds_clockold, clockRight, 1, BackgroundColor, BackgroundColor, 16);
    tft.fillRect(clockIconX, 3, ICON, ICON, BackgroundColor);
  }
  if (known) {
    tftReplace(ACENTER, rds_dateold, rds_date, 134, 15, color, smooth, BackgroundColor, 16);
    tftPrint(ARIGHT, clock, right, 1, color, smooth, 16);
  } else {
    tftPrint(ACENTER, rds_dateold, 134, 15, BackgroundColor, BackgroundColor, 16);
    tftPrint(ACENTER, rds_date, 134, 15, BackgroundColor, BackgroundColor, 16);
  }
  clockRight = right;
  clockIconX = right - dateWidth;                                                // In line with the start of the date
  drawIcon(clockIconX, 3, ClockIcon, ICON, ICON, known ? color : GreyoutColor);
}

void showCT() {
  // Temporary string buffers for time and date formatting
  char timeStr[24];   // Room for the worst-case %d expansion in the AM/PM format
  char dateStr[9];    // DD-MM-YY
  time_t t;

  // Determine the current time source
  if (radio.rds.hasCT && !dropout && !NTPupdated) {
    // RDS CT active: use RDS time + RDS local offset
    t = radio.rds.time + radio.rds.offset;
  } else {
    // Use RTC epoch; only apply rds.offset during dropout (hasCT still valid)
    t = rtc.getEpoch() + ((!NTPupdated && radio.rds.hasCT) ? radio.rds.offset : 0);

    // Update RDS time during dropout
    if (dropout) {
      radio.rds.time = static_cast<time_t>(rtc.getEpoch());
    }
  }

  // Apply NTPoffset when no valid RDS CT offset is available
  if (NTPupdated || (!radio.rds.hasCT && rtcset)) {
    t += NTPoffsetSeconds();

    if (autoDST && isDST(t)) {
      t += 3600;
    }
  }

  // Format the time based on region
  if (clockampm) { // USA region: 12-hour AM/PM format
    int hour = localtime(&t)->tm_hour;

    // Ensure the hour is valid (between 1-12)
    if (hour < 1 || hour > 12) {
      if (hour == 0) {
        hour = 12;  // Midnight case
      } else if (hour > 12) {
        hour -= 12;  // Convert PM hours
      }
    }

    String ampm = (localtime(&t)->tm_hour >= 12) ? "PM" : "AM";
    snprintf(timeStr, sizeof(timeStr), "%d:%02d %.2s", hour, localtime(&t)->tm_min, ampm.c_str());
  } else { // Other regions: 24-hour format
    int hour = localtime(&t)->tm_hour;

    // Ensure the hour is valid (between 0-23)
    if (hour < 0 || hour > 23) {
      hour = 0; // Invalid hour, reset to 0
    }

    snprintf(timeStr, sizeof(timeStr), "%02d:%02d", hour, localtime(&t)->tm_min);
  }

  // Store formatted time in rds_clock
  rds_clock = String(timeStr);

  // Format the date as DD-MM-YY
  if (clockampm) {
    strftime(dateStr, sizeof(dateStr), "%m-%d-%y", localtime(&t));
  } else {
    strftime(dateStr, sizeof(dateStr), "%d-%m-%y", localtime(&t));
  }
  rds_date = String(dateStr);

  // Check if the clock or RDS CT status has changed
  if (!screenmute && showclock && (rds_clock != rds_clockold || rds_date != rds_dateold || hasCTold != radio.rds.hasCT)) {

    // Update RTC if RDS CT is available or NTP was updated
    if ((radio.rds.hasCT && RDSstatus) || NTPupdated) {
      rtcset = true;
      if (!NTPupdated) {
        rtc.setTime(radio.rds.time);
        time_t ct = radio.rds.time;
        struct tm *tmnow = localtime(&ct);
        rx8010_setTime(tmnow);
      }

      // Display the updated time and date
      tftReplace(ACENTER, rds_clockold, rds_clock, 134, 1, RDSColor, RDSColorSmooth, BackgroundColor, 16);
      tftReplace(ACENTER, rds_dateold, rds_date, 134, 15, RDSColor, RDSColorSmooth, BackgroundColor, 16);
    } else { // Handle dropout scenarios
      if (rtcset) { // Display dropout message if RTC was set
        tftReplace(ACENTER, rds_clockold, rds_clock, 134, 1, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
        tftReplace(ACENTER, rds_dateold, rds_date, 134, 15, RDSDropoutColor, RDSDropoutColorSmooth, BackgroundColor, 16);
      } else { // Clear and reprint the clock and date
        tftPrint(ACENTER, rds_clockold, 134, 1, BackgroundColor, BackgroundColor, 16);
        tftPrint(ACENTER, rds_clock, 134, 1, BackgroundColor, BackgroundColor, 16);
        tftPrint(ACENTER, rds_dateold, 134, 15, BackgroundColor, BackgroundColor, 16);
        tftPrint(ACENTER, rds_date, 134, 15, BackgroundColor, BackgroundColor, 16);
      }
    }
  }

  // Update previous clock, date, and RDS CT status
  rds_clockold = rds_clock;
  rds_dateold = rds_date;
  hasCTold = radio.rds.hasCT;
}

// Draw the radio text or the long PS, with the control codes (<0D>, <00>, ...) of the raw
// text in ActiveColor as long as RDS is received.
// Everything else is drawn in the RDS colour that is passed in.
static void drawRTString(TFT_eSprite &spr, const String &text, int x, int y, int color, int smooth) {
  spr.setTextDatum(TL_DATUM);
  if (radio.rds.rtbuffer) {
    spr.setTextColor(color, smooth, false);
    spr.drawString(text, x, y);
    return;
  }

  int start = 0;
  int len = text.length();
  while (start < len) {
    int pos = start;
    while (pos < len && !(pos + 3 < len && text[pos] == '<' && isxdigit(text[pos + 1]) && isxdigit(text[pos + 2]) && text[pos + 3] == '>')) pos++;
    if (pos > start) {
      String part = text.substring(start, pos);
      spr.setTextColor(color, smooth, false);
      spr.drawString(part, x, y);
      x += spr.textWidth(part);
    }
    if (pos < len) {
      String code = text.substring(pos, pos + 4);
      if (RDSstatus) spr.setTextColor(ActiveColor, ActiveColorSmooth, false); else spr.setTextColor(color, smooth, false);  // On RDS loss the codes grey out with the rest
      spr.drawString(code, x, y);
      x += spr.textWidth(code);
      pos += 4;
    }
    start = pos;
  }
}

void showRadioText() {
  // With RT buffering off the control codes are shown as well (discussion #840)
  String rt64 = radio.rds.rtbuffer ? radio.rds.stationText : radio.rds.stationTextCodes;
  String rt32 = radio.rds.rtbuffer ? radio.rds.stationText32 : radio.rds.stationText32Codes;

  String RTString = String(
                      rt64 +
                      (rt64.length() > 0 ? " " : "") +
                      rt32 +
                      (radio.rds.hasEnhancedRT ? " eRT: " + String(radio.rds.enhancedRTtext) : "") +
                      "      "
                    );

  if (radio.rds.hasRT && radio.rds.rtAB != rtABold) {                         // New text: start the ticker again
    xPos = 0;
    rttickerhold = millis();
    rtABold = radio.rds.rtAB;
  }

  if (!screenmute) {
    if (radio.rds.hasRT && (rt64.length() > 0 || rt32.length() > 0)) {

      if (advancedRDS && RDSSprite.textWidth(radio.trimTrailingSpaces(RTString)) < 165) {
        xPos = 0;
        RDSSprite.fillSprite(BackgroundColor);
        drawRTString(RDSSprite, RTString, xPos, 2, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
        RDSSprite.pushSprite(36, 220);
      } else if (!advancedRDS && RDSSprite.textWidth(radio.trimTrailingSpaces(RTString)) < 270) {
        xPos = 0;
        FullLineSprite.fillSprite(BackgroundColor);
        drawRTString(FullLineSprite, RTString, xPos, 2, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
        FullLineSprite.fillRect(275, 0, 8, 19, BackgroundColor);
        FullLineSprite.drawLine(283, 0, 283, 19, FrameColor);

        if (radio.rds.hasRT) {
          FullLineSprite.fillCircle(278, 3, 2, radio.rds.rtAB ? GreyoutColor : InsignificantColor);
          FullLineSprite.fillCircle(278, 14, 2, radio.rds.rtAB ? InsignificantColor : GreyoutColor);
        }

        FullLineSprite.pushSprite(36, 220);
      } else {
        const unsigned long tick = advancedRDS ? 5 : 15;
        if (millis() - rtticker >= tick) {
          if (xPos != 0 || millis() - rttickerhold >= 1000) {                 // The text waits a second at its start
            // As many pixels as the time asks for, so a slow loop (the MPX view) does not slow the text down
            xPos -= spectrumvisible || Tuner_Rds2_Active() ? constrain((millis() - rtticker) / tick, 1UL, 10UL) : 1UL;   // Catch up only when the spectrum or RDS2 holds the loop up
            rttickerhold = millis();
          }

          if (xPos < -RadiotextWidth) xPos = 0;

          if (advancedRDS) {
            RDSSprite.fillSprite(BackgroundColor);
            drawRTString(RDSSprite, RTString, xPos, 2, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
            drawRTString(RDSSprite, RTString, xPos + RadiotextWidth, 2, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
            RDSSprite.pushSprite(36, 220);
          } else {
            FullLineSprite.fillSprite(BackgroundColor);
            drawRTString(FullLineSprite, RTString, xPos, 2, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
            drawRTString(FullLineSprite, RTString, xPos + RadiotextWidth, 2, RDSstatus ? RDSColor : RDSDropoutColor, RDSstatus ? RDSColorSmooth : RDSDropoutColorSmooth);
            FullLineSprite.fillRect(275, 0, 8, 19, BackgroundColor);
            FullLineSprite.drawLine(283, 0, 283, 19, FrameColor);

            if (radio.rds.hasRT) {
              FullLineSprite.fillCircle(278, 3, 2, radio.rds.rtAB ? GreyoutColor : InsignificantColor);
              FullLineSprite.fillCircle(278, 14, 2, radio.rds.rtAB ? InsignificantColor : GreyoutColor);
            }

            FullLineSprite.pushSprite(36, 220);
          }
          rtticker = millis();
        }
      }
    }

    if (radio.rds.hasRT && advancedRDS) {
      tft.fillCircle(203, 223, 2, radio.rds.rtAB ? GreyoutColor : InsignificantColor);
      tft.fillCircle(203, 234, 2, radio.rds.rtAB ? InsignificantColor : GreyoutColor);
    }
  }

  if (RTold != RTString) {
    RadiotextWidth = (advancedRDS ? RDSSprite.textWidth(RTString) : FullLineSprite.textWidth(RTString));

    if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";RT1=");

      char RThex[65];
      radio.rds.stationText.toCharArray(RThex, 65);
      size_t RTlen = strlen(RThex);
      for (int i = 0; i < 64; i++) {
        uint8_t c = i < (int)RTlen ? (uint8_t)RThex[i] : 0x20;               // Pad the trimmed text with spaces; unsigned so UTF-8 bytes stay two digits
        if (c == ' ') c = '_';
        if (c < 0x10) Udp.print("0");
        Udp.print(String(c, HEX));
      }
      Udp.endPacket();
    }

    RTold = RTString;
  }
}

// AF/EON screen cursor (discussion #425): the encoder walks through the AF list on page 1 or
// through the mapped frequencies of the EON networks on pages 2 and 3; a short press on the
// encoder tunes to the selection. The cursor is a frame around the frequency.
static byte afcursordrawn = 255;                                                                // Index of the frame on screen, 255 = none
static int8_t eontaold[20];                                                                     // TA and TP as drawn on the EON pages, -1 = not drawn
static int8_t eontpold[20];
static String aflabelold;                                                                       // Label and number of lists as drawn on the AF page
static String aflistsold;
static int aflabelwidth = 42;

void EONRowsReset() {
  for (byte i = 0; i < 20; i++) {
    eontaold[i] = -1;
    eontpold[i] = -1;
  }
}

// On the EON pages every row starts with the PI cell (freq 0), which opens the full mapping of
// that network; the mapped frequency cells follow and tune.
static bool AFCursorCell(byte index, int &x, int &y, int &w, uint16_t &freq, int &net) {
  net = -1;
  if (afpagenr == 1) {
    if (!radio.rds.hasAF) return false;
    if (radio.afmethodB) {                                                                      // The AF: label opens the full method B lists (discussion #987)
      if (index == 0) {
        x = 2;
        y = 31;
        w = aflabelwidth;
        freq = 0;
        net = -2;
        return true;
      }
      index--;
    }
    if (index >= radio.af_counter) return false;
    x = 6 + 54 * (index / 10);
    y = 47 + 15 * (index % 10);
    w = 52;
    freq = radio.af[index].frequency;
    return true;
  }
  byte first = (afpagenr == 3) ? 10 : 0;
  byte n = 0;
  for (byte i = 0; i < 10 && first + i < radio.eon_counter; i++) {
    if (n == index) {
      x = 2;
      y = 47 + 15 * i;
      w = 42;
      freq = 0;
      net = first + i;
      return true;
    }
    n++;
    uint16_t mf[3] = {radio.eon[first + i].mappedfreq, radio.eon[first + i].mappedfreq2, radio.eon[first + i].mappedfreq3};
    for (byte k = 0; k < 3; k++) {
      if (mf[k] == 0) continue;
      if (n == index) {
        x = 119 + 45 * k;
        y = 47 + 15 * i;
        w = 44;
        freq = mf[k];
        net = first + i;
        return true;
      }
      n++;
    }
  }
  return false;
}

byte AFCursorCount() {
  int x, y, w, net;
  uint16_t freq;
  byte n = 0;
  while (n < 60 && AFCursorCell(n, x, y, w, freq, net)) n++;
  return n;
}

bool AFCursorTarget(uint16_t &freq) {
  int x, y, w, net;
  return AFCursorCell(afcursor, x, y, w, freq, net);
}

int AFCursorNetwork() {
  int x, y, w, net;
  uint16_t freq;
  if (!AFCursorCell(afcursor, x, y, w, freq, net)) return -1;
  return net;
}

void AFCursorReset() {
  afcursordrawn = 255;
}

void AFCursorErase() {
  int x, y, w, net;
  uint16_t freq;
  if (afcursordrawn != 255 && AFCursorCell(afcursordrawn, x, y, w, freq, net)) tft.drawRect(x, y, w, 16, BackgroundColor);
  afcursordrawn = 255;
}

void AFCursorDraw() {
  if (screenmute) return;
  byte count = AFCursorCount();
  if (count == 0) {
    AFCursorErase();
    return;
  }
  if (afcursor >= count) afcursor = count - 1;
  if (afcursordrawn != afcursor) AFCursorErase();
  int x, y, w, net;
  uint16_t freq;
  if (AFCursorCell(afcursor, x, y, w, freq, net)) {
    tft.drawRect(x, y, w, 16, ActiveColor);
    afcursordrawn = afcursor;
  }
}

static bool afblistmode;                                                                        // The popup shows the AF lists instead of an EON mapping
static byte afbscroll;
static byte eonmapscroll;
static uint8_t afbupdateold;
static void AFBListDraw();
static void EONMapDraw();

void AFCursorMove(bool up) {
  if (eonmapshown) {
    if (afblistmode) {                                                                          // The encoder scrolls the AF lists
      if (up) afbscroll++; else if (afbscroll > 0) afbscroll--;
      AFBListDraw();
    } else {                                                                                    // and the EON mapping
      if (up) eonmapscroll++; else if (eonmapscroll > 0) eonmapscroll--;
      EONMapDraw();
    }
    return;
  }
  byte count = AFCursorCount();
  if (count == 0) return;
  if (afcursor >= count) afcursor = count - 1;
  afcursor = (afcursor + (up ? 1 : count - 1)) % count;
  AFCursorDraw();
}

// Full EON mapping of one network (discussion #779): every HF > MF pair received in group 14A
// variants 5 to 8, not only the pairs of the tuned transmitter, followed by the AF method A
// list of variant 4 when the network sends one. Opened with a press on the PI cell, closed
// with any press on the encoder or by leaving the page. The pairs of the tuned transmitter
// are drawn in the active colour.
bool eonmapshown;
static uint16_t eonmappi;
static uint8_t eonmapcountold;
static uint16_t eonafaold;

static int EONMapIndex() {
  for (byte i = 0; i < radio.eon_counter; i++) if (radio.eon[i].pi == eonmappi) return i;
  return -1;
}

static String EONMapFreq(uint16_t f) {
  return String(f / 100) + "." + String((f % 100) / 10);
}

// Full AF method B lists (discussion #987): one row per transmitter frequency with its AFs,
// five per row, continued on the next row when longer. Regional variants in the dropout
// colour, the list of the tuned transmitter in the active colour. The encoder scrolls.
static void AFBListDraw() {
  if (screenmute) return;
  unsigned int tuned = ((frequency + 5) / 10) * 10;
  const byte perrow = 5, visible = 6;
  byte rows = 0;
  for (byte i = 0; i < radio.afb_counter; i++) rows += (radio.afb[i].count + perrow - 1) / perrow > 0 ? (radio.afb[i].count + perrow - 1) / perrow : 1;
  if (rows > visible && afbscroll > rows - visible) afbscroll = rows - visible;
  if (rows <= visible) afbscroll = 0;
  tft.fillRoundRect(10, 44, 300, 152, 5, BackgroundColor);
  tft.drawRoundRect(10, 44, 300, 152, 5, ActiveColor);
  tftPrint(ALEFT, "AF (" + String(textUI(384)) + " B)", 18, 50, RDSColor, RDSColorSmooth, 16);
  tftPrint(ARIGHT, String(radio.afb_counter) + " " + textUI(385), 302, 50, ActiveColor, ActiveColorSmooth, 16);
  byte row = 0, drawn = 0;
  for (byte i = 0; i < radio.afb_counter && drawn < visible; i++) {
    bool own = radio.afb[i].hf == tuned;
    byte listrows = (radio.afb[i].count + perrow - 1) / perrow;
    if (listrows == 0) listrows = 1;
    for (byte r = 0; r < listrows && drawn < visible; r++, row++) {
      if (row < afbscroll) continue;
      int y = 72 + 18 * drawn;
      if (r == 0) tftPrint(ALEFT, EONMapFreq(radio.afb[i].hf) + ":", 18, y, own ? ActiveColor : RDSColor, own ? ActiveColorSmooth : RDSColorSmooth, 16);
      for (byte k = r * perrow; k < radio.afb[i].count && k < (r + 1) * perrow; k++) {
        bool reg = radio.afb[i].regional & (1 << k);
        tftPrint(ALEFT, EONMapFreq(radio.afb[i].af[k]), 66 + 46 * (k % perrow), y, reg ? RDSDropoutColor : RDSColor, reg ? RDSDropoutColorSmooth : RDSColorSmooth, 16);
      }
      drawn++;
    }
  }
  afbupdateold = radio.afb_update;
}

void AFBListOpen() {
  afblistmode = true;
  afbscroll = 0;
  eonmapshown = true;
  AFBListDraw();
}

// Two pairs per row in HF order, then the AF method A list five per row with the announced
// count in front; six rows visible, the encoder scrolls when there are more.
static void EONMapDraw() {
  int i = EONMapIndex();
  if (i < 0 || screenmute) return;
  unsigned int tuned = ((frequency + 5) / 10) * 10;
  const byte perrow = 2, perrowaf = 5, visible = 6;
  byte pairrows = (radio.eon[i].mapcount + perrow - 1) / perrow;
  byte afrows = (radio.eon[i].afan + perrowaf - 1) / perrowaf;
  if (afrows == 0 && radio.eon[i].afacount) afrows = 1;                                         // Count code received, frequencies still to come
  byte rows = pairrows + afrows;
  if (rows > visible && eonmapscroll > rows - visible) eonmapscroll = rows - visible;
  if (rows <= visible) eonmapscroll = 0;
  tft.fillRoundRect(10, 44, 300, 152, 5, BackgroundColor);
  tft.drawRoundRect(10, 44, 300, 152, 5, ActiveColor);
  tftPrint(ALEFT, String(radio.eon[i].picode) + " " + radio.eon[i].ps, 18, 50, RDSColor, RDSColorSmooth, 16);
  tftPrint(ARIGHT, String(radio.eon[i].mapcount) + "x HF > MF", 302, 50, ActiveColor, ActiveColorSmooth, 16);
  for (byte row = eonmapscroll, drawn = 0; row < rows && drawn < visible; row++, drawn++) {
    int y = 72 + 18 * drawn;
    if (row < pairrows) {
      for (byte k = row * perrow; k < radio.eon[i].mapcount && k < (row + 1) * perrow; k++) {
        bool own = radio.eon[i].maphf[k] == tuned;
        tftPrint(ALEFT, EONMapFreq(radio.eon[i].maphf[k]) + " > " + EONMapFreq(radio.eon[i].mapmf[k]), 18 + 150 * (k % perrow), y, own ? ActiveColor : RDSColor, own ? ActiveColorSmooth : RDSColorSmooth, 16);
      }
    } else {
      byte r = row - pairrows;
      if (r == 0) tftPrint(ALEFT, String(radio.eon[i].afacount) + " AF:", 18, y, ActiveColor, ActiveColorSmooth, 16);
      for (byte k = r * perrowaf; k < radio.eon[i].afan && k < (r + 1) * perrowaf; k++) {
        tftPrint(ALEFT, EONMapFreq(radio.eon[i].afa[k]), 72 + 46 * (k % perrowaf), y, RDSColor, RDSColorSmooth, 16);
      }
    }
  }
  eonmapcountold = radio.eon[i].mapcount;
  eonafaold = radio.eon[i].afan * 32 + radio.eon[i].afacount;
}

void EONMapOpen() {
  int net = AFCursorNetwork();
  if (net < 0) return;
  eonmappi = radio.eon[net].pi;
  afblistmode = false;
  eonmapscroll = 0;
  eonmapshown = true;
  EONMapDraw();
}

void EONMapClose() {
  eonmapshown = false;
  BuildAFScreen();
}

static void EONMapRefresh() {
  if (afblistmode) {
    if (radio.afb_update != afbupdateold) AFBListDraw();
    return;
  }
  int i = EONMapIndex();
  if (i < 0) {                                                                                  // The table was cleared under us
    EONMapClose();
    return;
  }
  if (radio.eon[i].mapcount != eonmapcountold || radio.eon[i].afan * 32 + radio.eon[i].afacount != eonafaold) EONMapDraw();
}

// "7 AF (method A)" with the announced count, or "AF (method B)" with the number of lists on
// the right (discussion #987). Only "AF" as long as no count code has been received.
static void AFLabelDraw() {
  static bool methodbold;
  String label = "AF";
  String lists;
  if (radio.afmethodB) {
    label += " (" + String(textUI(384)) + " B)";
    lists = String(radio.afb_counter) + " " + textUI(385);
  } else if (radio.af_count != 0) {
    label = String(radio.af_count) + " AF (" + textUI(384) + " A)";
  }

  if (label != aflabelold) {
    if (aflabelold.length() == 0) methodbold = radio.afmethodB;
    if (radio.afmethodB && !methodbold) {                                                       // The label became a cell: stay on the same AF
      afcursor++;
      if (afcursordrawn != 255) afcursordrawn++;
    }
    AFCursorErase();
    methodbold = radio.afmethodB;
    tftPrint(ALEFT, aflabelold, 4, 32, BackgroundColor, BackgroundColor, 16);
    tftPrint(ALEFT, label, 4, 32, ActiveColor, ActiveColorSmooth, 16);
    aflabelwidth = tftTextWidth(label, 16) + 5;
    aflabelold = label;
    AFCursorDraw();
  }
  if (lists != aflistsold) {
    tftPrint(ARIGHT, aflistsold, 315, 32, BackgroundColor, BackgroundColor, 16);
    tftPrint(ARIGHT, lists, 315, 32, ActiveColor, ActiveColorSmooth, 16);
    aflistsold = lists;
  }
}

void ShowAFEON() {
  if (eonmapshown) {
    EONMapRefresh();
    return;
  }
  if (!screenmute) {
    if (radio.eon_counter > 9) {
      if (!afpage) {
        afpage = true;
        tftPrint(ARIGHT, String(afpagenr) + "/2", 315, 201, BackgroundColor, BackgroundColor, 16);
      }
    }

    if (afpage) tftPrint(ARIGHT, String(afpagenr) + "/3", 315, 201, ActiveColor, ActiveColorSmooth, 16); else tftPrint(ARIGHT, String(afpagenr) + "/2", 315, 201, ActiveColor, ActiveColorSmooth, 16);

    if (radio.rds.hasAF && afpagenr == 1) {
      if (!hasafold) {
        tftPrint(ALEFT, textUI(87), 6, 48, BackgroundColor, BackgroundColor, 16);
        aflabelold = "";
        aflistsold = "";
        hasafold = true;
      }
      AFLabelDraw();

      if (af_counterold != radio.af_updatecounter) {
        AFCursorErase();
        tft.fillRect(2, 48, 316, 150, BackgroundColor);
        for (byte i = 0; i < radio.af_counter; i++) {
          tftPrint(ALEFT, (radio.afmethodB && !radio.af[i].regional && radio.af[i].same) ? "S " : (radio.afmethodB && radio.af[i].regional && radio.af[i].same) ? "M " : (radio.afmethodB && radio.af[i].regional && !radio.af[i].same) ? "R " : "", 10 + (i > 9 ? 54 : 0) + (i > 19 ? 54 : 0) + (i > 29 ? 54 : 0) + (i > 39 ? 54 : 0), 48 + (15 * i) - (i > 9 ? 150 : 0) - (i > 19 ? 150 : 0) - (i > 29 ? 150 : 0) - (i > 39 ? 150 : 0), ActiveColor, ActiveColorSmooth, 16);
          if (radio.af[i].checked) {
            tftPrint(ARIGHT, String(radio.af[i].frequency / 100) + "." + String((radio.af[i].frequency % 100) / 10), 55 + (i > 9 ? 54 : 0) + (i > 19 ? 54 : 0) + (i > 29 ? 54 : 0) + (i > 39 ? 54 : 0), 48 + (15 * i) - (i > 9 ? 150 : 0) - (i > 19 ? 150 : 0) - (i > 29 ? 150 : 0) - (i > 39 ? 150 : 0), InsignificantColor, InsignificantColorSmooth, 16);
          } else if (!radio.af[i].afvalid) {
            tftPrint(ARIGHT, String(radio.af[i].frequency / 100) + "." + String((radio.af[i].frequency % 100) / 10), 55 + (i > 9 ? 54 : 0) + (i > 19 ? 54 : 0) + (i > 29 ? 54 : 0) + (i > 39 ? 54 : 0), 48 + (15 * i) - (i > 9 ? 150 : 0) - (i > 19 ? 150 : 0) - (i > 29 ? 150 : 0) - (i > 39 ? 150 : 0), SignificantColor, SignificantColorSmooth, 16);
          } else {
            tftPrint(ARIGHT, String(radio.af[i].frequency / 100) + "." + String((radio.af[i].frequency % 100) / 10), 55 + (i > 9 ? 54 : 0) + (i > 19 ? 54 : 0) + (i > 29 ? 54 : 0) + (i > 39 ? 54 : 0), 48 + (15 * i) - (i > 9 ? 150 : 0) - (i > 19 ? 150 : 0) - (i > 29 ? 150 : 0) - (i > 39 ? 150 : 0), RDSColor, RDSColorSmooth, 16);
          }
        }
        if (radio.af_counter > 10) tft.drawLine(59, 54, 59, 191, SecondaryColor);
        if (radio.af_counter > 20) tft.drawLine(113, 54, 113, 191, SecondaryColor);
        if (radio.af_counter > 30) tft.drawLine(167, 54, 167, 191, SecondaryColor);
        if (radio.af_counter > 40) tft.drawLine(221, 54, 221, 191, SecondaryColor);
        af_counterold = radio.af_updatecounter;
        AFCursorDraw();
      }
    }

    if (radio.eon_counter > 0 && afpagenr > 1) {
      if (!haseonold) {
        tftPrint(ALEFT, textUI(88), 6, 48, BackgroundColor, BackgroundColor, 16);
        tftPrint(ALEFT, "PI", 4, 32, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ACENTER, "TA", 253, 32, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ACENTER, "TP", 278, 32, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ACENTER, "PTY", 305, 32, ActiveColor, ActiveColorSmooth, 16);
        haseonold = true;
      }

      if (millis() >= eonticker + 2000) {
        eonticker = millis();
        byte y = 0;
        if (afpagenr == 3) y = 10;

        byte eon_numbers;
        if (afpagenr != 3) {
          eon_numbers = (radio.eon_counter > 10) ? 10 : radio.eon_counter;
        } else {
          eon_numbers = (radio.eon_counter > 10) ? radio.eon_counter - 10 : 0;
          if (eon_numbers > 10) eon_numbers = 10;
        }


        for (byte i = 0; i < eon_numbers; i++) {

          // Every cell is redrawn only when its value changed; a redraw every two seconds flickers.
          if (strcmp(eonpicodeold[i + y], radio.eon[i + y].picode) != 0) {
            tftPrint(ALEFT, eonpicodeold[i + y], 4, 48 + (15 * i), BackgroundColor, BackgroundColor, 16);
            tftPrint(ALEFT, radio.eon[i + y].picode, 4, 48 + (15 * i), RDSColor, RDSColorSmooth, 16);
            strcpy(eonpicodeold[i + y], radio.eon[i + y].picode);
          }

          if (radio.eon[i + y].ps != eonpsold[i + y]) {
            tftPrint(ALEFT, eonpsold[i + y].c_str(), 46, 48 + (15 * i), BackgroundColor, BackgroundColor, 16);
            if (radio.eon[i + y].ps.length() > 0) {
              tftPrint(ALEFT, "PS", 46, 32, ActiveColor, ActiveColorSmooth, 16);
              tftPrint(ALEFT, radio.eon[i + y].ps.c_str(), 46, 48 + (15 * i), RDSDropoutColor, RDSDropoutColorSmooth, 16);
            }
            eonpsold[i + y] = radio.eon[i + y].ps;
          }

          const uint16_t mapped[3] = {radio.eon[i + y].mappedfreq, radio.eon[i + y].mappedfreq2, radio.eon[i + y].mappedfreq3};
          unsigned int *mappedold[3] = {&mappedfreqold[i + y], &mappedfreqold2[i + y], &mappedfreqold3[i + y]};
          const char *mappedlabel[3] = {"MF", "MF2", "MF3"};
          const int mappedlabelx[3] = {125, 168, 213};
          const int mappedx[3] = {121, 166, 211};
          for (byte k = 0; k < 3; k++) {
            if (mapped[k] == *mappedold[k]) continue;
            char freqtext[10];
            if (*mappedold[k] > 0) {
              dtostrf(*mappedold[k] / 100.0, 5, 1, freqtext);
              tftPrint(ALEFT, freqtext, mappedx[k], 48 + (15 * i), BackgroundColor, BackgroundColor, 16);
            }
            if (mapped[k] > 0) {
              tftPrint(ALEFT, mappedlabel[k], mappedlabelx[k], 32, ActiveColor, ActiveColorSmooth, 16);
              dtostrf(mapped[k] / 100.0, 5, 1, freqtext);
              tftPrint(ALEFT, freqtext, mappedx[k], 48 + (15 * i), RDSDropoutColor, RDSDropoutColorSmooth, 16);
            }
            *mappedold[k] = mapped[k];
          }

          uint8_t pty = radio.eon[i + y].ptyset ? radio.eon[i + y].pty : 254;
          if (eonptyold[i + y] != pty) {
            tft.fillRect(291, 48 + (15 * i), 24, 16, BackgroundColor);
            if (pty != 254) tftPrint(ARIGHT, String(pty), 311, 48 + (15 * i), RDSColor, RDSColorSmooth, 16);
            eonptyold[i + y] = pty;
          }

          if (eontaold[i + y] != (int8_t)radio.eon[i + y].ta) {
            tftPrint(ACENTER, "O", 253, 48 + (15 * i), radio.eon[i + y].ta ? RDSColor : BackgroundColor, radio.eon[i + y].ta ? RDSColorSmooth : BackgroundColor, 16);
            eontaold[i + y] = radio.eon[i + y].ta;
          }
          if (eontpold[i + y] != (int8_t)radio.eon[i + y].tp) {
            tftPrint(ACENTER, "O", 278, 48 + (15 * i), radio.eon[i + y].tp ? RDSColor : BackgroundColor, radio.eon[i + y].tp ? RDSColorSmooth : BackgroundColor, 16);
            eontpold[i + y] = radio.eon[i + y].tp;
          }
        }
        AFCursorDraw();                                                                          // The text sprites above may have clipped the frame
      }
    }
  }
  if (radio.rds.hasAID) {
    if (aid_counterold != radio.rds.aid_counter) {
      String AIDStringTemp = "";
      char id[5];

      for (int y = 0; y < radio.rds.aid_counter; y++) {
        bool aidProcessed = false;

        for (int i = 0; i < (int)(sizeof(oda_app_ids) / sizeof(oda_app_ids[0])); i++) {
          if (radio.rds.aid[y] == oda_app_ids[i]) {
            if (!aidProcessed) {
              for (int z = 0; z < 4; z++) {
                uint8_t nibble = (radio.rds.aid[y] >> (4 * (3 - z))) & 0xF;
                if (nibble < 10) {
                  id[z] = nibble + '0';
                } else {
                  id[z] = nibble - 10 + 'A';
                }
              }
              id[4] = '\0';

              AIDStringTemp += String(id);
              AIDStringTemp += ": ";
              AIDStringTemp += oda_app_names[i];

              aidProcessed = true;
            }
            break;
          }
        }

        if (aidProcessed && y < radio.rds.aid_counter - 1) {
          AIDStringTemp += " | ";
        }
      }
      aid_counterold = radio.rds.aid_counter;

      if (AIDStringTemp != AIDStringold) {
        AIDString = String(textUI(33)) + "  -  " + String(textUI(79)) + ": " + AIDStringTemp + "       ";
        AIDWidth = FullLineSprite.textWidth(AIDString);
        AIDStringold = AIDString;
      }
    }

    if (FullLineSprite.textWidth(radio.trimTrailingSpaces(AIDString)) < 270) {
      xPos = 0;
      FullLineSprite.fillSprite(BackgroundColor);
      FullLineSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
      FullLineSprite.drawString(AIDString, xPos, 2);
      FullLineSprite.pushSprite(5, 220);
    } else {
      if (millis() - rtticker >= 5) {
        if (xPos < -AIDWidth) xPos = 0;
        if (xPos == 0) {
          if (millis() - rttickerhold >= 2000) {
            xPos--;
            rttickerhold = millis();
          }
        } else {
          xPos--;
          rttickerhold = millis();
        }
        FullLineSprite.fillSprite(BackgroundColor);
        FullLineSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
        FullLineSprite.drawString(AIDString, xPos, 2);
        FullLineSprite.drawString(AIDString, xPos + AIDWidth, 2);
        FullLineSprite.pushSprite(5, 220);
        rtticker = millis();
      }
    }
  }
}

// Group decoder on the RDS statistics screen (discussion #992). The encoder moves a cursor over
// the 32 group labels; with a group selected the raw data row at the bottom shows only that
// group, and a press on the encoder opens a popup with the last group of that type in hex,
// binary, decimal and ASCII. Block A is just the PI and the first five bits of block B are the
// group type, so the binary and decimal rows leave those out. Blocks C and D are split into
// their two bytes, as RDS Spy does, and the ASCII row uses the RDS character table.
byte statgroup = STAT_NONE;
bool statpopup;
static uint16_t statA, statB, statC, statD;
static unsigned long statcountold;
static String statrowold[7];

static String StatName(byte g) {
  return String(g / 2) + (g & 1 ? "B" : "A");
}

static void StatLabel(byte g, bool selected) {
  const uint16_t x = 10 + 80 * (g / 8), y = 56 + 20 * (g % 8);
  tft.fillRoundRect(x - 2, y - 1, 32, 18, 2, selected ? ActiveColor : BackgroundColor);
  tftPrint(ALEFT, StatName(g), x, y, selected ? BackgroundColor : ActiveColor, selected ? ActiveColor : ActiveColorSmooth, 16);
}

void StatCursorDraw() {
  statpopup = false;
  if (statgroup != STAT_NONE) StatLabel(statgroup, true);
}

static String StatHex(uint16_t v) {
  String s = String(v, HEX);
  s.toUpperCase();
  while (s.length() < 4) s = "0" + s;
  return s;
}

static String StatBits(uint16_t v, byte bits) {
  String s;
  for (int i = bits - 1; i >= 0; i--) s += (v >> i) & 1 ? '1' : '0';
  return s;
}

// The live rows of the popup: count, hex, the three blocks in binary, decimal and ASCII.
static void StatPopupRows() {
  String row[7];
  row[0] = String(radio.rds.blockcounter[statgroup]) + "x";
  if (statcountold) {
    row[1] = StatHex(statA) + " " + StatHex(statB) + " " + StatHex(statC) + " " + StatHex(statD);
    row[2] = "TP " + String((statB >> 10) & 1) + "  PTY " + StatBits((statB >> 5) & 31, 5) + "  " + StatBits(statB & 31, 5);
    row[3] = StatBits(statC >> 8, 8) + " " + StatBits(statC & 0xFF, 8);
    row[4] = StatBits(statD >> 8, 8) + " " + StatBits(statD & 0xFF, 8);
    row[5] = String(statB & 31) + "  " + String(statC >> 8) + " " + String(statC & 0xFF) + "  " + String(statD >> 8) + " " + String(statD & 0xFF);
    char raw[4] = {char(statC >> 8), char(statC & 0xFF), char(statD >> 8), char(statD & 0xFF)};
    row[6] = radio.rdsBytesToUTF8(raw, 4);
  }
  tftReplace(ARIGHT, statrowold[0], row[0], 302, 50, ActiveColor, ActiveColorSmooth, BackgroundColor, 16);
  for (byte i = 1; i < 7; i++) tftReplace(ALEFT, statrowold[i], row[i], 70, 54 + 18 * i, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
  for (byte i = 0; i < 7; i++) statrowold[i] = row[i];
}

static void StatPopupDraw() {
  tft.fillRoundRect(10, 44, 300, 152, 5, BackgroundColor);
  tft.drawRoundRect(10, 44, 300, 152, 5, ActiveColor);
  tftPrint(ALEFT, StatName(statgroup), 18, 50, RDSColor, RDSColorSmooth, 16);
  const char* const names[] = {"HEX", "B", "C", "D", "DEC", "ASCII"};
  for (byte i = 0; i < 6; i++) tftPrint(ALEFT, names[i], 18, 72 + 18 * i, ActiveColor, ActiveColorSmooth, 16);
  for (byte i = 0; i < 7; i++) statrowold[i] = "";
  StatPopupRows();
}

static void StatCapture() {
  statA = radio.rds.rdsA;
  statB = radio.rds.rdsB;
  statC = radio.rds.rdsC;
  statD = radio.rds.rdsD;
  statcountold = radio.rds.blockcounter[statgroup];
  if (statpopup) StatPopupRows();
}

static void StatSelect(byte g) {
  if (statgroup != STAT_NONE && !statpopup) StatLabel(statgroup, false);
  statgroup = g;
  statcountold = 0;
  if (g != STAT_NONE && !statpopup) StatLabel(g, true);
}

void StatCursorMove(bool up) {
  if (statpopup) return;
  StatSelect((statgroup + (up ? 1 : STAT_NONE)) % (STAT_NONE + 1));
}

// The grid under the popup, drawn again from the counters.
static void StatGridDraw() {
  tft.fillRect(10, 44, 300, 152, BackgroundColor);
  tft.drawLine(0, 50, 320, 50, FrameColor);
  for (uint16_t x = 80; x <= 240; x += 80) tft.drawLine(x, 50, x, 218, FrameColor);
  for (byte g = 0; g < 32; g++) {
    StatLabel(g, g == statgroup);
    const uint16_t xpos = 60 + 80 * (g / 8), ypos = 56 + 20 * (g % 8);
    bool seen = radio.rds.blockcounter[g] > 0;
    float perc = radio.processed_rdsblocks ? (radio.rds.blockcounter[g] * 100.0f) / radio.processed_rdsblocks : 0;
    char buf[6];
    dtostrf(perc, 0, 1, buf);
    tftPrint(ARIGHT, buf, xpos, ypos, seen ? PrimaryColor : GreyoutColor, seen ? PrimaryColorSmooth : BackgroundColor, 16);
    tftPrint(ACENTER, "%", xpos + 10, ypos, seen ? ActiveColor : GreyoutColor, seen ? ActiveColorSmooth : BackgroundColor, 16);
    blockcounterold[g] = radio.rds.blockcounter[g];
    processed_rdsblocksold[g] = radio.processed_rdsblocks;
  }
}

void StatGroupClose() {
  if (!statpopup) return;
  statpopup = false;
  cueBack();
  StatGridDraw();
}

void StatGroupToggle() {
  if (statpopup) {
    StatGroupClose();
  } else if (statgroup != STAT_NONE) {
    statpopup = true;
    cueOpen();
    StatPopupDraw();
  }
}

// Touch: a tap on a group label selects it and opens the popup, a tap closes the popup.
void StatTouch(uint16_t x, uint16_t y) {
  if (statpopup) {
    StatGroupClose();
    return;
  }
  if (x < 8 || y < 54 || y >= 214) return;
  byte col = (x - 8) / 80;
  if (col > 3) col = 3;
  StatSelect(col * 8 + (y - 54) / 20);
  StatGroupToggle();
}

void ShowRDSStatistics() {
  if (RDSstatus && radio.processed_rdsblocks > 0 &&
      !radio.rds.rdsAerror && !radio.rds.rdsBerror &&
      !radio.rds.rdsCerror && !radio.rds.rdsDerror) {

    if (processed_rdsblocksold[32] != radio.processed_rdsblocks) {
      tftReplace(ARIGHT, String(processed_rdsblocksold[32]), String(radio.processed_rdsblocks),
                 318, 222, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
      processed_rdsblocksold[32] = radio.processed_rdsblocks;
    }

    const uint8_t rdsYpos[] PROGMEM = {56, 76, 96, 116, 136, 156, 176, 196};    // Rows, the same for every column of 8 groups

    uint8_t rb = radio.rdsblock;                                              // Group type of the last group, 0 (0A) to 31 (15B)

    if (rb == statgroup && statcountold != radio.rds.blockcounter[rb]) StatCapture();           // The selected group: keep its last data

    if (!statpopup) {
    uint16_t xpos, xposPct;
    if      (rb <= RDS_GROUP_3B )  {
      xpos =  60;
      xposPct =  70;
    }
    else if (rb <= RDS_GROUP_7B )  {
      xpos = 140;
      xposPct = 150;
    }
    else if (rb <= RDS_GROUP_11B)  {
      xpos = 220;
      xposPct = 230;
    }
    else                           {
      xpos = 300;
      xposPct = 310;
    }

    uint8_t ypos = pgm_read_byte(&rdsYpos[rb & 0x07]);

    static int16_t lastX = -1, lastY = -1;                                    // Dot of the group drawn last, -1 = none yet

    if (blockcounterold[rb] != radio.rds.blockcounter[rb]) {
      float oldPerc = processed_rdsblocksold[rb] ? (blockcounterold[rb] * 100.0f) / processed_rdsblocksold[rb] : 0;
      float newPerc = radio.processed_rdsblocks ? (radio.rds.blockcounter[rb] * 100.0f) / radio.processed_rdsblocks : 0;

      char oldBuf[6], newBuf[6];
      dtostrf(oldPerc, 0, 1, oldBuf);
      dtostrf(newPerc, 0, 1, newBuf);

      if (lastX >= 0 && (lastX != xpos || lastY != ypos)) {
        tft.fillCircle(lastX - 55, lastY + 7, 2, SignificantColor);
      }

      tftReplace(ARIGHT, oldBuf, newBuf, xpos, ypos,
                 PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
      tftPrint(ACENTER, "%", xposPct, ypos,
               ActiveColor, ActiveColorSmooth, 16);

      tft.fillCircle(xpos - 55, ypos + 7, 2, InsignificantColor);

      lastX = xpos;
      lastY = ypos;

      blockcounterold[rb]        = radio.rds.blockcounter[rb];
      processed_rdsblocksold[rb] = radio.processed_rdsblocks;
    }
    }

    String HexString;
    HexString = String(((radio.rds.rdsA >> 12) & 0xF), HEX) +
                String(((radio.rds.rdsA >> 8)  & 0xF), HEX) +
                String(((radio.rds.rdsA >> 4)  & 0xF), HEX) +
                String(( radio.rds.rdsA        & 0xF), HEX) + " ";

    HexString += String(((radio.rds.rdsB >> 12) & 0xF), HEX) +
                 String(((radio.rds.rdsB >> 8)  & 0xF), HEX) +
                 String(((radio.rds.rdsB >> 4)  & 0xF), HEX) +
                 String(( radio.rds.rdsB        & 0xF), HEX) + " ";

    HexString += String(((radio.rds.rdsC >> 12) & 0xF), HEX) +
                 String(((radio.rds.rdsC >> 8)  & 0xF), HEX) +
                 String(((radio.rds.rdsC >> 4)  & 0xF), HEX) +
                 String(( radio.rds.rdsC        & 0xF), HEX) + " ";

    HexString += String(((radio.rds.rdsD >> 12) & 0xF), HEX) +
                 String(((radio.rds.rdsD >> 8)  & 0xF), HEX) +
                 String(((radio.rds.rdsD >> 4)  & 0xF), HEX) +
                 String(( radio.rds.rdsD        & 0xF), HEX);

    HexString.toUpperCase();

    // With a group selected only that group is shown
    if (HexString != HexStringold && (statgroup == STAT_NONE || rb == statgroup)) {
      tftReplace(ACENTER, HexStringold, HexString,
                 160, 222, ActiveColor, ActiveColorSmooth, BackgroundColor, 16);
      HexStringold = HexString;
    }
  }

  if (radio.processed_rdsblocks > 0 && !dropout) {
    const uint8_t xErr[4] = {86, 124, 162, 200};
    const bool errors[4] = {radio.rds.rdsAerror, radio.rds.rdsBerror,
                            radio.rds.rdsCerror, radio.rds.rdsDerror
                           };

    for (uint8_t i = 0; i < 4; i++) {
      tft.fillCircle(xErr[i], 41, 5,
                     errors[i] ? SignificantColor : InsignificantColor);
    }

    // Error level per block: 0 = clean, 1 = small, 2 = medium, 3 = big
    int errA = (radio.rds.rdsErr >> 14) & 0x03;
    int errB = ((radio.rds.rdsErr >> 8) & 0b00110000) >> 4;
    int errC = ((radio.rds.rdsErr >> 8) & 0b00001100) >> 2;
    int errD = ((radio.rds.rdsErr >> 8) & 0b00000011);

    const int weights[4] = {0, 2, 6, 12};                                     // Estimated error bits per level
    int errorBits = weights[errA] + weights[errB] + weights[errC] + weights[errD];
    int totalBits = 4 * 26;                                                   // Bits in an RDS group

    float ber = (float)errorBits / (float)totalBits;
    ber = sqrt(ber);                                                          // Makes small errors show stronger
    if (ber > 1.0) ber = 1.0;

    float alpha = 0.05;
    smoothBER = (1.0 - alpha) * smoothBER + alpha * ber;

    int berPercent = (int)(smoothBER * 100.0);

    if (berPercentold != berPercent) {
      tftReplace(ARIGHT, String(berPercentold) + "%", String(berPercent) + "%",
                 318, 34, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
      berPercentold = berPercent;
    }
  }
}