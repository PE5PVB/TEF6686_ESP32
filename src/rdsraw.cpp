#include "rdsraw.h"
#include <string.h>
#include <math.h>
#include <stdlib.h>
#ifdef ESP32
#include <esp_heap_caps.h>
#endif

static const uint8_t BLOCK_BITS = 26;
static const uint8_t GROUP_BITS = 104;
static const uint8_t HOLD_BLOCKS = 13;
static const uint8_t LOST_BLOCKS = 66;      // 1.5 seconds without a good block
static const int16_t EVIDENCE[] = {53, 22, 6, -7};  // Good block, one or two errors repaired, no block: how much more likely with RDS than in noise
static const int16_t SYNC_EVIDENCE = 140;   // Noise hardly ever gets here, and then there is no PI code that comes twice
static const int16_t MAX_EVIDENCE = 250;
static const int16_t REPAIR_LIMIT = 130;    // Repaired blocks bring it no higher: one block too early or too late, all blocks look repairable
static const uint8_t STATION_LEAK = 32;     // The sums follow the last 32 or 8 repeats
static const uint8_t DATA_LEAK = 8;
static const float STATION_QUALITY = 1.95f; // How much the repeats have to agree. Below 1.9 noise gives a PI code now and then
static const float DATA_QUALITY = 1.8f;
static const uint8_t B_ERRORS = 3;          // Most reading errors in a block B that is recognised
static const uint16_t SERVICE_BITS = 0x07E0;
static const uint16_t offsets[] = {0x0FC, 0x198, 0x168, 0x1B4, 0x350};  // A, B, C, D, C'; also the syndromes of good blocks

static uint16_t Syndrome(uint32_t word) {
  for (int8_t i = BLOCK_BITS - 1; i >= 10; i--) if (word & (1UL << i)) word ^= 0x5B9UL << (i - 10);
  return word;
}

// The bits are sent as differences, so one reading error gives two wrong bits next to each other, or one
// at the edge of the block. Place 0 - 26
static uint32_t ReadingError(uint8_t place) {
  return (3UL << place >> 1) & 0x3FFFFFF;
}

// For every syndrome how to repair it: 0 = good, 1 - 27 = one reading error, from 28 two errors that are 1, 2
// or 3 bits apart. Anything else is nearly always a wrong repair
static const uint8_t NO_REPAIR = 255;
static uint8_t repairs[1024];
static bool repairsReady = false;

static void BuildRepairs() {
  memset(repairs, NO_REPAIR, sizeof(repairs));
  repairs[0] = 0;
  for (uint8_t i = 0; i < 27; i++) repairs[Syndrome(ReadingError(i))] = 1 + i;
  for (uint8_t distance = 1; distance <= 3; distance++) {
    for (uint8_t i = 0; i + distance < 27; i++) {
      uint8_t &entry = repairs[Syndrome(ReadingError(i) ^ ReadingError(i + distance))];
      if (entry == NO_REPAIR) entry = 1 + 27 * distance + i;
    }
  }
  repairsReady = true;
}

static uint32_t MakeBlock(uint8_t number, uint16_t data) {
  uint32_t word = (uint32_t)data << 10;
  return word | (Syndrome(word) ^ offsets[number]);
}

// The levels that give these bits, except that they can be all the other way around
static uint32_t ToLevels(uint32_t word) {
  uint32_t result = 0, level = 0;
  for (int8_t i = BLOCK_BITS - 1; i >= 0; i--) {
    level ^= (word >> i) & 1;
    result = result << 1 | level;
  }
  return result;
}

static uint8_t ReadingErrors(uint32_t one, uint32_t other) {
  uint8_t errors = __builtin_popcount(ToLevels(one ^ other));
  return errors <= 13 ? errors : 27 - errors;
}

// 16 kB. The ESP32 has memory for this that can only be used in words of 32 bits, so nothing else uses it. With Wi-Fi
// on there is hardly any of the other kind left
RdsRaw::Sum *RdsRaw::Memory() {
#ifdef ESP32
  return (Sum *)heap_caps_malloc(SUMS * sizeof(Sum), MALLOC_CAP_32BIT);
#else
  return (Sum *)malloc(SUMS * sizeof(Sum));
#endif
}

