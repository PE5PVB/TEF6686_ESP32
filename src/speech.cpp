// Built-in voice through the TEF668x wave generator offset (see speech.h).
//
// How it was found (DeepElec DP-666, 2026-11-28): the ESP32 has no audio output on that board and the TEF I2S
// input is wired to test points only, but Cmd_Set_WaveGen {mode, offset, ...} with a changing offset plays as audio.
// A 7-byte {mode, offset} command written straight into the I2C controller at 1 MHz takes about 86 us, so 11025
// samples per second fit (11671 measured); Arduino Wire reaches about 6300.
//
// eSpeak NG: espeak-ng/espeak-ng through pschatzmann/arduino-espeak-ng (GPLv3); English-only data in speech_data.h.
#include "speech.h"
#include <Wire.h>
#include <EEPROM.h>
#include "hal/i2c_ll.h"
#include "soc/i2c_struct.h"
#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "FileSystems.h"
#include "espeak.h"
#include "libespeak-ng/mem_alloc.h"
#include "speech_data.h"
#include "TEF668X.h"

extern TEF6686 radio;

bool (*speechAbortCheck)() = nullptr;
void (*speechBeforePlay)() = nullptr;
void (*speechAfterPlay)() = nullptr;
void (*speechMidPlay)() = nullptr;

static const uint8_t TEF_ADDR = 0x64;
static const uint32_t RATE = 11025;   // samples per second to the TEF
static const int32_t PEAK = 24000;    // offset peak (owner's choice in the DP-666 tests)

static bool enabled = true;
static volatile bool wantLithuanian = false, appliedLithuanian = false;
static volatile int volumePct = 100;       // speech level, applied to the samples
static int savedVolume = 100;
static volatile bool engineFailed = false;
static volatile int wantedRate = 200, appliedRate = 0;

// ---- TEF wave generator -----------------------------------------------------------------------------------------
static void fillCmd(uint8_t *b, int16_t mode, int16_t offset, int16_t amp = -600, int16_t f = 20) {
  const int16_t v[6] = {mode, offset, amp, f, amp, f};
  b[0] = TEF_AUDIO; b[1] = Cmd_Set_WaveGen; b[2] = 1;
  for (int i = 0; i < 6; i++) { b[3 + 2 * i] = (uint8_t)(v[i] >> 8); b[4 + 2 * i] = (uint8_t)v[i]; }
}

static uint8_t wireWrite(const uint8_t *b, uint8_t len) {
  Wire.beginTransmission(TEF_ADDR);
  Wire.write(b, len);
  return Wire.endTransmission();
}

static int16_t lastSample = 0;

static bool fastWrite(const uint8_t *b, uint8_t len) {
  i2c_dev_t *hw = &I2C0;
  i2c_ll_txfifo_rst(hw);
  uint8_t addr = TEF_ADDR << 1;
  i2c_ll_write_txfifo(hw, &addr, 1);
  i2c_ll_write_txfifo(hw, b, len);
  i2c_ll_hw_cmd_t c0 = {}, c1 = {}, c2 = {};
  c0.op_code = I2C_LL_CMD_RESTART;
  c1.op_code = I2C_LL_CMD_WRITE; c1.ack_en = 1; c1.byte_num = len + 1;
  c2.op_code = I2C_LL_CMD_STOP;
  i2c_ll_master_write_cmd_reg(hw, c0, 0);
  i2c_ll_master_write_cmd_reg(hw, c1, 1);
  i2c_ll_master_write_cmd_reg(hw, c2, 2);
  hw->int_clr.val = 0xffffffff;
  i2c_ll_start_trans(hw);
  uint32_t t0 = micros();
  for (;;) {
    uint32_t raw = hw->int_raw.val;
    if (raw & ((1u << 10) | (1u << 8) | (1u << 5))) return false;  // ack_err, time_out, arbitration_lost
    if (raw & (1u << 7)) return true;                                // trans_complete
    if (micros() - t0 > 2000) return false;
  }
}

static void setInput(int16_t source) { devTEF_Set_Cmd(TEF_AUDIO, Cmd_Set_Input, 5, source); }

// ---- ring buffer: core 0 writes, core 1 reads -------------------------------------------------------------------
static const uint32_t RB = 4096;    // 0.37 s: eSpeak renders 3-4 times faster than real time
static int16_t ring[RB];
static volatile uint32_t ringHead = 0, ringTail = 0;
static volatile uint32_t wantId = 0, renderId = 0;   // the text that should be heard / the text being rendered
static volatile bool synthBusy = false;
static volatile uint32_t renderedId = 0;   // the last text eSpeak has finished

