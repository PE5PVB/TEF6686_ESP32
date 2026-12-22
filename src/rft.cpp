#include "rft.h"
#include "TEF668X.h"
#include <FS.h>
using fs::FS;
#include <SPIFFS.h>

extern TEF6686 radio;

#define RFT_AID_LOGO   0xFF7F
#define RFT_MAX_SIZE   32768                         // Larger files are not collected: the heap has to stay free
#define RFT_MIN_FREE   8192                          // Room left in SPIFFS after a logo is saved

static RftStatus status;
static int8_t logoPipe = -1;                             // The pipe of the logo, from its assignment group
static bool crcOn, toggleKnown;
static uint8_t toggle, mode = 1;                     // Mode: chunks of 16, 32 or 64 segments
static uint8_t *got, *crcKnown, *chunkOk;
// The file, in parts of 1 kB that are taken when their first byte comes, 4 bytes in a word: the parts go first to
// the memory of the ESP32 that only takes whole words. Normal memory is only taken while enough of it stays free:
// Wi-Fi stops for good when it runs out
#define RFT_PART       1024
#define RFT_KEEP_FREE  10240
static uint32_t *data[RFT_MAX_SIZE / RFT_PART + 1];
static inline uint8_t Byte(uint32_t i) {
  const uint32_t *part = data[i / RFT_PART];
  return part ? part[(i % RFT_PART) >> 2] >> ((i & 3) * 8) : 0;
}
static bool Room(uint32_t i) {
  uint32_t *&part = data[i / RFT_PART];
  if (part) return true;
  part = (uint32_t *)heap_caps_malloc(RFT_PART, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT);
  if (!part && heap_caps_get_free_size(MALLOC_CAP_8BIT) > RFT_KEEP_FREE + RFT_PART) part = (uint32_t *)malloc(RFT_PART);
  return part;
}
static inline void SetByte(uint32_t i, uint8_t value) {
  const uint8_t shift = (i & 3) * 8;
  uint32_t &word = data[i / RFT_PART][(i % RFT_PART) >> 2];
  word = (word & ~(0xFFUL << shift)) | ((uint32_t)value << shift);
}
static uint16_t *crcs;
static uint16_t chunks;
static int32_t seen[4] = {-1, -1, -1, -1};          // Per stream: the last segment and when, and a point to measure the pace from
static uint32_t seenAt[4];
static int32_t refSegment[4];
static uint32_t refAt[4];
static float pace = 0.009f;                          // Segments per ms on one stream (about 11 groups a second, most of them data)

static void ForgetPlaces() {
  for (uint8_t s = 0; s < 4; s++) seen[s] = -1;
}

// CRC-16 of RFT (IEC 62106-2 Annex D): CCITT, preset 0xFFFF, inverted
static uint16_t Crc(uint32_t from, uint32_t n) {
  uint16_t crc = 0xFFFF;
  for (uint32_t i = 0; i < n; i++) {
    crc = (uint16_t)((crc >> 8) | (crc << 8));
    crc ^= Byte(from + i);
    crc ^= (uint16_t)((crc & 0xFF) >> 4);
    crc ^= (uint16_t)(crc << 12);
    crc ^= (uint16_t)((crc & 0xFF) << 5);
  }
  return crc ^ 0xFFFF;
}

static bool Bit(const uint8_t *map, uint16_t i) { return map[i >> 3] & (1 << (i & 7)); }
static void SetBit(uint8_t *map, uint16_t i, bool on) { if (on) map[i >> 3] |= 1 << (i & 7); else map[i >> 3] &= ~(1 << (i & 7)); }

static void Free() {
  for (uint32_t *&part : data) {
    free(part);
    part = nullptr;
  }
  free(got); free(crcKnown); free(chunkOk); free(crcs);
  got = crcKnown = chunkOk = nullptr;
  crcs = nullptr;
}

void RftReset() {
  Free();
  memset(&status, 0, sizeof(status));
  logoPipe = -1;
  toggleKnown = false;
  mode = 1;
  ForgetPlaces();
}

// A new file: the memory for it, nothing received yet
static void Begin(uint32_t size, uint8_t version, uint8_t fileId, bool withCrc) {
  Free();
  memset(&status, 0, sizeof(status));
  ForgetPlaces();
  status.size = size;
  status.version = version;
  status.fileId = fileId;
  crcOn = withCrc;
  mode = size <= 40960 ? 1 : size <= 81920 ? 2 : 3;
  if (!size || size > RFT_MAX_SIZE) return;
  status.segments = (size + 4) / 5;
  chunks = (status.segments + 15) / 16;              // Enough for the smallest chunks
  got = (uint8_t *)calloc((status.segments + 7) / 8, 1);
  crcKnown = (uint8_t *)calloc((chunks + 7) / 8, 1);
  chunkOk = (uint8_t *)calloc((chunks + 7) / 8, 1);
  crcs = (uint16_t *)malloc(chunks * 2);
  if (!got || !crcKnown || !chunkOk || !crcs) {
    Free();
    status.segments = 0;
  }
}

