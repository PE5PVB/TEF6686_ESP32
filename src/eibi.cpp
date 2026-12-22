#include "eibi.h"
#include "gui.h"
#include "comms.h"
#include "NTPupdate.h"
#include "constants.h"
#include <WiFi.h>
#include <FS.h>
using fs::FS;
#include <SPIFFS.h>
#include <lwip/dns.h>

#define EIBI_FILE "/eibi.bin"
#define EIBI_TEMP "/eibi.tmp"
#define EIBI_HOST "eibispace.de"
#define EIBI_PATH "/dx/eibi.txt"
#define EIBI_MIN_FREE 120000UL    // bytes needed in SPIFFS before a download is started
#define EIBI_MAX_SHOWN 8          // stations kept for one frequency
#define EIBI_CYCLE_MS 4000        // time each station is shown when several are on air
#define EIBI_SETTLE_MS 300        // wait after a frequency change before looking it up

// File layout: records sorted by frequency, then four string tables, then the trailer.
// A string table is uint16_t offsets[count] followed by the zero terminated strings;
// the offsets are relative to the start of the table.

struct __attribute__((packed)) EibiRecord {    // 11 bytes
  uint16_t freq;        // kHz
  uint16_t name;        // station table index
  uint32_t packed;      // start minute (11 bits) | end minute << 11 (11 bits) | days << 22 (7 bits, bit 0 = Monday) | lang high bits << 29
  uint8_t itu;
  uint8_t lang;         // language table index, low 8 bits
  uint8_t tgt;
};

struct __attribute__((packed)) EibiTrailer {
  char magic[4];        // "EIBI"
  uint8_t version;
  uint8_t reserved;
  uint16_t counts[4];   // stations, itu, lang, target
  uint32_t records;
  uint32_t tables[4];   // file offset of each string table
  char season[8];       // "B26"
  char updated[16];     // "Dec 05, 2026"
};

enum { TBL_NAME, TBL_ITU, TBL_LANG, TBL_TGT };

struct EibiEntry {      // one broadcast as shown on the screen
  char name[24];
  char itu[4];
  char lang[6];
  char tgt[4];
  uint16_t start;
  uint16_t end;
};

static bool eibiChecked = false;
static bool eibiPresent = false;
static String eibiSeason = "--";
static String eibiUpdated = "";
static bool eibiDirty = true;
static bool eibiDrawn = false;                     // station info is on the screen
static byte eibiError = 0;
static String eibiDetail = "";
String EibiErrorDetail() { return eibiDetail; }

// Download failure codes: 1 no WiFi, 2 not enough free space, 3 out of memory, 4 name not resolved,
// 5 bad HTTP reply, 6 cannot create the file, 7 transfer incomplete, 8 write error or no records,
// 9 rename failed, 10 stored file unreadable, 11 TCP connection refused or timed out
byte EibiLastError() { return eibiError; }
unsigned long EibiFreeBytes() { return SPIFFS.totalBytes() - SPIFFS.usedBytes(); }

static inline uint16_t recStart(const EibiRecord &r) { return r.packed & 0x7FF; }
static inline uint16_t recEnd(const EibiRecord &r) { return (r.packed >> 11) & 0x7FF; }
static inline uint8_t recDays(const EibiRecord &r) { return (r.packed >> 22) & 0x7F; }
static inline uint16_t recLang(const EibiRecord &r) { return r.lang | ((r.packed >> 29) & 0x7) << 8; }

static bool readTrailer(fs::File &f, EibiTrailer &t) {
  if (f.size() < sizeof(EibiTrailer) + sizeof(EibiRecord)) return false;
  if (!f.seek(f.size() - sizeof(EibiTrailer))) return false;
  if (f.read((uint8_t*)&t, sizeof(t)) != sizeof(t)) return false;
  if (memcmp(t.magic, "EIBI", 4) != 0 || t.version != 1) return false;
  if (t.records * sizeof(EibiRecord) > f.size()) return false;
  return true;
}

static void refreshStatus() {
  eibiChecked = true;
  eibiPresent = false;
  eibiSeason = "--";
  eibiUpdated = "";
  fs::File f = SPIFFS.open(EIBI_FILE, "r");
  if (!f) return;
  EibiTrailer t;
  if (readTrailer(f, t)) {
    eibiPresent = true;
    char season[9], updated[17];
    memcpy(season, t.season, 8); season[8] = 0;
    memcpy(updated, t.updated, 16); updated[16] = 0;
    eibiSeason = season[0] ? String(season) : String("?");
    eibiUpdated = String(updated);
  }
  f.close();
}

