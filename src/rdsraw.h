#ifndef RDSRAW_H
#define RDSRAW_H

#include <stdint.h>

// RDS decoder for the raw bits of the tuner. It collects evidence for all 104 positions of block A at once, and
// with enough of it decodes the bits from before that moment as well. On a weaker signal the repeats are added
// up bit by bit: every position as if it was block A with the PI code, and blocks C and D per part of the PS and
// the RadioText. A repaired block only counts as good when the same data came by before: on a weak signal most
// repairs are wrong.
class RdsRaw {
  public:
    struct Group {
      uint16_t block[4];
      uint8_t errors;             // 2 bits per block, A first: 0 = good, 1 = repaired and seen before, 2 = doubtful, 3 = no data
    };
    void clear();                 // For another station
    void reset();                 // After lost bits: find the blocks again, what is known of the station stays
    void add(uint32_t bits);      // 32 bits, the oldest one first
    bool get(Group &group);
    bool synced() const { return locked && confirmed; }
    bool sure(uint16_t pi) const { return summed && pi == foundStation; }                        // This PI code came out of many groups together

  private:
    enum Repair : uint8_t { CLEAN, SINGLE, DOUBLE, NONE };                                       // Number of reading errors that were repaired
    void addBit(bool bit);
    void addBlock(uint8_t number, uint32_t word, uint32_t end);
    void lock(uint8_t position);
    uint32_t wordAt(uint32_t end) const;
    static Repair repair(uint8_t number, uint16_t syndrome, uint32_t &wrong);
    static const uint8_t SUM_BITS = 27;  // Levels on the air around one block: one more than its bits
    struct Sum {                  // Repeats of the same block added up. Only words of 32 bits, see Memory()
      volatile int32_t total[SUM_BITS];
      volatile int32_t power;     // Of the noise in it, times 2^20
      void clear();
      uint32_t add(uint32_t levels, uint8_t leak);  // Returns the block as it looks now
      float quality() const;
    };
    static const uint8_t SUMS = 104 + 4 + 16 * 2;
    static Sum *Memory();
    void sumPosition();
    void clearPositions();
    void clearData();
    void finishGroup();
    bool matchB();
    void sumData(uint8_t number, Sum &sum);
    bool known(uint8_t number, uint16_t data) const;
    static const uint8_t QUEUE = 32;
    static const uint8_t MEMORY = 128;
    static const uint8_t PAST = 27;                                                              // Words of 32 bits: 0.7 seconds
    uint32_t shift, count, lastHit;
    uint32_t delivered;           // End of the last group with data
    uint32_t past[PAST];          // The last bits
    int16_t evidence[104];        // Per position where block A can end
    uint32_t history;             // The last 32 blocks, 1 = without errors
    uint16_t memory[4][MEMORY];   // The last data per block number
    uint8_t memoryUsed[4], memoryNext[4];
    uint16_t station;             // The PI code that comes most
    uint8_t stationScore;
    uint16_t service, serviceSeen;  // TP and PTY, the same in every block B; 0xFFFF = not known
    uint32_t levels;              // The last bits as they were on the air, before the difference decoding
    Sum *positions = nullptr;     // Every position as if it was block A
    uint32_t sumCount;            // Bits since the sums were cleared
    uint32_t foundAt;
    uint16_t foundStation, dataStation;
    uint8_t foundPosition, foundTimes;
    bool summed;                  // Station and phase are known from the sums
    uint8_t summedErrors;         // Reading errors in the last blocks A, times 8
    uint8_t summedDoubt;
    Sum *name, (*text)[2];        // 4 parts of the PS and 16 of the RadioText
    uint8_t textFlag;
    uint32_t words[4];            // Blocks of this group as received
    uint8_t phase;
    bool locked, started;
    bool confirmed;               // A PI code came twice
    Group current, queue[QUEUE];
    uint8_t head, tail;
};

#endif