static void Save() {
  const uint32_t room = SPIFFS.totalBytes() - SPIFFS.usedBytes();
  const char *type = Byte(0) == 0x89 ? "png" : Byte(0) == 0xFF ? "jpg" : "bin";
  snprintf(status.name, sizeof(status.name), "/logo_%04X.%s", radio.rds.piLocked ? radio.rds.correctPI : 0, type);
  if (SPIFFS.exists(status.name)) SPIFFS.remove(status.name);
  if (room < status.size + RFT_MIN_FREE) {
    status.name[0] = 0;
    return;
  }
  fs::File f = SPIFFS.open(status.name, "w");
  bool ok = f;
  uint8_t part[64];
  for (uint32_t at = 0; ok && at < status.size; at += sizeof(part)) {
    const size_t n = min<uint32_t>(sizeof(part), status.size - at);
    for (size_t i = 0; i < n; i++) part[i] = Byte(at + i);
    ok = f.write(part, n) == n;
  }
  if (f) f.close();
  if (!ok) {
    SPIFFS.remove(status.name);
    status.name[0] = 0;
    return;
  }
  status.saved = true;
}

// A chunk with all its segments and its CRC: kept when they agree, received again when not
static void CheckChunk(uint16_t chunk) {
  if (!crcOn || chunk >= chunks || !Bit(crcKnown, chunk) || Bit(chunkOk, chunk)) return;
  const uint16_t span = 16 << (mode - 1), first = chunk * span;
  const uint16_t last = min<uint32_t>(first + span, status.segments);
  if (first >= status.segments) return;
  for (uint16_t s = first; s < last; s++) if (!Bit(got, s)) return;
  const uint32_t length = min<uint32_t>(status.size - first * 5, span * 5);
  if (Crc(first * 5, length) == crcs[chunk]) {
    SetBit(chunkOk, chunk, true);
    status.chunksOk++;
  } else {
    for (uint16_t s = first; s < last; s++) SetBit(got, s, false);
    status.have -= last - first;
    status.chunksBad++;
  }
}

static void CheckComplete() {
  if (status.complete || !status.segments || status.have < status.segments) return;
  if (crcOn) {
    const uint16_t needed = (status.segments + (16 << (mode - 1)) - 1) / (16 << (mode - 1));
    if (status.chunksOk < needed) return;
  }
  Save();                                            // First: the main loop reads complete without saved as no room for it
  status.complete = true;
}

void RftGroup(const uint16_t g[4], uint8_t stream) {
  if ((g[0] >> 14) == 2 && g[1] == RFT_AID_LOGO) {   // Assignment group of the logo
    logoPipe = g[0] & 0x0F;
    const uint8_t variant = g[2] >> 12;
    if (variant == 0) {                              // The description of the file
      const uint32_t size = ((uint32_t)(g[2] & 3) << 16) | g[3];
      const uint8_t version = (g[2] >> 8) & 7, fileId = (g[2] >> 2) & 63;
      if (size != status.size || version != status.version || fileId != status.fileId) Begin(size, version, fileId, g[2] & 0x800);
    } else if (variant == 1 && status.segments) {    // The CRC of a chunk
      const uint8_t m = (g[2] >> 9) & 7;
      const uint16_t chunk = g[2] & 0x1FF;
      if (m == mode && chunk < chunks) {
        crcs[chunk] = g[3];
        SetBit(crcKnown, chunk, true);
        CheckChunk(chunk);
        CheckComplete();
      }
    }
    return;
  }
  if ((g[0] >> 12) != 2 || logoPipe < 0 || ((g[0] >> 8) & 0x0F) != logoPipe || !status.segments) return;
  const uint8_t t = (g[0] >> 7) & 1;
  if (toggleKnown && t != toggle) Begin(0, 0, 0, false);   // Another file on the pipe: wait for its description
  toggle = t;
  toggleKnown = true;
  if (!status.segments) return;
  const uint16_t segment = ((g[0] & 0x7F) << 8) | (g[1] >> 8);
  if (segment >= status.segments) return;
  if (stream < 4) {                                  // Where this stream is, and how fast the streams go
    const uint32_t now = millis();
    if (seen[stream] < 0 || now - refAt[stream] > 120000 || now - seenAt[stream] > 20000) {
      refSegment[stream] = segment;                  // A new point to measure from: the gap could hide a whole round
      refAt[stream] = now;
    } else if (now - refAt[stream] > 10000) {
      const float measured = ((segment - refSegment[stream] + status.segments) % status.segments) / (float)(now - refAt[stream]);
      if (measured > pace * 0.5f && measured < pace * 2) pace += (measured - pace) * 0.05f;
    }
    seen[stream] = segment;
    seenAt[stream] = now;
  }
  if (Bit(got, segment)) return;
  const uint32_t at = segment * 5;
  if (!Room(at) || !Room(at + 4)) return;                              // No memory now: it comes round again
  SetByte(at, g[1] & 0xFF);
  SetByte(at + 1, g[2] >> 8);
  SetByte(at + 2, g[2] & 0xFF);
  SetByte(at + 3, g[3] >> 8);
  SetByte(at + 4, g[3] & 0xFF);
  SetBit(got, segment, true);
  status.have++;
  CheckChunk(segment / (16 << (mode - 1)));
  CheckComplete();
}

int32_t RftNextMissing(uint8_t stream, uint32_t after) {
  if (stream > 3 || seen[stream] < 0 || !status.segments || !got || status.complete) return -1;
  const uint32_t now = millis();
  if (now - seenAt[stream] > 600000) return -1;      // Too long ago to say where it is now
  const uint32_t at = seen[stream] + (uint32_t)(pace * (now - seenAt[stream] + after));
  for (uint16_t i = 0; i < status.segments; i++) {
    if (!Bit(got, (at + i) % status.segments)) return after + (int32_t)(i / pace);
  }
  return -1;
}

const RftStatus &RftGet() {
  return status;
}