static const float POWER = 1048576;

void RdsRaw::Sum::clear() {
  for (uint8_t i = 0; i < SUM_BITS; i++) total[i] = 0;
  power = 0;
}

uint32_t RdsRaw::Sum::add(uint32_t levels, uint8_t leak) {
  int32_t same = 0;
  for (uint8_t i = 0; i < SUM_BITS; i++) {
    int32_t value = total[i];
    same += (levels >> i) & 1 ? value : -value;
  }
  if (same < 0) levels = ~levels;
  uint32_t result = 0;
  for (int8_t i = SUM_BITS - 1; i >= 0; i--) {
    int32_t value = total[i];
    value += ((levels >> i) & 1 ? 128 : -128) - value / leak;
    total[i] = value;
    result = result << 1 | (value > 0);
  }
  float keep = 1 - 1.0f / leak;
  power = power * keep * keep + POWER;
  return (result ^ result >> 1) & 0x3FFFFFF;
}

// How much the repeats agree: 1.4 for noise, the square root of their number when all are the same
float RdsRaw::Sum::quality() const {
  float noise = power / POWER;
  if (noise == 0) return 0;
  int32_t sum = 0;
  for (uint8_t i = 0; i < SUM_BITS; i++) sum += abs(total[i]);
  return sum / (SUM_BITS * 128.0f * sqrtf(noise));
}

void RdsRaw::clearPositions() {
  if (positions) for (uint8_t i = 0; i < GROUP_BITS; i++) positions[i].clear();
  sumCount = 0;
  foundTimes = summedErrors = summedDoubt = 0;
  summed = false;
}

void RdsRaw::clearData() {
  textFlag = 2;
  if (!positions) return;
  for (uint8_t i = 0; i < 4; i++) name[i].clear();
  for (uint8_t i = 0; i < 16; i++) for (uint8_t j = 0; j < 2; j++) text[i][j].clear();
}

void RdsRaw::clear() {
  reset();
  clearData();
  dataStation = 0;
  service = serviceSeen = 0xFFFF;
  station = stationScore = 0;
  memset(memoryUsed, 0, sizeof(memoryUsed));
  memset(memoryNext, 0, sizeof(memoryNext));
}

void RdsRaw::reset() {
  if (!repairsReady) BuildRepairs();
  if (!positions && (positions = Memory())) {
    name = positions + GROUP_BITS;
    text = (Sum (*)[2])(name + 4);
    clearData();
  }
  shift = count = lastHit = delivered = history = 0;
  phase = head = tail = 0;
  locked = started = confirmed = false;
  memset(evidence, 0, sizeof(evidence));
  memset(past, 0, sizeof(past));
  levels = 0;
  memset(words, 0, sizeof(words));
  clearPositions();
}

bool RdsRaw::get(Group &group) {
  if (head == tail) return false;
  group = queue[tail];
  tail = (tail + 1) % QUEUE;
  return true;
}

void RdsRaw::add(uint32_t bits) {
  for (int8_t i = 31; i >= 0; i--) addBit((bits >> i) & 1);
}

