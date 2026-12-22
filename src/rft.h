#ifndef RFT_H
#define RFT_H

#include <Arduino.h>

// RDS2 file transfer (RFT, IEC 62106-2): the station logo, AID 0xFF7F. A pipe is named in an assignment group (AS),
// which also describes the file; the data groups carry 5 bytes each behind a 15-bit segment address, and a CRC-16
// comes for every chunk of 16, 32 or 64 segments. The segments may come on any of the streams 1 to 3.
struct RftStatus {
  uint32_t size;                                     // 0 while no description came
  uint16_t segments, have;                           // In the file, and received and not rejected
  uint16_t chunksOk, chunksBad;                      // Chunks checked against their CRC
  uint8_t fileId, version;
  bool complete, saved;
  char name[24];                                     // The file in SPIFFS, once saved
};

void RftGroup(const uint16_t group[4], uint8_t stream);   // Every complete group of the streams 1 to 3
// Every stream sends the whole file over and over, each from another point. In how many ms a stream sends a
// missing segment, looking from after ms from now; -1 when its place is not known or nothing is missing.
int32_t RftNextMissing(uint8_t stream, uint32_t after);
void RftReset();                                     // Another station: forget the file and free its memory
const RftStatus &RftGet();

#endif
