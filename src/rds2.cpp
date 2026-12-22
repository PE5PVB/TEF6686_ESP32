#include "rds2.h"
#include "Tuner_Interface.h"
#include "rft.h"

static Rds2Status status;
uint16_t *rds2Capture = nullptr;                      // Test: the words as they come, for offline work (debug/mc)
volatile uint16_t rds2Captured = 0, rds2CaptureSize = 0;
static TaskHandle_t task = nullptr;
static volatile bool wanted = false;
static volatile bool rftForget = false;               // The file is forgotten by the task itself, never while it adds to it

static const uint8_t QUEUE = 16;
static uint16_t queue[QUEUE][4];
static uint8_t queueStream[QUEUE];
static volatile uint8_t cycleMask = 0;
static uint16_t cycleDwell = 3000;
static uint32_t switchedAt = 0;
static volatile bool smart = false;
static uint32_t smartAt, groupAt, triedAt[4];
uint32_t rds2Groups[4];
static volatile uint8_t head = 0, tail = 0;

// Offset words of the blocks A, B, C, C' and D
static const uint16_t OFFSETS[5] = {0x0FC, 0x198, 0x168, 0x350, 0x1B4};
static const uint8_t POSITION[5] = {0, 1, 2, 2, 3};

static uint16_t Check(uint16_t data) {
  uint32_t r = (uint32_t)data << 10;
  for (int8_t i = 25; i >= 10; i--) if (r & (1UL << i)) r ^= 0x5B9UL << (i - 10);
  return r & 0x3FF;
}

static int8_t BlockType(uint32_t word) {
  uint16_t syndrome = Check(word >> 10) ^ (word & 0x3FF);
  for (uint8_t i = 0; i < 5; i++) if (syndrome == OFFSETS[i]) return i;
  return -1;
}

// Blocks: found once at a place, then 26 bits further for every next block
static struct {
  uint32_t shift, count, lastAt;
  int8_t lastPosition;
  bool synced;
  uint8_t bad, have;
  uint16_t group[4];
} blocks;

static void Bit(bool bit) {
  blocks.shift = ((blocks.shift << 1) | bit) & 0x3FFFFFF;
  blocks.count++;
  status.bits++;
  if (blocks.synced && blocks.count - blocks.lastAt < 26) return;
  int8_t type = BlockType(blocks.shift);
  if (!blocks.synced) {
    if (type < 0) return;
    uint8_t position = POSITION[type];
    uint32_t distance = blocks.count - blocks.lastAt;
    if (blocks.lastPosition >= 0 && distance % 26 == 0 && distance <= 26 * 4 && (blocks.lastPosition + distance / 26) % 4 == position) {
      blocks.synced = true;
      blocks.bad = 0;
      blocks.have = 0;
    }
    blocks.lastAt = blocks.count;
    blocks.lastPosition = position;
    if (!blocks.synced) return;
  } else {
    blocks.lastAt = blocks.count;
    uint8_t position = (blocks.lastPosition + 1) % 4;
    if (type < 0 || POSITION[type] != position) {
      status.errors++;
      blocks.lastPosition = position;
      blocks.have = 0;
      if (++blocks.bad > 20) {
        blocks.synced = false;
        blocks.lastPosition = -1;
      }
      status.synced = blocks.synced;
      return;
    }
    if (blocks.bad) blocks.bad--;
  }
  status.synced = true;
  status.blocks[type]++;
  uint8_t position = POSITION[type];
  blocks.lastPosition = position;
  if (position == 0) blocks.have = 0;
  if (blocks.have == position) {
    blocks.group[position] = blocks.shift >> 10;
    blocks.have++;
  }
  if (position == 3 && blocks.have == 4) {
    status.groups++;
    uint8_t next = (head + 1) % QUEUE;
    rds2Groups[status.stream]++;
    if (status.stream) RftGroup(blocks.group, status.stream);
    groupAt = millis();
    if (next != tail) {
      memcpy(queue[head], blocks.group, sizeof(blocks.group));
      queueStream[head] = status.stream;
      head = next;
    }
    blocks.have = 0;
  }
}

