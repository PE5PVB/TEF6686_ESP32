#ifndef RDS2_H
#define RDS2_H

#include <Arduino.h>

// RDS2: the streams at 66.5, 71.25 and 76 kHz (1, 2 and 3), with the same bits as RDS at 57 kHz (stream 0). The
// patch turns one stream to near 0 Hz and adds it up per quarter of a bit; this follows the carrier and the bit
// clock, and finds the blocks.
struct Rds2Status {
  uint8_t stream;
  bool running, synced;
  uint32_t words, bits, blocks[5], groups, errors;   // blocks: A, B, C, C', D
  float level, offset;                                // Mean size of a quarter, carrier offset in Hz
  uint8_t phase;                                      // Quarter where the bits start
};

bool Rds2Start(uint8_t stream);
// Goes round the streams in mask (bit n = stream n): dwell ms on each that has blocks, 1 s on one without
bool Rds2Cycle(uint8_t mask, uint16_t dwell);
void Rds2Hold();                                     // Stop going round: stay on the stream of now
void Rds2Smart();                                    // Stop going round: go to the stream that sends the missing parts of the logo first
extern uint32_t rds2Groups[4];                       // Complete groups per stream since the start
void Rds2Stop();
void Rds2Forget();                                   // Another station: the file that came in so far is dropped
const Rds2Status &Rds2Get();
bool Rds2Group(uint16_t blocks[4], uint8_t &stream); // The next complete group, oldest first

#endif
