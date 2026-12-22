#ifndef SLIDESHOW_H
#define SLIDESHOW_H

#include <Arduino.h>

// The station logo over RDS2. Once the PI is known the radio looks on the streams 1 to 3; a thin line at the
// bottom of the PI box shows how much of a logo is there. A complete logo is kept in SPIFFS (logo_<PI>.png or
// .jpg) and the slideshow pictogram takes the place of the RDS logo. BW then shows it on the whole screen.

extern bool logoView;                                // The logo fills the screen

void LogoTick();                                     // From loop(): the search, the progress line and the pictogram
bool LogoLoop();                                     // Top of loop(): true while the logo is shown (keys taken here)
bool LogoAvailable();                                // A logo for the tuned station is in SPIFFS
bool LogoShow();                                     // False when there is none or it cannot be drawn
void LogoClose();                                    // Back to the main screen

#endif
