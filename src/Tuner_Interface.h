#ifndef TUNER_INTERFACE_H
#define TUNER_INTERFACE_H

void Tuner_I2C_Init();
enum { PATCH_NORMAL = 0, PATCH_AIR = 1, PATCH_SSB = 2, PATCH_NFM = 4, PATCH_POLAR = 8 };           // Changes to the patch; the air band goes with one of the others
bool Tuner_Patch(byte TEF, byte variant = PATCH_NORMAL, bool fast = false);
void Tuner_Patch_Mode(byte TEF, byte variant);
void Tuner_Write_Memory(uint16_t address, uint16_t value);
bool Tuner_Read_Memory(uint16_t address, uint16_t &value);
void Tuner_Set_KHz(byte TEF, byte khz);
#define MPX_SAMPLES 512
bool Tuner_MPX(byte TEF, bool on);
bool Tuner_Deviation_Start(byte TEF, bool polar = false);
bool Tuner_Polar(bool mono);
bool Tuner_Polar_Locked();                       // A polar stereo carrier at 31.25 kHz, also when mono is asked
bool Tuner_Rds2_Start(byte stream);
void Tuner_Rds2_Stop();
bool Tuner_Rds2_Active();
uint16_t Tuner_Rds2_Read(uint16_t *words, uint16_t max);
float Tuner_Rds2_Nominal();
void Tuner_Rds2_Step(uint16_t step);
bool Tuner_Rds2_Switch(byte stream);
extern int8_t rds2Sign;                          // Test: -1 mirrors the carrier (debug/mc)
extern uint32_t rds2Late;                        // Test: times the ring was nearly full
bool Tuner_Deviation(uint16_t &deviation);
uint16_t Tuner_MPX_Samples();
void Tuner_MPX_Start();
bool Tuner_MPX_Ready(unsigned long &rate);
bool Tuner_MPX_Read(uint16_t index, int8_t *samples);
extern uint16_t tunerModel;
bool Tuner_Init_Clock(byte xtal, byte TEF = 0, bool fast = false);
void Tuner_Init(const unsigned char *table);
bool Tuner_WriteBuffer(unsigned char *buf, uint16_t len);
void Tuner_Lock();                                                // The tuner is also read by a task: a command and its answer belong together
void Tuner_Unlock();
bool Tuner_Read_Memory_Now(uint16_t address, uint16_t &value);   // Without the pause of 2 ms, for that task
bool Tuner_ReadBuffer(unsigned char *buf, uint16_t len);
bool Tuner_Table_Write(const unsigned char *tab);
void Tuner_Reset(void);
bool Tuner_Find();
#endif