bool EibiAvailable() {
  if (!eibiChecked) refreshStatus();
  return eibiPresent;
}

String EibiSeason() {
  if (!eibiChecked) refreshStatus();
  return eibiSeason;
}

String EibiUpdated() {
  if (!eibiChecked) refreshStatus();
  return eibiUpdated;
}

void EibiInvalidate() {
  eibiDirty = true;
  eibiDrawn = false;
}

void EibiClear() {
  eibiDirty = true;
  if (!eibiDrawn) return;
  eibiDrawn = false;
  if (screenmute) return;
  tft.fillRect(36, 181, 173, 36, BackgroundColor);
  tft.fillRect(36, 219, 275, 20, BackgroundColor);
}

static bool readString(fs::File &f, uint32_t table, uint16_t count, uint16_t index, char *out, size_t size) {
  out[0] = 0;
  if (index >= count) return false;
  uint16_t offset;
  if (!f.seek(table + index * 2) || f.read((uint8_t*)&offset, 2) != 2) return false;
  if (!f.seek(table + offset)) return false;
  size_t n = f.read((uint8_t*)out, size - 1);
  out[n] = 0;                                                       // the string itself ends at its own terminator
  return true;
}

static bool readRecord(fs::File &f, uint32_t index, EibiRecord &r) {
  return f.seek(index * sizeof(EibiRecord)) && f.read((uint8_t*)&r, sizeof(r)) == sizeof(r);
}

static bool onAir(const EibiRecord &r, int minute, int dow) {
  if (minute < 0) return true;                                      // no valid clock: show everything
  uint16_t s = recStart(r), e = recEnd(r);
  uint8_t days = recDays(r);
  bool today = days & (1 << dow);
  if (s == 0 && e >= 1440) return today;
  if (s <= e) return today && minute >= s && minute < e;
  if (today && minute >= s) return true;                            // runs past midnight, started today
  return (days & (1 << ((dow + 6) % 7))) && minute < e;             // started yesterday
}

// Collect the stations on the given frequency that are on air now. Returns the count.
static byte lookup(uint16_t freq, int minute, int dow, EibiEntry *out) {
  fs::File f = SPIFFS.open(EIBI_FILE, "r");
  if (!f) return 0;
  EibiTrailer t;
  if (!readTrailer(f, t) || t.records == 0) { f.close(); return 0; }

  uint32_t lo = 0, hi = t.records;                                  // first record with freq >= wanted
  EibiRecord r;
  while (lo < hi) {
    uint32_t mid = (lo + hi) / 2;
    if (!readRecord(f, mid, r)) { f.close(); return 0; }
    if (r.freq < freq) lo = mid + 1; else hi = mid;
  }

  byte count = 0;
  for (uint32_t i = lo; i < t.records && count < EIBI_MAX_SHOWN; i++) {
    if (!readRecord(f, i, r) || r.freq != freq) break;
    if (!onAir(r, minute, dow)) continue;
    EibiEntry &e = out[count];
    readString(f, t.tables[TBL_NAME], t.counts[TBL_NAME], r.name, e.name, sizeof(e.name));
    readString(f, t.tables[TBL_ITU], t.counts[TBL_ITU], r.itu, e.itu, sizeof(e.itu));
    readString(f, t.tables[TBL_LANG], t.counts[TBL_LANG], recLang(r), e.lang, sizeof(e.lang));
    readString(f, t.tables[TBL_TGT], t.counts[TBL_TGT], r.tgt, e.tgt, sizeof(e.tgt));
    e.start = recStart(r);
    e.end = recEnd(r);
    count++;
  }
  f.close();
  return count;
}

static String twoDigits(int v) {
  String s = v < 10 ? "0" : "";
  s += v;
  return s;
}

static String timeWindow(uint16_t start, uint16_t end) {
  if (start == 0 && end >= 1440) return "24h";
  return twoDigits(start / 60) + twoDigits(start % 60) + "-" + twoDigits(end / 60) + twoDigits(end % 60);
}

