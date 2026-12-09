#ifndef AUDIOCUES_H
#define AUDIOCUES_H
#include <Arduino.h>

// Audio feedback for blind and low-vision users (Audio settings). The setting is kept
// in EE_BYTE_EDGEBEEP: off, cues, cues with morse. The band edge beep and the scan
// beeps are part of it as before.
#define AUDIO_OFF   0
#define AUDIO_ON    1
#define AUDIO_MORSE 2
extern byte audiofeedback;

// A fixed vocabulary of short tones, played through the tone generator of the tuner:
//   cuePosition  tick, pitch rises with the position in a list (menu item, band, step size)
//   cueValue     tick, higher for up and lower for down (value in a popup)
//   cueOpen      two tones low to high: a menu, popup or selector opens
//   cueBack      two tones high to low: back, cancel or close without saving
//   cueOnOff     the same two tones for a setting that goes on or off
//   cueConfirm   one long tone: saved or applied
//   cueError     low buzz: refused
//   cueDigit     tick, pitch per digit 0 - 9 (keypad entry); the digit itself in morse mode
void cuePosition(byte index, byte count);
void cueAudioFeedback(byte previousMode);  // includes an audible transition to Off
void cueValue(bool up);
void cueOpen();
void cueBack();
void cueOnOff(bool on);
void cueConfirm();
void cueError();
void cueDigit(byte digit);
void cueBackspace();  // short tick below all keypad digit pitches

// Morse (on + morse only): digits, letters, point and space. The text plays from loop()
// through morseStep(), so the radio keeps running; any cue or morseStop() cuts it short.
void morseSend(const String &text);
void morseStep();
void morseStop();

#endif