void RdsRaw::addBit(bool bit) {
  shift = (shift << 1 | bit) & 0x3FFFFFF;
  uint32_t &store = past[(count / 32) % PAST];
  store = store << 1 | bit;
  levels = (levels << 1 | ((levels & 1) ^ bit)) & 0x7FFFFFF;
  if (++count < BLOCK_BITS) return;
  uint16_t syndrome = Syndrome(shift);

  for (uint8_t number = 0; number < 4; number++) {
    uint32_t wrong;
    Repair result = repair(number, syndrome, wrong);
    uint8_t position = (count + GROUP_BITS - number * BLOCK_BITS) % GROUP_BITS;                  // Where block A ends
    int16_t &value = evidence[position];
    if (result == CLEAN || value + EVIDENCE[result] <= REPAIR_LIMIT) value += EVIDENCE[result];
    else if (value > REPAIR_LIMIT) value += EVIDENCE[NONE];
    if (value < 0) value = 0;
    if (value > MAX_EVIDENCE) value = MAX_EVIDENCE;
    if (locked && position == phase) {
      if (result == CLEAN) lastHit = count;
    } else if (value > SYNC_EVIDENCE && (!locked || value > evidence[phase] + SYNC_EVIDENCE / 2)) {
      if (foundTimes && position != foundPosition) clearPositions();                             // The sums are from before the jump
      lock(position);
    }
  }

  sumPosition();

  if (locked && !summed && count - lastHit > LOST_BLOCKS * BLOCK_BITS) {
    locked = false;
    evidence[phase] = 0;
  }
  if (!locked) return;
  uint8_t distance = (count + GROUP_BITS - phase) % GROUP_BITS;
  if (distance % BLOCK_BITS == 0) addBlock(distance / BLOCK_BITS, shift, count);
}

// Add the last block to the earlier ones at this position, and see if that gives a PI code
void RdsRaw::sumPosition() {
  if (!positions || ++sumCount < SUM_BITS) return;
  uint8_t position = count % GROUP_BITS;
  Sum &sum = positions[position];
  uint32_t word = sum.add(levels, STATION_LEAK);

  if (summed && position == foundPosition) {                                                     // Still there
    uint8_t errors = ReadingErrors(shift, MakeBlock(0, foundStation));
    summedErrors = summedErrors - summedErrors / 8 + errors;
    if (summedErrors > 78) {
      clearPositions();
      return;
    }
  }
  if (sumCount < 4 * GROUP_BITS || Syndrome(word) != offsets[0]) return;
  float quality = sum.quality();
  if (quality < STATION_QUALITY) return;
  uint16_t pi = word >> 10;
  if (pi < 0x1000) return;                                                                       // No such country, but bits that hardly change look like it
  if (foundTimes && position == foundPosition && pi == foundStation) {
    if (foundTimes < 255) foundTimes++;
  } else {
    if (foundTimes && count - foundAt < 3 * GROUP_BITS) {
      // The end of block A with the start of block B hardly changes either, and looks like a block A with another
      // PI code for 1 in 400 stations. The bits before block A do change, so the first of two neighbours is right
      uint8_t after = (position + GROUP_BITS - foundPosition) % GROUP_BITS;
      float needed = positions[foundPosition].quality();
      if (after > 0 && after <= 16) needed *= 1.15f;
      else if (after >= GROUP_BITS - 16) needed *= 0.92f;
      if (quality < needed) return;
    }
    foundTimes = 1;
    foundPosition = position;
    foundStation = pi;
    summed = false;
  }
  foundAt = count;
  if (foundTimes < 2 || summed) return;
  // Wait with the second of two neighbours until the first had its chance too
  for (uint8_t back = 7; foundTimes < 6 && back <= 16; back++) {
    if (positions[(position + GROUP_BITS - back) % GROUP_BITS].quality() > 0.95f * quality) return;
  }
  if (locked && phase != position && count - lastHit <= HOLD_BLOCKS * BLOCK_BITS) return;        // Good blocks know better
  summed = true;
  summedErrors = 0;
  summedDoubt = 0;
  if (station != pi && dataStation != pi) clearData();
  dataStation = pi;
  station = pi;
  stationScore = 20;
  if (!locked || phase != position) lock(position);
  confirmed = true;
}

// The 26 bits that ended when count was this
uint32_t RdsRaw::wordAt(uint32_t end) const {
  uint32_t word = 0;
  for (uint32_t i = end - BLOCK_BITS; i != end; i++) {
    uint8_t filled = i / 32 == (count - 1) / 32 ? (count - 1) % 32 + 1 : 32;
    word = word << 1 | ((past[(i / 32) % PAST] >> (filled - 1 - i % 32)) & 1);
  }
  return word;
}