static void drawEntry(const EibiEntry *e, byte index, byte count) {
  eibiDrawn = count > 0;
  tft.setViewport(36, 181, 173, 36);                                // station row (PS area on FM)
  tft.fillRect(0, 0, 173, 36, BackgroundColor);
  if (count) {
    tftPrint(ALEFT, String(e->name), 0, 0, RDSColor, RDSColorSmooth, 16);
    String line = timeWindow(e->start, e->end) + " UTC";
    if (count > 1) line += "  " + String(index + 1) + "/" + String(count);
    tftPrint(ALEFT, line, 0, 18, PrimaryColor, PrimaryColorSmooth, 16);
  }
  tft.resetViewport();

  tft.setViewport(36, 219, 275, 20);                                // radiotext row on FM
  tft.fillRect(0, 0, 275, 20, BackgroundColor);
  if (count) {
    String line = String(e->itu);
    if (e->lang[0]) line += "  Lang: " + String(e->lang);
    if (e->tgt[0]) line += "  Target: " + String(e->tgt);
    tftPrint(ALEFT, line, 0, 1, RDSColor, RDSColorSmooth, 16);
  }
  tft.resetViewport();
}

void EibiShow() {
  static EibiEntry shown[EIBI_MAX_SHOWN];
  static unsigned int shownFreq = 0;
  static int shownMinute = -2;
  static byte count = 0, index = 0;
  static unsigned long cycleTimer = 0, changeTimer = 0;
  static bool pending = false;

  if (!EibiAvailable() || band == BAND_AIR) return;

  // The text of a memory channel always goes first. AM has no RDS, so a name here is the one of the memory:
  // EiBi stays away from the same place, and takes the screen again when the text is gone
  if (radio.trimTrailingSpaces(radio.rds.stationName).length() > 0) {
    if (eibiDrawn) {
      EibiClear();
      PSold = "";                                                   // showPS() draws the memory text again
    }
    shownFreq = 0;
    return;
  }

  if (frequency_AM != shownFreq) {
    shownFreq = frequency_AM;
    changeTimer = millis();
    pending = true;
    EibiClear();                                                    // Belongs to the previous frequency, and a seek may go on for long
  }
  if (pending && millis() - changeTimer < EIBI_SETTLE_MS) return;

  int minute = -1, dow = 0;
  if (rtcset) {
    time_t now = rtc.getEpoch();
    minute = (now % 86400) / 60;
    dow = ((now / 86400) + 3) % 7;                                  // 1970-01-01 was a Thursday
  }

  if (pending || eibiDirty || minute != shownMinute) {
    count = lookup(shownFreq, minute, dow, shown);
    index = 0;
    cycleTimer = millis();
    shownMinute = minute;
    pending = false;
    eibiDirty = false;
    drawEntry(shown, 0, count);
  } else if (count > 1 && millis() - cycleTimer >= EIBI_CYCLE_MS) {
    index = (index + 1) % count;
    cycleTimer = millis();
    drawEntry(&shown[index], index, count);
  }
}

// A string table of the file while it is built during the download
struct StringTable {
  char *buf;
  uint16_t *offs;
  uint16_t used, cap, count, maxcount;

  bool init(uint16_t bytes, uint16_t entries) {
    buf = (char*)malloc(bytes);
    offs = (uint16_t*)malloc(entries * sizeof(uint16_t));
    used = count = 0;
    cap = bytes;
    maxcount = entries;
    return buf && offs;
  }
  void release() {
    free(buf); free(offs);
    buf = nullptr; offs = nullptr;
  }
  int add(const char *s) {                                          // index of s, added when new
    for (uint16_t i = 0; i < count; i++) if (strcmp(buf + offs[i], s) == 0) return i;
    size_t len = strlen(s) + 1;
    if (count >= maxcount || used + len > cap) return -1;
    memcpy(buf + used, s, len);
    offs[count] = used;
    used += len;
    return count++;
  }
  bool write(fs::File &f) const {                                   // offsets relative to the table start
    uint16_t base = count * 2;
    for (uint16_t i = 0; i < count; i++) {
      uint16_t o = offs[i] + base;
      if (f.write((uint8_t*)&o, 2) != 2) return false;
    }
    return f.write((uint8_t*)buf, used) == used;
  }
};