// The carrier: BPSK, so the sign of the real part takes the data off (Costas). The bit clock: each bit is a half
// bit up and a half bit down, so the sum of 4 quarters with + + - - is largest where the bits start.
static struct {
  float phase, speed, metric[4], last[4], level;
  float clock, clockSum, dither;    // Bit clock: correction of the step of the patch
  uint32_t n;
  uint8_t best;
  bool before;
} demod;

static void Sample(int8_t s, int8_t e) {
  float c = cosf(demod.phase), sn = sinf(demod.phase);
  float re = s * c + e * sn, im = e * c - s * sn;
  float size = fabsf(re) + fabsf(im) + 1;
  demod.level += (size - demod.level) * 0.002f;
  float error = (re >= 0 ? im : -im) / size;
  demod.speed += 0.0001f * error;                     // Slower than the bits: better on RDS at 57 kHz next to L-R
  demod.phase += demod.speed + 0.02f * error;
  if (demod.phase > PI) demod.phase -= 2 * PI;
  if (demod.phase < -PI) demod.phase += 2 * PI;
  status.offset = demod.speed * 4750 / (2 * PI);
  status.level = demod.level;

  uint8_t q = demod.n & 3;
  demod.last[q] = re;
  demod.n++;
  float sum = demod.last[(q + 1) & 3] + demod.last[(q + 2) & 3] - demod.last[(q + 3) & 3] - demod.last[q];
  demod.metric[q] += (fabsf(sum) - demod.metric[q]) * 0.01f;
  if (q == demod.best) {
    bool level = sum > 0;
    Bit(level != demod.before);                       // Difference coding
    demod.before = level;
    uint8_t top = demod.best;
    for (uint8_t i = 0; i < 4; i++) if (demod.metric[i] > demod.metric[top] * 1.1f) top = i;
    demod.best = top;
    status.phase = top;
    // The start of the bits between two quarters: the one on the late side larger means the patch adds up too
    // early, so its clock goes a little slower
    float late = demod.metric[(top + 1) & 3], early = demod.metric[(top + 3) & 3];
    float error = (late - early) / (demod.metric[top] + 1);
    demod.clockSum += error * 0.02f;
    demod.clockSum = constrain(demod.clockSum, -8.0f, 8.0f);
    demod.clock = -(4 * error + demod.clockSum);
  }
}

static void Restart() {
  memset(&demod, 0, sizeof(demod));
  memset(&blocks, 0, sizeof(blocks));
  blocks.lastPosition = -1;
  status.synced = false;
}

static uint8_t SmartChoice(uint32_t now);

static portMUX_TYPE taskLock = portMUX_INITIALIZER_UNLOCKED;

static void Task(void *) {
  static uint16_t words[64];
  uint8_t idle = 0;
  for (;;) {
    if (rftForget) {
      RftReset();
      rftForget = false;
    }
    if (!wanted) {
      vTaskDelay(20 / portTICK_PERIOD_MS);
      if (++idle < 100) continue;                                       // 2 s without work: the task goes, its stack is 4 kB
      bool leave = false;
      portENTER_CRITICAL(&taskLock);
      if (!wanted && !rftForget) {
        task = nullptr;
        leave = true;
      }
      portEXIT_CRITICAL(&taskLock);
      if (leave) vTaskDelete(nullptr);
      continue;
    }
    idle = 0;
    uint32_t now = millis();
    if (cycleMask && now - switchedAt >= (status.synced ? cycleDwell : 1000)) {
      uint8_t next = status.stream;
      for (uint8_t i = 0; i < 4; i++) {
        next = (next + 1) & 3;
        if (cycleMask & (1 << next)) break;
      }
      if (next != status.stream && Tuner_Rds2_Switch(next)) {
        status.stream = next;
        Restart();
      }
      switchedAt = now;
    }
    if (smart && now - switchedAt >= 4000 && now - smartAt >= 1000) {
      smartAt = now;
      const uint8_t next = SmartChoice(now);
      if (next != status.stream && Tuner_Rds2_Switch(next)) {
        status.stream = next;
        triedAt[next] = now;
        Restart();
        switchedAt = now;
      }
    }
    float step = Tuner_Rds2_Nominal() + demod.clock;                   // The fraction by turns: the mean is right
    uint16_t whole = lroundf(step + demod.dither);
    demod.dither += step - whole;
    static uint16_t written = 0;
    if (whole != written) {
      Tuner_Rds2_Step(whole);
      written = whole;
    }
    uint16_t n = Tuner_Rds2_Read(words, 64);
    for (uint16_t i = 0; i < n; i++) {
      if (rds2Capture && rds2Captured < rds2CaptureSize) rds2Capture[rds2Captured++] = words[i];
      Sample((int8_t)(words[i] >> 8), (int8_t)(words[i] & 0xFF));
    }
    status.words += n;
    if (n < 32) vTaskDelay(4 / portTICK_PERIOD_MS);
  }
}