static inline uint32_t ringFill() { return ringHead - ringTail; }
static inline bool renderWanted() { return renderId == wantId; }

static void ringPush(int16_t s) {
  while (ringFill() >= RB - 1) {
    if (!renderWanted()) return;
    vTaskDelay(1);
  }
  if (!renderWanted()) return;
  ring[ringHead % RB] = s;
  __sync_synchronize();
  ringHead = ringHead + 1;
}

// ---- eSpeak output: 22050 Hz -> 11025 Hz, high-passed and levelled ---------------------------------------------
class TefSink : public Print {
 public:
  TefSink() {
    const float fc = 4600.0f / 22050.0f;   // 31-tap windowed-sinc low-pass for the 2:1 decimation
    float sum = 0;
    for (int i = 0; i < TAPS; i++) {
      float n = i - (TAPS - 1) / 2.0f;
      float sinc = n == 0 ? 2 * fc : sinf(2 * PI * fc * n) / (PI * n);
      float win = 0.42f - 0.5f * cosf(2 * PI * i / (TAPS - 1)) + 0.08f * cosf(4 * PI * i / (TAPS - 1));
      h[i] = sinc * win; sum += h[i];
    }
    for (int i = 0; i < TAPS; i++) h[i] /= sum;
  }
  void reset() { haveLow = false; phase = 0; hpX = hpY = 0; env = 0; for (float &v : hist) v = 0; pos = 0; }
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t *buf, size_t len) override {
    if (!renderWanted()) return len;       // superseded: drop the rest of this text
    for (size_t i = 0; i < len; i++) {
      if (!haveLow) { low = buf[i]; haveLow = true; continue; }
      haveLow = false;
      sample((int16_t)(low | (buf[i] << 8)));
    }
    return len;
  }

 private:
  static const int TAPS = 31;
  float h[TAPS], hist[TAPS] = {0};
  int pos = 0, phase = 0;
  uint8_t low = 0; bool haveLow = false;
  float hpX = 0, hpY = 0, env = 0;

  void sample(int16_t s) {
    float x = s;
    float y = 0.979f * (hpY + x - hpX);   // high-pass about 150 Hz
    hpX = x; hpY = y;
    hist[pos] = y; pos = (pos + 1) % TAPS;
    if (++phase & 1) return;               // every second output: 11025/s
    float acc = 0;
    for (int i = 0, p = pos; i < TAPS; i++, p = (p + 1) % TAPS) acc += h[i] * hist[p];
    float a = fabsf(acc);                  // leveller: fast attack, slow release, then a hard ceiling
    env = a > env ? a : env * 0.9995f;
    float gain = PEAK * 0.85f / (env > 1500 ? env : 1500);
    if (gain > 6) gain = 6;
    int32_t o = (int32_t)(acc * gain);
    if (o > PEAK) o = PEAK; else if (o < -PEAK) o = -PEAK;
    o = o * volumePct / 100;
    ringPush((int16_t)o);
  }
};

static TefSink sink;
static file_systems::FileSystemMemory speechFs{"/mem"};
static ESpeakFiles espeak(sink, "/mem/data");
static QueueHandle_t textQueue = nullptr;
struct SpeechText { uint32_t id; char s[200]; };

static const uint32_t MIN_BLOCK = 8192, MIN_FREE = 24576;

static const size_t ARENA_BYTES = 52 * 1024;   // eSpeak's own memory (see mem_alloc.c); measured: 38 KB kept + 6.5 KB per phrase
static uint8_t *arenaBuf = nullptr;

