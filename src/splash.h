#ifndef SPLASH_H
#define SPLASH_H

// Boot animation: the FM-DX logo is built up the same way as the PlutoRadio splash
// film, but drawn with the TFT_eSPI smooth graphics instead of a stored video, so it
// costs no flash. SplashIntro() draws the first frame (shown while the backlight ramps
// up), SplashPlay() runs the animation and returns when it has finished.
void SplashIntro(int centerY = 86);
// The last frame at once, for the About page: the logo with its centre at centerY (the text sits 44 px below it)
void SplashFinalFrame(int centerY);
// ready() is asked every step; once it says yes, show() draws below the animation and neither is called again
void SplashPlay(bool (*ready)() = nullptr, void (*show)() = nullptr);

#endif