void Rds2Hold() {
  cycleMask = 0;
  smart = false;
}

void Rds2Smart() {
  cycleMask = 0;
  smartAt = millis();
  smart = true;
}

// The stream that sends a missing segment first. A switch costs about 2 s before the blocks come again, and the
// place of a stream is a forecast, so another stream has to be clearly sooner. A stream whose place is not known
// is tried when the next missing segment here is far away.
static uint8_t SmartChoice(uint32_t now) {
  const int32_t COST = 2000, MARGIN = 1500, FAR = 30000;
  const uint8_t here = status.stream;
  const int32_t soonHere = now - groupAt > 8000 ? -1 : RftNextMissing(here, 0);
  uint8_t best = here;
  int32_t soonest = soonHere < 0 ? INT32_MAX : soonHere;
  for (uint8_t s = 1; s <= 3; s++) {
    if (s == here) continue;
    const int32_t soon = RftNextMissing(s, COST);
    if (soon >= 0 && soon + MARGIN < soonest) {
      best = s;
      soonest = soon;
    }
  }
  if (best == here && (soonHere < 0 || soonHere > FAR)) {
    for (uint8_t i = 1; i <= 3; i++) {
      const uint8_t s = (here + i - 1) % 3 + 1;
      if (s != here && RftNextMissing(s, COST) < 0 && now - triedAt[s] > 30000) return s;
    }
  }
  return best;
}

bool Rds2Cycle(uint8_t mask, uint16_t dwell) {
  uint8_t first = 0;
  while (first < 3 && !(mask & (1 << first))) first++;
  if (!Rds2Start(first)) return false;
  cycleDwell = dwell;
  switchedAt = millis();
  cycleMask = mask;
  return true;
}

bool Rds2Start(uint8_t stream) {
  wanted = false;
  cycleMask = 0;
  smart = false;
  memset(rds2Groups, 0, sizeof(rds2Groups));
  vTaskDelay(10 / portTICK_PERIOD_MS);
  memset(&status, 0, sizeof(status));
  Restart();
  head = tail = 0;
  status.stream = stream;
  if (!Tuner_Rds2_Start(stream)) return false;
  status.running = true;
  switchedAt = millis();
  portENTER_CRITICAL(&taskLock);                                         // The task may be on its way out
  wanted = true;
  const bool start = !task;
  if (start) task = (TaskHandle_t)1;                                     // Taken, until the real handle is there
  portEXIT_CRITICAL(&taskLock);
  if (start && xTaskCreatePinnedToCore(Task, "rds2", 4096, nullptr, 2, &task, 0) != pdPASS) {
    task = nullptr;
    wanted = false;
    status.running = false;
    Tuner_Rds2_Stop();
    return false;
  }
  return true;
}

void Rds2Forget() {
  portENTER_CRITICAL(&taskLock);
  const bool running = task;
  if (running) rftForget = true;
  portEXIT_CRITICAL(&taskLock);
  if (!running) RftReset();                                              // No task: nobody else touches the file
}

void Rds2Stop() {
  wanted = false;
  cycleMask = 0;
  smart = false;
  status.running = false;
  vTaskDelay(10 / portTICK_PERIOD_MS);
  Tuner_Rds2_Stop();
}

const Rds2Status &Rds2Get() {
  return status;
}

bool Rds2Group(uint16_t group[4], uint8_t &stream) {
  if (tail == head) return false;
  memcpy(group, queue[tail], sizeof(queue[tail]));
  stream = queueStream[tail];
  tail = (tail + 1) % QUEUE;
  return true;
}
