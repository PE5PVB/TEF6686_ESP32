#ifndef MENUGRAPHICS_H
#define MENUGRAPHICS_H
#include <Arduino.h>

#ifdef SPEECH_SINGLE_THEME            // speech build: the Whiteout theme images are gone
#define bwselector_wo bwselector
#define touchselback_wo touchselback
#define selector_wo selector
#define popupbackground_wo popupbackground
#define configurationbackground_wo configurationbackground
#endif

extern const uint16_t bwselector_wo[];
extern const uint16_t bwselector[];
extern const uint16_t touchselback_wo[];
extern const uint16_t touchselback[];
extern const uint16_t selector[];
extern const uint16_t selector_wo[];
extern const uint16_t popupbackground[];
extern const uint16_t popupbackground_wo[];
extern const uint16_t configurationbackground[];
extern const uint16_t configurationbackground_wo[];

#endif