// At the very start of setup(), while the heap is still in one piece.
void speechReserve() {
  if (!arenaBuf) arenaBuf = (uint8_t *)heap_caps_malloc(ARENA_BYTES, MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
  DBG("[speech] arena %s (%u bytes)\n", arenaBuf ? "reserved" : "NOT reserved", (unsigned)ARENA_BYTES);
}

static void synthTask(void *) {
  DBG("[speech] task started on core %d\n", xPortGetCoreID());
  if (arenaBuf) espeak_SetArena(arenaBuf, ARENA_BYTES);
  for (const SpeechDataFile &f : speechDataFiles) speechFs.add(f.path, f.data, f.size);
  static const char emptyConfig[] = "\n";            // eSpeak looks for a config file; an empty one, no warning
  speechFs.add("/mem/data/config", emptyConfig, 1);
  DBG("[speech] %u data files added, calling begin\n", (unsigned)(sizeof speechDataFiles / sizeof speechDataFiles[0]));
  bool ok = espeak.begin(60);
  DBG("[speech] begin returned %d\n", ok);
  ok = ok && espeak.setVoice("en+max");
  DBG("[speech] eSpeak NG %s, free heap %u, largest block %u\n", ok ? "ready" : "FAILED", ESP.getFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  if (!ok) {                               // not enough memory: the radio carries on without the voice
    engineFailed = true;
    enabled = false;
    vTaskDelete(nullptr);
  }
  SpeechText t;
  for (;;) {
    if (xQueueReceive(textQueue, &t, portMAX_DELAY) != pdTRUE) continue;
    if (t.id != wantId) continue;
    // eSpeak asserts (and the radio restarts) when an allocation fails, so a phrase only starts with room for it
    // a phrase needs about 6.5 KB beyond what eSpeak keeps; the system heap is only the fallback
    if (espeak_ArenaFree() < 8192 && (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < MIN_BLOCK || ESP.getFreeHeap() < MIN_FREE)) {
      DBG("[speech] skipped \"%s\": free heap %u, largest block %u\n", t.s, ESP.getFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
      continue;
    }
    if (appliedLithuanian != wantLithuanian) {        // a voice change resets the rate, so it is applied again
      appliedLithuanian = wantLithuanian;
      espeak.setVoice(appliedLithuanian ? "lt+max" : "en+max");
      appliedRate = 0;
    }
    if (appliedRate != wantedRate) { espeak.setRate(wantedRate); appliedRate = wantedRate; }
    renderId = t.id;
    sink.reset();
    synthBusy = true;
    uint32_t t0 = millis();
    espeak.say(t.s);
    renderedId = t.id;
    synthBusy = false;
    DBG("[speech] rendered \"%s\" in %lu ms; stack left %u, heap %u, arena free %u (lowest %u)\n", t.s, millis() - t0,
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr), ESP.getFreeHeap(), (unsigned)espeak_ArenaFree(), (unsigned)espeak_ArenaMinFree());
  }
}

// ---- text clean-up for the voice --------------------------------------------------------------------------------
static String forSpeech(String t) {
  static const char *const swaps[][2] = {
    {"dB\xC2\xB5V", " dB microvolt"}, {"dBuV", " dB microvolt"}, {"dBf", " dB femtowatt"}, {"\xC2\xB5s", " microseconds"},
    {"WPM", " words per minute"}, {"MHz", " megahertz"}, {"kHz", " kilohertz"}, {"Hz", " hertz"}, {"%", " percent"}, {"...", " "},
    {"\n", ", "}, {">", " "}, {"<", " "}, {"&", " and "}, {"_", " "},
  };
  for (auto &s : swaps) t.replace(s[0], s[1]);
  t.trim();
  return t;
}

static String lastText;                    // for "repeat"
static String earlyText;                   // said before speechBegin() (boot messages): kept for later
String speechTakeEarly() { String t = earlyText; earlyText = ""; return t; }

void speak(const String &text) {
  if (!textQueue && enabled) { if (earlyText.length() < 200) earlyText += forSpeech(text) + ". "; return; }
  DBG("[speech] speak(\"%s\") enabled=%d queue=%d\n", text.c_str(), enabled, textQueue != nullptr);
  if (!enabled || !textQueue) return;
  String t = forSpeech(text);
  if (!t.length()) return;
  SpeechText item;
  item.id = wantId + 1;
  strlcpy(item.s, t.c_str(), sizeof item.s);
  lastText = t;
  wantId = item.id;                        // the rest of anything older is dropped
  ringTail = ringHead;
  xQueueOverwrite(textQueue, &item);
}

void speechSayNow(const String &text) {
  if (!enabled || !textQueue) return;
  speak(text);
  const uint32_t id = wantId, t0 = millis();
  while (millis() - t0 < 6000 && wantId == id && !(renderedId == id && ringFill() == 0)) {
    speechService();
    delay(2);
  }
}

bool speechBusy() { return synthBusy || ringFill() > 0 || (textQueue && uxQueueMessagesWaiting(textQueue) > 0); }

void speechRepeat() { if (lastText.length()) { String t = lastText; speak(t); } }

void speechStop() { wantId = wantId + 1; ringTail = ringHead; }
bool speechEnabled() { return enabled; }
void speechSetEnabled(bool on) { enabled = on && !engineFailed; if (!on) speechStop(); }
void speechSetRate(int wpm) { wantedRate = constrain(wpm, 80, 900); }
int speechRate() { return wantedRate; }

static const uint32_t STACK_BYTES = 16384;
static TaskHandle_t synthHandle = nullptr;

// EEPROM: the bytes of the removed games' scores; values that do not fit mean "default".
static const int EE_SPEECH_ON = 2303, EE_SPEECH_RATE = 2304, EE_SPEECH_VOLUME = 2306, EE_SPEECH_VOICE = 2309, EE_SPEECH_RATE_IDX = 2315;   // 0x5A = off; rate stored as wpm / 2
static int savedRate = 200;

byte speechRateIndex(int wpm) {
  byte best = 0;
  for (byte i = 0; i < SPEECH_RATE_COUNT; i++) if (abs(speechRates[i] - wpm) < abs(speechRates[best] - wpm)) best = i;
  return best;
}
void speechLoadSettings() {
  enabled = EEPROM.readByte(EE_SPEECH_ON) != 0x5A;
  byte idx = EEPROM.readByte(EE_SPEECH_RATE_IDX);
  int r = EEPROM.readByte(EE_SPEECH_RATE) * 2;
  if (idx < SPEECH_RATE_COUNT) savedRate = speechRates[idx];
  else savedRate = (r >= 80 && r <= 450) ? speechRates[speechRateIndex(r)] : 200;
  wantedRate = savedRate;
  int v = EEPROM.readByte(EE_SPEECH_VOLUME);
  volumePct = (v >= 25 && v <= 100) ? speechVolumes[speechVolumeIndex(v)] : 100;
  savedVolume = volumePct;
  wantLithuanian = EEPROM.readByte(EE_SPEECH_VOICE) == 0x17;   // 0x17 = Lithuanian
}
void speechSaveSettings() {
  savedRate = wantedRate;
  EEPROM.writeByte(EE_SPEECH_ON, enabled ? 0xA5 : 0x5A);
  EEPROM.writeByte(EE_SPEECH_RATE, savedRate > 510 ? 255 : savedRate / 2);
  EEPROM.writeByte(EE_SPEECH_RATE_IDX, speechRateIndex(savedRate));
  EEPROM.writeByte(EE_SPEECH_VOLUME, volumePct);
  EEPROM.writeByte(EE_SPEECH_VOICE, wantLithuanian ? 0x17 : 0);
  savedVolume = volumePct;
  EEPROM.commit();
}
int speechSavedRate() { return savedRate; }
void speechSetVolume(int percent) { volumePct = constrain(percent, 25, 100); }
void speechRestoreVolume() { volumePct = savedVolume; }
int speechVolume() { return volumePct; }
void speechSetLithuanian(bool lt) { wantLithuanian = lt; }
bool speechLithuanian() { return wantLithuanian; }
byte speechVolumeIndex(int p) {
  byte best = 0;
  for (byte i = 0; i < SPEECH_VOLUME_COUNT; i++) if (abs(speechVolumes[i] - p) < abs(speechVolumes[best] - p)) best = i;
  return best;
}

void speechBegin() {
  if (textQueue) return;
  DBG("[speech] begin: free heap %u, largest block %u\n", ESP.getFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  textQueue = xQueueCreate(1, sizeof(SpeechText));
  static StackType_t stack[STACK_BYTES];  // reserved up front: the heap is fragmented once the display is running
  static StaticTask_t tcb;
  synthHandle = xTaskCreateStaticPinnedToCore(synthTask, "speech", STACK_BYTES, nullptr, 2, stack, &tcb, 0);
  DBG("[speech] task create: %s, queue %s\n", synthHandle ? "ok" : "FAILED", textQueue ? "ok" : "FAILED");
}

static uint32_t savedIntEna = 0;
static bool playing = false;

// While the voice plays, the I2C driver is paused; these let the abort check read another chip (the keypad).
void speechBusRelease() {
  if (!playing) return;
  I2C0.int_clr.val = 0xffffffff;
  I2C0.int_ena.val = savedIntEna;
  Wire.setClock(400000);
}
void speechBusResume() {
  if (!playing) return;
  uint8_t b[15];
  Wire.setClock(1000000);
  fillCmd(b, 0, lastSample);
  wireWrite(b, 15);                        // programs the 1 MHz timing again, holding the current sample
  savedIntEna = I2C0.int_ena.val;
  I2C0.int_ena.val = 0;
}

// ---- playback on the loop core ----------------------------------------------------------------------------------
void speechService() {
  if (!enabled || !textQueue) return;
  bool rendering = synthBusy && renderWanted();
  if (ringFill() == 0 && !rendering) return;

  uint32_t w0 = millis();                  // a little buffer first, so the first syllable does not stutter
  while (synthBusy && renderWanted() && ringFill() < RATE / 5 && millis() - w0 < 400) delay(1);
  if (ringFill() == 0) return;

  const bool wasMuted = radio.mute;
  uint8_t b[15];
  if (speechBeforePlay) speechBeforePlay();
  Wire.setClock(1000000);
  fillCmd(b, 0, 0);
  wireWrite(b, 15);                        // programs the 1 MHz timing; mode 0, offset 0
  if (wasMuted) devTEF_Audio_Set_Mute(0);
  setInput(240);                           // wave generator to the audio output: the radio pauses
  playing = true;

  savedIntEna = I2C0.int_ena.val;
  I2C0.int_ena.val = 0;                    // the I2C driver's interrupts stay out of our transfers
  const uint32_t period = getCpuFrequencyMhz() * 1000000UL / RATE;
  uint32_t next = esp_cpu_get_cycle_count(), n = 0;
  const uint32_t myId = wantId;
  for (;;) {
    if (wantId != myId) break;
    int16_t s = 0;
    if (ringFill()) { s = ring[ringTail % RB]; __sync_synchronize(); ringTail = ringTail + 1; }
    else if (!(synthBusy && renderWanted())) break;
    b[5] = (uint8_t)(s >> 8); b[6] = (uint8_t)s;
    lastSample = s;
    if (!fastWrite(b, 7)) fastWrite(b, 7);
    if ((++n & 127) == 0 && speechAbortCheck && speechAbortCheck()) { DBG("[speech] stopped by knob/button after %lu samples\n", (unsigned long)n); speechStop(); break; }
    if (speechMidPlay && n % 441 == 0) {           // ~40 ms: let the radio read RDS (the TEF keeps only the last group)
      I2C0.int_clr.val = 0xffffffff;
      I2C0.int_ena.val = savedIntEna;              // the driver needs its interrupts; the bus stays at 1 MHz
      speechMidPlay();
      savedIntEna = I2C0.int_ena.val;
      I2C0.int_ena.val = 0;
      next = esp_cpu_get_cycle_count();            // continue from here; no burst to catch up
    }
    next += period;
    while ((int32_t)(esp_cpu_get_cycle_count() - next) < 0) {}
  }
  I2C0.int_clr.val = 0xffffffff;
  I2C0.int_ena.val = savedIntEna;
  playing = false;
  lastSample = 0;

  b[5] = b[6] = 0; wireWrite(b, 15);
  fillCmd(b, 0, 0, 0, 0); wireWrite(b, 15);
  setInput(0);                             // back to the radio
  if (wasMuted) devTEF_Audio_Set_Mute(1);
  Wire.setClock(400000);
  if (speechAfterPlay) speechAfterPlay();
  DBG("[speech] played %lu samples, muted=%d\n", (unsigned long)n, wasMuted);
}

// ---- capture of what the menus draw -----------------------------------------------------------------------------
static String captureText, shortFull, shortShown;
static int captureDepth = 0, muteDepth = 0;

bool speechCapturing() { return captureDepth > 0 && muteDepth == 0; }

void speechNoteShortened(const String &full, const String &shown) { shortFull = full; shortShown = shown; }

void speechCaptureAdd(const String &text) {
  if (!speechCapturing()) return;
  String t = (shortShown.length() && text == shortShown) ? shortFull : text;
  t.trim();
  if (!t.length()) return;
  if (t == "PRESS MODE TO EXIT AND STORE") t = "Menu";       // the main menu has just opened
  else if (t.startsWith("PRESS ")) return;                   // other button hints: noise for the voice
  if (captureText.length()) {
    if (captureText.endsWith(t)) return;   // drawn twice (shadow, highlight)
    captureText += ", ";
  }
  captureText += t;
}

SpeechCapture::SpeechCapture(bool on) : active(on && enabled), muting(!on && captureDepth > 0) {
  if (muting) { muteDepth++; return; }
  if (!active) return;
  if (captureDepth++ == 0) captureText = "";
}

SpeechCapture::~SpeechCapture() {
  if (muting) { muteDepth--; return; }
  if (!active) return;
  if (--captureDepth == 0 && captureText.length()) speak(captureText);
}
