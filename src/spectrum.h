#ifndef SPECTRUM_H
#define SPECTRUM_H

// Spectrum view: a sweep of the band drawn on the main screen, one bin per pixel column.
// Opened with BW + MODE. Based on the spectrum display contributed for the Deepelec DP-666.

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "tft_panel.h"
#include "TEF668X.h"

extern bool spectrumvisible;                                                                    // The plot is on the main screen

bool SpectrumOpen();
bool SpectrumSWGrid();                                                                          // Main screen: the short wave metre band grid (BW + BAND, or a tap on the label)                                                                            // BW + MODE on the main screen; false when the screen is busy
bool SpectrumLoop();                                                                            // Top of loop(): input and sweep; true when the rest of the loop must be skipped
bool SpectrumLoopEnd();                                                                         // Before the key handling: housekeeping; true while the plot is visible
void SpectrumTouch(uint16_t x, uint16_t y);                                                     // Touch on the main screen while the plot is visible
bool SpectrumCovers();                                                                          // The plot hides the meters, so their routines must not draw
void SpectrumDXStart();                                                                         // DX scan started: snapshot sweep, then the scan fills the plot
void SpectrumDXShow();                                                                          // BW + MODE during a DX scan: bring the plot back on screen
void SpectrumDXSample();                                                                        // A DX scan reading for the plot

extern TFTPanel tft;
extern TEF6686 radio;
extern TFT_eSprite FullLineSprite;

extern bool advancedRDS;
extern bool afscreen;
extern bool batteryWarningActive;
extern bool BWreset;
extern bool dropout;
extern bool fullsearchrds;
extern bool keylock;
extern bool leave;
extern bool lwmwstepsize;
extern bool memorystore;
extern bool menu;
extern bool rdsstatscreen;
extern bool RDSstatus;
extern bool scandxmode;
extern bool screenmute;
extern bool SQ;
extern bool store;
extern bool touchrepeat;
extern bool tuned;
extern bool XDRGTKTCP;
extern bool XDRGTKUSB;
extern bool XDRMute;
extern bool XDRScan;
extern byte band;
extern byte BWset;
extern byte fmdefaultstepsize;
extern byte fmscansens;
extern byte hardwaremodel;
extern byte scanstart;
extern byte scanstop;
extern byte stepsize;
extern byte tunemode;
extern byte unit;
extern int freq_in;
extern volatile int rotary;
extern int16_t MP;
extern int16_t OStatus;
extern int16_t SStatus;
extern int16_t US;
extern int8_t CN;
extern uint16_t USN;
extern uint16_t WAM;
extern String PTYold;
extern unsigned int ConverterSet;
extern unsigned int frequency;
extern unsigned int frequency_AM;
extern unsigned int frequency_OIRT;
extern unsigned int frequency_MIBand_160M;
extern unsigned int frequency_MIBand_120M;
extern unsigned int frequency_MIBand_90M;
extern unsigned int frequency_MIBand_75M;
extern unsigned int frequency_MIBand_60M;
extern unsigned int frequency_MIBand_49M;
extern unsigned int frequency_MIBand_41M;
extern unsigned int frequency_MIBand_31M;
extern unsigned int frequency_MIBand_25M;
extern unsigned int frequency_MIBand_22M;
extern unsigned int frequency_MIBand_19M;
extern unsigned int frequency_MIBand_16M;
extern unsigned int frequency_MIBand_15M;
extern unsigned int frequency_MIBand_13M;
extern unsigned int frequency_MIBand_11M;
extern unsigned int HighEdgeOIRTSet;
extern unsigned int HighEdgeSet;
extern unsigned int LowEdgeOIRTSet;
extern unsigned int LowEdgeSet;
extern unsigned int LWHighEdgeSet;
extern unsigned int LWLowEdgeSet;
extern unsigned int MWHighEdgeSet;
extern unsigned int MWLowEdgeSet;
extern unsigned int SWHighEdgeSet;
extern unsigned int SWLowEdgeSet;
extern unsigned long aftimer;
extern unsigned long scantimer;
extern unsigned long screensavertimer;
extern unsigned long tottimer;

extern int ActiveColor;
extern int ActiveColorSmooth;
extern int BackgroundColor;
extern int FrameColor;
extern int GreyoutColor;
extern int PrimaryColor;
extern int PrimaryColorSmooth;
extern int RDSColor;
extern int RDSColorSmooth;
extern int RDSDropoutColor;
extern int RDSDropoutColorSmooth;
extern int SecondaryColor;
extern int SecondaryColorSmooth;
extern int SignificantColor;

extern void AnnounceFreq();
extern void ApplyBandMatch(byte b, int freq);
extern void BuildDisplay();
extern void BWSelectorOpen();
extern void cancelDXScan();
extern void cueBack();
extern void cueOpen();
extern void DivdeSWMIBand();
extern void doBandToggle();
extern void doBW();
extern void doTuneMode();
extern void SelectBand();
extern void ShowFreq(int mode);
extern void ShowMemoryPos();
extern void ShowTuneMode();
extern void toggleiMSEQ();
extern const char* textUI(uint16_t number);
extern void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize);
#ifdef ATTAKY
extern bool AttakyTouchRead(uint16_t &x, uint16_t &y);
#endif

#endif
