#ifndef SPEECH_H
#define SPEECH_H
#include <Arduino.h>

// Diagnostics on the serial port only with -DSPEECH_DEBUG (the port also carries XDR-GTK / RDS Spy data).
#ifdef SPEECH_DEBUG
#define DBG(...) Serial.printf(__VA_ARGS__)
#else
#define DBG(...) do {} while (0)
#endif

// Built-in screen reader voice for radios whose only ESP32-driven audio path is the TEF668x wave generator
// (the path of the audio cues), such as the DeepElec DP-666. eSpeak NG (English, voice variant "max") renders
// the text on core 0; the samples are played at 11025 per second through the offset field of the wave generator,
// written straight into the ESP32 I2C controller at 1 MHz. The radio audio pauses while the voice speaks.

void speechReserve();                       // first thing in setup(): eSpeak's own memory
void speechBegin();                         // after the tuner has started
void speechService();                       // from loop(): plays what has been rendered (blocks while speaking)
void speak(const String &text);             // the newest text replaces anything not yet spoken
void speechSayNow(const String &text);      // speaks and waits until it has been heard (before blocking work)
bool speechBusy();                          // something is queued, being rendered or playing
void speechStop();
void speechRepeat();                        // the last phrase again
String speechTakeEarly();                   // what was said before the engine started (boot messages)
void levelAMRun();                          // experimental AM detector from the signal level (air band)
void levelAMReset();                        // after retuning: the squelch learns the noise floor again
bool levelAMOpen();
void levelAMResponse(void (*gate)(bool), const uint16_t *tones, uint8_t count, int16_t *dB);                          // drop what is queued or playing
bool speechEnabled();
void speechSetEnabled(bool on);
void speechSetRate(int wordsPerMinute);     // 80 - 900 (above 450: eSpeak at 400 + sonic)
int speechRate();
void speechSetVolume(int percent);           // 25 - 100
int speechVolume();
void speechRestoreVolume();
void speechSetLithuanian(bool lt);          // voice: English (en+max) or Lithuanian (lt+max)
bool speechLithuanian();                 // a volume tried while browsing is dropped unless accepted
static const int speechVolumes[] = {25, 40, 55, 70, 85, 100};
static const byte SPEECH_VOLUME_COUNT = sizeof(speechVolumes) / sizeof(speechVolumes[0]);
byte speechVolumeIndex(int percent);

// Settings (Device settings: Speech, Speech rate); kept in the EEPROM bytes the removed games used.
static const int speechRates[] = {80, 100, 120, 140, 160, 180, 200, 220, 250, 280, 320, 360, 400, 450,
                                   500, 550, 600, 650, 700, 750, 800, 850, 900};   // above 450: sonic
static const byte SPEECH_RATE_COUNT = sizeof(speechRates) / sizeof(speechRates[0]);
byte speechRateIndex(int wpm);
void speechLoadSettings();       // at start-up, after EEPROM.begin()
void speechSaveSettings();
int speechSavedRate();

// Called while speaking, about every 10 ms: true stops the voice (knob turned, button pressed).
extern bool (*speechAbortCheck)();
// Called just before / after the voice plays (e.g. to take back an SSB volume boost so the voice keeps its level).
extern void (*speechBeforePlay)();
extern void (*speechAfterPlay)();
// Called about every 40 ms while the voice plays, with the I2C driver usable (1 MHz): keeps RDS coming in.
extern void (*speechMidPlay)();
void speechBusRelease();   // inside speechAbortCheck: lets Wire talk to another chip
void speechBusResume();

// ---- reading what the menus draw ---------------------------------------------------------------------------------
// A SpeechCapture in scope collects the text drawn through SPK(sprite).drawString(...); the outermost one speaks it
// when it goes out of scope. A SpeechCapture(false) inside one leaves out what is drawn in its scope (lines that are
// redrawn unselected). shortLine() reports the full text it shortened, so the voice says the whole label.
bool speechCapturing();                     // a SpeechCapture(true) is collecting
void speechCaptureAdd(const String &text);
void speechNoteShortened(const String &full, const String &shown);

class SpeechCapture {
 public:
  explicit SpeechCapture(bool active);
  ~SpeechCapture();
 private:
  bool active, muting;
};

template <class S> struct SpeechSprite {
  S &s;
  template <class T, class... A> int16_t drawString(const T &text, A... args) {
    if (speechCapturing()) speechCaptureAdd(String(text));
    return s.drawString(text, args...);
  }
};
#define SPK(sprite) SpeechSprite<decltype(sprite)>{sprite}

#endif
