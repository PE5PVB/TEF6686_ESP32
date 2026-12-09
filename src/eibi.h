#ifndef EIBI_H
#define EIBI_H

// EiBi shortwave schedule (http://www.eibispace.de/): downloaded over WiFi,
// stored compactly in SPIFFS and shown on the LW/MW/SW screen for the tuned frequency.

#include <Arduino.h>

bool EibiAvailable();                              // a schedule file is present
String EibiSeason();                               // e.g. "B26", "--" without a schedule
String EibiUpdated();                              // e.g. "Dec 05, 2026"
bool EibiDownload(void (*progress)(byte percent)); // fetch eibi.txt and convert it, blocking
byte EibiLastError();                              // reason of the last failed download, see eibi.cpp
String EibiErrorDetail();                          // extra information for some failures
unsigned long EibiFreeBytes();                     // free space in SPIFFS
void EibiInvalidate();                             // the main screen was rebuilt, redraw the station info
void EibiClear();                                  // band change: wipe the station info from the screen
void EibiShow();                                   // call regularly from GetData() while on an AM band

#endif
