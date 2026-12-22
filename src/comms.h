#ifndef COMMS_H
#define COMMS_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "tft_panel.h"
#include <WiFiClient.h>
#include "TEF668X.h"
#include <WiFi.h>
#include <Hash.h>
#include "WiFiConnect.h"

extern bool advancedRDS;
extern void ResetBatteryIndicator();
extern bool afscreen;
extern bool aftest;
extern bool autosquelch;
extern bool Data_Accelerator;
extern bool direction;
extern bool externaltune;
extern bool fullsearchrds;
extern bool menu;
void RDSSpyReset();                                                                             // The RESET line for RDS Spy, now
void RDSSpyCheck();                                                                             // And when the frequency changed without one
void RDSSpyAccept();                                                                            // The frequency was set by RDS Spy: no RESET for it
extern bool RDSSPYTCP;
extern bool RDSSPYUSB;
extern bool RDSstatus;
extern bool scandxmode;
extern bool screenmute;
extern bool seek;
extern bool softmuteam;
extern bool softmutefm;
extern bool SQ;
extern bool StereoToggle;
extern bool store;
extern bool usesquelch;
extern bool wifi;
extern bool wificonnected;
extern bool wifiStaticIP;
extern uint32_t wifiIP;
extern uint32_t wifiGateway;
extern uint32_t wifiSubnet;
extern bool XDRGTKTCP;
extern bool XDRGTKUSB;
extern bool XDRGTKMuteScreen;
extern bool XDRScan;
extern bool XDRMute;
extern byte band;
extern byte BWset;
extern byte EQset;
extern byte fmscansens;
extern byte iMSset;
extern byte language;
extern byte memorypos;
extern byte scanhold;
extern byte stepsize;
extern byte fmdeemphasis;
extern byte fmagc;
extern byte amagc;
extern byte BWsetFM;
extern void BWLoad();
bool AirBandAvailable();
byte &BWsetOfBand();
extern byte subnetclient;
extern byte TEF;
extern byte tunemode;
extern char buff[17];
extern int ActiveColor;
extern int ActiveColorSmooth;
extern int BackgroundColor;
extern int DeEmphasis;
extern int GreyoutColor;
extern int PrimaryColor;
extern int PrimaryColorSmooth;
extern int RDSColor;
extern int RDSColorSmooth;
extern int Squelch;
extern int Stereostatus;
extern int16_t OStatus;
extern int16_t SStatus;
extern int8_t LowLevelSet;
extern int8_t VolSet;
extern IPAddress remoteip;
extern String XDRGTK_key;
extern uint16_t BW;
extern uint16_t MStatus;
extern uint16_t USN;
extern uint16_t WAM;
extern int8_t CN;
extern unsigned int ConverterSet;
extern unsigned int frequency;
extern unsigned int frequency_OIRT;
extern unsigned int frequency_AIR;
extern unsigned int AIRLowEdgeSet;
extern unsigned int AIRHighEdgeSet;
extern unsigned int frequency_LW;
extern unsigned int frequency_AM;
extern unsigned int frequency_MW;
extern unsigned int frequency_SW;
extern unsigned int frequencyold;
extern unsigned int HighEdgeOIRTSet;
extern unsigned int LowEdgeOIRTSet;
extern unsigned int HighEdgeSet;
extern unsigned int LowEdgeSet;
extern unsigned int LWHighEdgeSet;
extern unsigned int LWLowEdgeSet;
extern unsigned int MWHighEdgeSet;
extern unsigned int MWLowEdgeSet;
extern unsigned int SWHighEdgeSet;
extern unsigned int SWLowEdgeSet;
extern unsigned long aftimer;

extern TFTPanel tft;
extern void drawIcon(int x, int y, const uint8_t *mask, int w, int h, int color);
extern TEF6686 radio;
extern WiFiClient RemoteClient;
void TcpPrint(const String &text);  // non-blocking output to the TCP client
extern WiFiUDP Udp;
extern WiFiServer Server;
extern WebServer webserver;

void Communication();
void XDRGTKRoutine();
void passwordcrypt();
void tryWiFi();
void wifiPoll();

extern void DataPrint(String string);
extern void ShowFreq(int mode);
extern void SelectBand();
extern void doBW();
void AnnounceFreq();
extern void BuildDisplay();
extern void BuildAdvancedRDS();
extern void Seek(bool mode);
extern void doStereoToggle();
extern void MuteScreen(bool setting);
extern void updateiMS();
extern void updateEQ();
extern void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize);
extern void showAutoSquelch(bool mode);
extern void ShowStepSize();
extern void startFMDXScan();
extern void cancelDXScan();
extern void printLogbookCSV();
extern void NTPupdate();
extern void BuildMenu();
extern byte menupage;
extern void handleRoot();
extern void handleDownloadCSV();
extern void handleLogo();
extern void TuneUp();
extern void TuneDown();
extern void ShowTuneMode();
extern const char* textUI(uint16_t number);
#endif