static void copyField(const char *line, size_t len, size_t from, size_t to, char *out, size_t size) {
  out[0] = 0;
  if (from >= len) return;
  if (to > len) to = len;
  while (to > from && line[to - 1] == ' ') to--;
  while (from < to && line[from] == ' ') from++;
  size_t n = to - from;
  if (n > size - 1) n = size - 1;
  memcpy(out, line + from, n);
  out[n] = 0;
}

// Fold Latin-1 accented letters to ASCII so the display font can show every name.
static void foldLatin1(char *s) {
  static const char fold[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  for (; *s; s++) {
    uint8_t c = (uint8_t)*s;
    if (c >= 0xC0) *s = fold[c - 0xC0];
    else if (c >= 0x80) *s = '?';
  }
}

static int parseMinutes(const char *p) {
  for (int i = 0; i < 4; i++) if (!isdigit((unsigned char)p[i])) return -1;
  int h = (p[0] - '0') * 10 + (p[1] - '0');
  int m = (p[2] - '0') * 10 + (p[3] - '0');
  if (h > 24 || m > 59) return -1;
  return h * 60 + m;
}

// Days column: "", "Mo-Fr", "Sa,Su", "SaSu", "1-5", "246", "irr", "1.Sa", ... Unknown forms mean every day.
static uint8_t parseDays(const char *s) {
  static const char *names[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
  static const char *months[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  for (int i = 0; i < 12; i++) if (strstr(s, months[i])) return 0x7F;   // a date, not a weekday pattern
  uint8_t mask = 0;
  int last = -1;
  bool range = false;
  while (*s) {
    int day = -1;
    if (s[0] >= '1' && s[0] <= '7' && s[1] != '.') { day = s[0] - '1'; s++; }
    else if (s[0] >= '0' && s[0] <= '9') { s++; continue; }       // ordinal like "1.Sa" or a date
    else {
      for (int i = 0; i < 7; i++) if (strncmp(s, names[i], 2) == 0) { day = i; break; }
      if (day >= 0) s += 2;
      else { if (*s == '-' && last >= 0) range = true; s++; continue; }
    }
    if (range && last >= 0) {
      for (int d = last; ; d = (d + 1) % 7) { mask |= 1 << d; if (d == day) break; }
      range = false;
    } else mask |= 1 << day;
    last = day;
  }
  return mask ? mask : 0x7F;
}

// Fixed columns of eibi.txt: kHz 0, time 14, days 24, ITU 30, station 34, language 57, target 63.
static bool parseLine(const char *line, size_t len, EibiRecord &r, StringTable *tables) {
  if (len < 36 || !isdigit((unsigned char)line[0])) return false;
  float khz = atof(line);
  if (khz < 1 || khz > 65535) return false;
  int start = parseMinutes(line + 14), end = parseMinutes(line + 19);
  if (start < 0 || end < 0 || line[18] != '-') return false;

  char days[8], itu[4], name[24], lang[6], tgt[4];
  copyField(line, len, 24, 30, days, sizeof(days));
  copyField(line, len, 30, 34, itu, sizeof(itu));
  copyField(line, len, 34, 57, name, sizeof(name));
  copyField(line, len, 57, 63, lang, sizeof(lang));
  copyField(line, len, 63, 72, tgt, sizeof(tgt));
  foldLatin1(name);
  if (!name[0]) return false;

  int n = tables[TBL_NAME].add(name), i = tables[TBL_ITU].add(itu), l = tables[TBL_LANG].add(lang), t = tables[TBL_TGT].add(tgt);
  if (n < 0 || i < 0 || l < 0 || t < 0) return false;

  r.freq = (uint16_t)(khz + 0.5f);
  r.name = n;
  r.packed = (uint32_t)start | ((uint32_t)end << 11) | ((uint32_t)parseDays(days) << 22) | ((uint32_t)(l >> 8) << 29);
  r.itu = i;
  r.lang = l & 0xFF;
  r.tgt = t;
  return true;
}

// Records are written through a small sorting window; eibi.txt is sorted apart from a few swapped neighbours.
struct RecordWriter {
  fs::File *file;
  EibiRecord window[4];
  byte held = 0;
  uint8_t buf[sizeof(EibiRecord) * 64];
  size_t buffered = 0;
  uint32_t written = 0;
  bool ok = true;

  void emit(const EibiRecord &r) {
    memcpy(buf + buffered, &r, sizeof(r));
    buffered += sizeof(r);
    written++;
    if (buffered == sizeof(buf)) flushBuffer();
  }
  void flushBuffer() {
    if (buffered && file->write(buf, buffered) != buffered) ok = false;
    buffered = 0;
  }
  void push(const EibiRecord &r) {
    byte pos = held;
    while (pos > 0 && window[pos - 1].freq > r.freq) { window[pos] = window[pos - 1]; pos--; }
    window[pos] = r;
    held++;
    if (held == 4) { emit(window[0]); for (byte i = 1; i < 4; i++) window[i - 1] = window[i]; held = 3; }
  }
  void finish() {
    for (byte i = 0; i < held; i++) emit(window[i]);
    held = 0;
    flushBuffer();
  }
};

// hostByName returns the lwIP error code on failure, which is not zero, so check the address itself.
static IPAddress lookupOnce(const char *name) {
  IPAddress ip(0, 0, 0, 0);
  for (byte attempt = 0; attempt < 3; attempt++) {
    ip = IPAddress(0, 0, 0, 0);
    WiFi.hostByName(name, ip);
    if (ip != IPAddress(0, 0, 0, 0)) break;
    delay(300);
  }
  return ip;
}

// A primary DNS server that answers with an error is never skipped by lwIP, so a failed lookup
// is repeated with the secondary server in first place.
static IPAddress resolveHost(const char *name) {
  IPAddress ip = lookupOnce(name);
  IPAddress secondary = WiFi.dnsIP(1);
  if (ip != IPAddress(0, 0, 0, 0) || secondary == IPAddress(0, 0, 0, 0) || secondary == WiFi.dnsIP(0)) return ip;

  const ip_addr_t *saved = dns_getserver(0);
  ip_addr_t savedCopy = *saved;
  ip_addr_t alt;
  IP_ADDR4(&alt, secondary[0], secondary[1], secondary[2], secondary[3]);
  dns_setserver(0, &alt);
  ip = lookupOnce(name);
  dns_setserver(0, &savedCopy);
  return ip;
}

static bool readHttpLine(WiFiClient &client, char *buf, size_t size, unsigned long timeout) {
  size_t n = 0;
  unsigned long last = millis();
  while (millis() - last < timeout) {
    if (!client.available()) {
      if (!client.connected()) return false;
      delay(1);
      continue;
    }
    char c = client.read();
    last = millis();
    if (c == '\n') { buf[n] = 0; return true; }
    if (c != '\r' && n < size - 1) buf[n++] = c;
  }
  return false;
}

static void copyHeaderField(const char *line, const char *key, char *out, size_t size) {
  const char *p = strstr(line, key);
  if (!p) return;
  p += strlen(key);
  while (*p == ' ') p++;
  size_t n = strcspn(p, " -\r");
  if (strcmp(key, "Last update:") == 0) n = strlen(p);               // the date contains spaces
  if (n > size - 1) n = size - 1;
  memcpy(out, p, n);
  out[n] = 0;
}

bool EibiDownload(void (*progress)(byte percent)) {
  eibiError = 0;
  eibiDetail = "heap " + String(ESP.getFreeHeap() / 1024) + "/" + String(ESP.getMaxAllocHeap() / 1024) + " KB";
  if (WiFi.status() != WL_CONNECTED) { eibiError = 1; return false; }

  eibiChecked = false;                                              // status is re-read afterwards
  SPIFFS.remove(EIBI_FILE);                                         // no room for two schedules
  SPIFFS.remove(EIBI_TEMP);
  if (EibiFreeBytes() < EIBI_MIN_FREE) { eibiError = 2; return false; }

  StringTable tables[4];
  if (!tables[TBL_NAME].init(16384, 1500) || !tables[TBL_ITU].init(1024, 255) || !tables[TBL_LANG].init(2048, 2047) || !tables[TBL_TGT].init(1024, 255)) {
    for (byte i = 0; i < 4; i++) tables[i].release();
    eibiError = 3;
    return false;
  }

  bool ok = false;
  WiFiClient client;
  fs::File file;
  do {
    IPAddress host = resolveHost(EIBI_HOST);
    if (host == IPAddress(0, 0, 0, 0)) { eibiError = 4; break; }
    if (!client.connect(host, 80, 5000)) {
      int err1 = errno;
      if (!client.connect(EIBI_HOST, 80)) {
        eibiError = 11;
        eibiDetail = host.toString() + " e" + String(err1) + "/" + String(errno);
        break;
      }
    }
    client.print("GET " EIBI_PATH " HTTP/1.0\r\nHost: " EIBI_HOST "\r\nUser-Agent: TEF6686_ESP32\r\nConnection: close\r\n\r\n");

    char line[128];
    long contentLength = -1;
    eibiError = 5;
    if (!readHttpLine(client, line, sizeof(line), 10000) || strncmp(line, "HTTP/1.", 7) != 0 || strstr(line, " 200 ") == nullptr) break;
    bool headersOk = false;
    while (readHttpLine(client, line, sizeof(line), 10000)) {
      if (line[0] == 0) { headersOk = true; break; }
      if (strncasecmp(line, "Content-Length:", 15) == 0) contentLength = atol(line + 15);
    }
    if (!headersOk) break;

    file = SPIFFS.open(EIBI_TEMP, "w");
    if (!file) { eibiError = 6; break; }
    eibiError = 7;

    RecordWriter writer;
    writer.file = &file;
    EibiTrailer trailer;
    memset(&trailer, 0, sizeof(trailer));
    memcpy(trailer.magic, "EIBI", 4);
    trailer.version = 1;

    uint8_t chunk[1024];
    size_t lineLen = 0;
    long received = 0;
    byte lastPercent = 255;
    unsigned long lastData = millis();
    bool failed = false;

    while (millis() - lastData < 10000) {
      int avail = client.available();
      if (avail <= 0) {
        if (!client.connected()) break;
        delay(1);
        continue;
      }
      int n = client.read(chunk, avail > (int)sizeof(chunk) ? sizeof(chunk) : avail);
      if (n <= 0) continue;
      lastData = millis();
      received += n;
      for (int i = 0; i < n; i++) {
        char c = chunk[i];
        if (c == '\n') {
          line[lineLen] = 0;
          EibiRecord r;
          if (lineLen > 0 && parseLine(line, lineLen, r, tables)) writer.push(r);
          else if (strncmp(line, "BC ", 3) == 0 && !trailer.season[0]) copyHeaderField(line, "BC ", trailer.season, sizeof(trailer.season));
          else if (strstr(line, "Last update:")) copyHeaderField(line, "Last update:", trailer.updated, sizeof(trailer.updated));
          lineLen = 0;
        } else if (c != '\r' && lineLen < sizeof(line) - 1) line[lineLen++] = c;
      }
      if (!writer.ok) { failed = true; break; }
      if (progress && contentLength > 0) {
        byte percent = received >= contentLength ? 100 : (received * 100) / contentLength;
        if (percent != lastPercent) { progress(percent); lastPercent = percent; }
      }
      if (contentLength > 0 && received >= contentLength) break;
    }
    client.stop();
    if (!failed && lineLen > 0) {                                       // Last line without a trailing newline
      line[lineLen] = 0;
      EibiRecord r;
      if (parseLine(line, lineLen, r, tables)) writer.push(r);
      lineLen = 0;
      if (!writer.ok) failed = true;
    }
    if (failed || (contentLength > 0 && received < contentLength)) break;

    eibiError = 8;
    writer.finish();
    if (!writer.ok || writer.written < 100) break;
    trailer.records = writer.written;
    bool tablesOk = true;
    for (byte i = 0; i < 4; i++) {
      trailer.tables[i] = file.position();
      trailer.counts[i] = tables[i].count;
      if (!tables[i].write(file)) { tablesOk = false; break; }
    }
    if (!tablesOk) break;
    if (file.write((uint8_t*)&trailer, sizeof(trailer)) != sizeof(trailer)) break;
    ok = true;
    eibiError = 0;
  } while (false);

  if (file) file.close();
  client.stop();
  for (byte i = 0; i < 4; i++) tables[i].release();

  if (ok && !SPIFFS.rename(EIBI_TEMP, EIBI_FILE)) { ok = false; eibiError = 9; }
  if (!ok) SPIFFS.remove(EIBI_TEMP);
  refreshStatus();
  eibiDirty = true;
  if (ok && !eibiPresent) { ok = false; eibiError = 10; }
  return ok;
}