// Found the blocks. Decode what came before, except for this last block
void RdsRaw::lock(uint8_t position) {
  locked = true;
  started = confirmed = false;
  phase = position;
  lastHit = count;
  history = 0;
  uint32_t back = (PAST - 1) * 32;
  uint32_t first = count > back ? count - back : 0;
  if (first < delivered) first = delivered;
  uint32_t end = count - (count - first) / BLOCK_BITS * BLOCK_BITS + BLOCK_BITS;
  for (; end < count; end += BLOCK_BITS) {
    addBlock((end + GROUP_BITS - phase) % GROUP_BITS / BLOCK_BITS, wordAt(end), end);
  }
}

RdsRaw::Repair RdsRaw::repair(uint8_t number, uint16_t syndrome, uint32_t &wrong) {
  uint8_t entry = repairs[syndrome ^ offsets[number]];
  if (number == 2) {                                                                             // Version B groups have another offset in block C
    uint8_t other = repairs[syndrome ^ offsets[4]];
    if (other < entry) entry = other;
  }
  wrong = 0;
  if (entry == 0) return CLEAN;
  if (entry == NO_REPAIR) return NONE;
  uint8_t distance = (entry - 1) / 27;
  uint8_t place = (entry - 1) % 27;
  wrong = ReadingError(place);
  if (distance == 0) return SINGLE;
  wrong ^= ReadingError(place + distance);
  return DOUBLE;
}

bool RdsRaw::known(uint8_t number, uint16_t data) const {
  if (number == 0) return data == station && stationScore >= 2;
  for (uint8_t i = 0; i < memoryUsed[number]; i++) if (memory[number][i] == data) return true;
  return false;
}

void RdsRaw::addBlock(uint8_t number, uint32_t word, uint32_t end) {
  uint32_t wrong;
  Repair result = repair(number, Syndrome(word), wrong);
  uint16_t data = (word ^ wrong) >> 10;
  history = history << 1 | (result == CLEAN);

  uint8_t level = 3;
  if (result != NONE) {
    bool seen = known(number, data);
    switch (result) {
      case CLEAN: level = seen || __builtin_popcount(history) >= 4 ? 0 : 1; break;
      case SINGLE: level = seen ? 1 : 2; break;
      default: level = seen ? 1 : 3; break;
    }
    if (number == 0) {
      uint8_t weight = result == CLEAN ? 3 : 1;
      if (data == station) stationScore = stationScore + weight < 20 ? stationScore + weight : 20;
      else if (stationScore > weight) stationScore -= weight;
      else {
        station = data;
        stationScore = weight;
      }
      if (seen) confirmed = true;
    }
    if (number == 1 && (result == CLEAN || (result == SINGLE && seen))) {
      if ((data & SERVICE_BITS) == serviceSeen) service = serviceSeen;
      serviceSeen = data & SERVICE_BITS;
    }
    if (number > 0 && (result == CLEAN || (result == SINGLE && (seen || number > 1)))) {
      uint8_t i = 0;
      while (i < memoryUsed[number] && memory[number][i] != data) i++;
      if (i == memoryUsed[number]) {
        memory[number][memoryNext[number]] = data;
        memoryNext[number] = (memoryNext[number] + 1) % MEMORY;
        if (memoryUsed[number] < MEMORY) memoryUsed[number]++;
      }
    }
  }

  if (number == 0 && summed && result == CLEAN) {                                                // Another PI code on the same position
    if (data == foundStation) summedDoubt = 0;
    else if (++summedDoubt >= 2) clearPositions();
  }

  if (!started) {                                                                                // Sync can come in the middle of a group
    current.errors = 0xFF;
    memset(current.block, 0, sizeof(current.block));
    memset(words, 0, sizeof(words));
    started = true;
  }
  uint8_t place = 6 - 2 * number;
  current.block[number] = level < 3 ? data : 0;
  current.errors = (current.errors & ~(3 << place)) | level << place;

  words[number] = word;
  if (number == 3) {
    started = false;
    finishGroup();
    if (current.errors == 0xFF) return;
    delivered = end;
    queue[head] = current;
    head = (head + 1) % QUEUE;
    if (head == tail) tail = (tail + 1) % QUEUE;
  }
}

// What one group does not give, the groups before it can
void RdsRaw::finishGroup() {
  if (summed && phase == foundPosition && current.errors >> 6 > 1) {
    current.block[0] = foundStation;
    current.errors = (current.errors & 0x3F) | 1 << 6;
  } else if (summed && phase == foundPosition && current.block[0] != foundStation) {
    current.errors = (current.errors & 0x3F) | 2 << 6;
  }
  if (((current.errors >> 4 & 3) > 1 && !matchB()) || !positions) return;
  uint16_t b = current.block[1];
  uint8_t type = b >> 12;
  if (type == 0) {
    sumData(3, name[b & 3]);
  } else if (type == 2 && !(b & 0x0800)) {
    uint8_t flag = (b >> 4) & 1;
    if (flag != textFlag) {
      for (uint8_t i = 0; i < 16; i++) for (uint8_t j = 0; j < 2; j++) text[i][j].clear();
      textFlag = flag;
    }
    sumData(2, text[b & 15][0]);
    sumData(3, text[b & 15][1]);
  }
}

// Block B with too many errors: which of the 1024 blocks with this TP and PTY does it look like? Only groups 0A, 0B
// and 2A, and blocks that were received before, can be the answer, but all others count as competition
static uint32_t typeLevels[32], lowLevels[32];

bool RdsRaw::matchB() {
  if (service == 0xFFFF || words[1] == 0) return false;
  if (lowLevels[1] == 0) {
    for (uint8_t i = 0; i < 32; i++) {
      typeLevels[i] = ToLevels(MakeBlock(1, i << 11) ^ MakeBlock(1, 0));
      lowLevels[i] = ToLevels(MakeBlock(1, i) ^ MakeBlock(1, 0));
    }
  }
  uint32_t possible[32];
  for (uint8_t i = 0; i < 32; i++) possible[i] = i <= 1 || i == 4 ? 0xFFFFFFFF : 0;
  for (uint8_t i = 0; i < memoryUsed[1]; i++) {
    uint16_t data = memory[1][i];
    if ((data & SERVICE_BITS) == service) possible[data >> 11] |= 1UL << (data & 0x1F);
  }
  uint32_t received = ToLevels(words[1] ^ MakeBlock(1, service));
  uint8_t best = 27, second = 27, other = 27;
  uint16_t found = 0;
  for (uint8_t i = 0; i < 32; i++) {
    for (uint8_t j = 0; j < 32; j++) {
      uint8_t errors = __builtin_popcount(received ^ typeLevels[i] ^ lowLevels[j]);
      if (errors > 13) errors = 27 - errors;
      if (!(possible[i] >> j & 1)) {
        if (errors < other) other = errors;
      } else if (errors < best) {
        second = best;
        best = errors;
        found = service | i << 11 | j;
      } else if (errors < second) {
        second = errors;
      }
    }
  }
  if (best > B_ERRORS || second < best + 2 || other <= best) return false;
  current.block[1] = found;
  current.errors = (current.errors & 0xCF) | 1 << 4;
  return true;
}

void RdsRaw::sumData(uint8_t number, Sum &sum) {
  uint8_t place = 6 - 2 * number;
  uint8_t level = current.errors >> place & 3;
  uint32_t word = sum.add(ToLevels(words[number]), DATA_LEAK);
  bool usable = Syndrome(word) == offsets[number] && sum.quality() >= DATA_QUALITY;
  if (level <= (usable ? 0 : 1)) {                                                              // Good by itself. Other data than before: start again from here
    uint32_t good = MakeBlock(number, current.block[number]);
    if (word != good) {
      if (number == 3 && (current.block[1] >> 12) == 0 && sum.quality() > DATA_QUALITY) for (uint8_t i = 0; i < 4; i++) name[i].clear();
      sum.clear();
      sum.add(ToLevels(good), DATA_LEAK);
      sum.add(ToLevels(good), DATA_LEAK);
    }
    return;
  }
  if (!usable) return;
  current.block[number] = word >> 10;
  current.errors = (current.errors & ~(3 << place)) | 1 << place;
}
