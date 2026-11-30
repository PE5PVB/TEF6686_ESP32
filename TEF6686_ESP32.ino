#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include <WiFiClient.h>
#include <EEPROM.h>
#include <Wire.h>
#include <math.h>
#include <ESP32Time.h>              // https://github.com/fbiego/ESP32Time
#include <TimeLib.h>                // https://github.com/PaulStoffregen/Time
#include <TFT_eSPI.h>               // https://github.com/PE5PVB/TFT_eSPI_DynamicSpeed
#include <Hash.h>                   // https://github.com/bbx10/Hash_tng/archive/refs/heads/master.zip
#include <RX8010SJ.h>               // https://github.com/Wh1teRabbitHU/RX8010SJ
#include <FS.h>
using fs::FS;
#include <WebServer.h>
#include <SPIFFS.h>
#include "src/NTPupdate.h"
#include "src/WiFiConnect.h"
#ifdef SPEECH_ENGLISH_ONLY             // speech build: English menus, Latin/Greek/symbol glyphs only
#include "src/FONT16_EN.h"
#include "src/FONT28_EN.h"
#include "src/language_en.h"
#else
#include "src/FONT16.h"
#endif
#include "src/speech.h"
#include "driver/gpio.h"
#include "rom/gpio.h"
#include "soc/gpio_sig_map.h"
#ifdef SPEECH_ENGLISH_ONLY
#define SPRITE_BPP 8                    // speech build: 8-bit screen buffers, about 36 KB of RAM for WiFi and the voice
#else
#define SPRITE_BPP 16
#endif
#ifdef SPEECH_AIR_EXPERIMENT
// Experimental bands on the FM receiver (see ToggleBand): 1 = air 118 - 137 MHz, 2 = VHF 136 - 174 MHz.
struct ExBand { const char *name; uint32_t low, high, step; };
static const ExBand exBands[3] = {{"", 0, 0, 0}, {"Air band", 118000, 136975, 25000}, {"V H F", 136000, 140500, 5000}};
byte exBand = 0;
uint32_t exHz[3] = {0, 118100000UL, 136000000UL};   // in Hz, so 12.5 kHz steps stay exact
unsigned int airSavedFM;
bool airAM = false;                     // air band: AM detector from the signal level (BW short press)
#endif
bool speechAFJumped = false;            // the last frequency change came from an AF switch
bool amWide = false;
bool amCar = false;
bool speechBrief = false, speechSignalAfterTune = false, speechHourly = false;   // screen reader settings
bool speechAutoRT = false;
byte speechTuneDelayIdx = 1;            // 0 short 250 ms, 1 normal 450 ms, 2 long 900 ms
#define speechTuneDelay() ((uint32_t)(speechTuneDelayIdx == 0 ? 250 : speechTuneDelayIdx == 2 ? 900 : 450))
bool screenDarkSet = true;              // screen reader: panel and backlight off (on by default)                     // AM car-style noise reduction (AM settings), NXP field values                    // AM "wide audio": the TEF's weak-signal treble/bass cut and softmute off, +6 dB
static const int EE_AM_WIDE = 2305;     // a byte of the removed games' scores; 0xA5 = on

byte ssbMode = 0, ssbOpen = 0;          // experimental: 1 = LSB, 2 = USB (AM receiver, 3 kHz filter, tuned 1 kHz beside)
extern int16_t amTuneOffset;
extern bool amClockShift;
int16_t ssbFineHz = 0;                  // SSB fine tuning beside the 1 kHz grid, -500 .. +499 Hz
void bfoStart(uint32_t hz);
void bfoStop();
void bfoSetStrong(bool strong);
void bfoGate(bool on);
#ifdef SPEECH_AIR_EXPERIMENT
#define airMode (exBand != 0)
static const uint32_t EX_IF_HZ = 70000000UL;   // (converter test only)
// Clock trick: the DP-666 crystal is 12 MHz; declared as 9.216 MHz, the TEF tunes 12 / 9.216 = 1.302 times higher
// than it believes, so its 65 - 108 MHz check covers 84.6 - 140.6 MHz for real.
static const uint32_t XTAL_REAL = 12000000UL;
uint32_t XTAL_CLAIM = 9216000UL;       // a value the TEF supports; the 12 MHz crystal makes it tune 1.302 x higher
bool tefShifted = false;
#define EX_BANDS_IN_CYCLE 0             // the owner dropped the air / VHF experiment (2026-11-29)
#define airKHz (exHz[exBand] / 1000)
#endif
#ifdef SPEECH_NO_CJK_FONTS            // speech build: room for the voice; Chinese menus use the regular fonts
#define FONT16_CHS FONT16
#define FONT28_CHS FONT28
#else
#include "src/FONT16_CHS.h"
#include "src/FONT28_CHS.h"
#endif
#ifndef SPEECH_ENGLISH_ONLY
#include "src/FONT28.h"
#endif
#include "src/FONT48DEC.h"
#include "src/FREQFONT.h"
#include "src/TEF668X.h"
#include "src/constants.h"
#ifndef SPEECH_ENGLISH_ONLY
#include "src/language.h"
#endif
#include "src/gui.h"
#include "src/comms.h"
#include "src/rds.h"
#include "src/touch.h"
#include "src/logbook.h"
#include "src/rtc_rx8010.h"
#include "src/splash.h"
#include "src/audiocues.h"
#ifndef SPEECH_NO_GAMES
#include "src/games.h"
#endif

#define ROTARY_PIN_A    34
#define ROTARY_PIN_B    36
#define ROTARY_BUTTON   39
#define PIN_POT         35
#define BATTERY_PIN     13
#define BANDBUTTON       4
#define BWBUTTON        25
#define MODEBUTTON      26
#define CONTRASTPIN     2
#define STANDBYLED      19
#define SMETERPIN       27
#define TOUCHIRQ        33
#define EXT_IRQ         14

#define DYNAMIC_SPI_SPEED   // uncomment to enable dynamic SPI Speed https://github.com/ohmytime/TFT_eSPI_DynamicSpeed
//#define HAS_AIR_BAND        // uncomment to enable Air Band(Make sure you have Air Band extend board)

TFTPanel tft = TFTPanel(240, 320);  // switched to 320 x 240 at boot for an ARS panel

#ifdef DYNAMIC_SPI_SPEED
bool dynamicspi = true;
#else
bool dynamicspi = false;
#endif

bool advancedRDS;
bool afmethodBold;
bool afpage;
bool afscreen;
bool aftest;
bool artheadold;
bool autoDST;
bool autolog;
bool autologged;
bool autosquelch = true;
bool batterydetect = true;
bool batteryWarningActive;
bool beepresetstart;
bool beepresetstop;
bool BWreset;
bool BWtune;
bool freqkeypadtune;
bool freqBandPicker;
byte freqPickerCount;
byte freqPickerSel;
byte freqPickerBands[5];
int freqPickerFreqs[5];
bool freqKeypadEnabled = true;
bool arsdisplay;
byte freqInputBand;
byte freqKeyFocus;
const byte freqInputBands[5] = {BAND_FM, BAND_OIRT, BAND_LW, BAND_MW, BAND_SW};
bool change;
bool clockampm;
bool compressedold;
bool direction;
bool dropout;
bool dynamicPTYold;
byte audiofeedback;  // AUDIO_OFF, AUDIO_ON or AUDIO_MORSE, see audiocues.h
bool externaltune;
bool findMemoryAF;
bool firstTouchHandled = false;
bool flashing;
bool fmsi;
bool fullsearchrds;
bool hasafold;
bool hasCTold;
bool haseonold;
bool hasrtplusold;
bool hastmcold;
bool initdxscan;
bool invertdisplay;
bool leave;
bool LowLevelInit;
bool memorystore;
bool memreset;
bool memtune;
bool menu;
bool menuopen;
bool mwstepsize;
#ifdef HAS_AIR_BAND
bool airstepsize;
#endif
bool nobattery;
bool NTPupdated;
bool optenc;
bool rdsflagreset;
bool rdsreset;
bool rdsstatscreen;
bool RDSSPYTCP;
bool RDSSPYUSB;
bool RDSstatus;
bool RDSstatusold;
bool rdsstereoold;
bool rotaryaccelerate = true;
bool rtcset;
bool scandxmode;
bool scanholdflag;
bool scanholdonsignal;
bool scanmem;
bool scanmute;
bool screenmute;
bool screensavertriggered = false;
bool seek;
bool seekinit;
bool setextendbw;
bool setupmode;
bool showclock;
bool showlongps;
bool usesquelch;
bool softmuteam;
bool softmutefm;
bool SQ;
bool Stereostatusold;
bool StereoToggle;
bool store;
bool TAold;
bool TPold;
bool touchrepeat = false;
bool touch_detect;
bool tuned;
bool USBmode;
bool XDRGTKdata;
bool XDRGTKMuteScreen;
bool XDRGTKTCP;
bool XDRGTKUSB;
bool XDRMute;
bool XDRScan;
bool wifi;
bool wificonnected;
bool wifiStaticIP;
uint32_t wifiIP;
uint32_t wifiGateway;
uint32_t wifiSubnet;
byte af_counterold;
byte aid_counterold;
byte af;
byte afpagenr;
byte amagc;
byte amnb;
byte amscansens;
byte audiomode;
byte band;
byte bandAM;
byte bandFM;
byte bandforbidden;
byte battery;
byte batteryold;
byte batteryoptions;
byte BWset;
byte BWsettemp;
byte BWsetAM;
byte BWsetFM;
byte BWsetRecall;
byte BWsetOpen, iMSsetOpen, EQsetOpen;  // settings the bandwidth selector was opened with
byte charwidth = 8;
byte chipmodel;
byte hardwaremodel;
byte ContrastSet;
byte CurrentSkin;
byte CurrentTheme;
byte displayflip;
byte ECCold;
byte eonptyold[20];
byte EQset;
byte fmagc;
byte fmscansens;
byte fmdefaultstepsize;
byte fmnb;
byte fmdeemphasis;
byte freqfont;
byte amcodect;
byte amcodectcount;
byte amgain;
byte freqoldcount;
byte HighCutLevel;
byte HighCutOffset;
#ifdef SPEECH_ENGLISH_ONLY
byte items[13] = {10, static_cast<byte>(dynamicspi ? 10 : 9), 7, 10, 10, 10, 10, 10, 10, 9, 4, 8, 10};   // AM + noise reduction; Device + Screen reader; Screen reader page
#else
byte items[13] = {10, static_cast<byte>(dynamicspi ? 10 : 9), 7, 10, 10, 10, 9, 10, 10, 9, 4, 7, 0};
#endif
byte iMSEQ;
byte iMSset;
byte language;
byte licold;
byte longbandpress;
byte memdoublepi;
byte memorypos;
byte memoryposold;
byte memoryposprevious;
byte memoryposstatus;
byte mempionly;
byte memstartpos;
byte memstoppos;
byte menuitem;
byte menupage;
byte MSold;
byte poweroptions;
byte rdsblockold;
byte rdsqualityold;
byte rotarymode;
byte touchrotating;
byte scancancel;
byte scanstart;
byte scanstop;
byte scanhold;
byte scanmodeold;
byte screensaverOptions[5] = {0, 3, 10, 30, 60};
byte screensaverset;
byte showmodulation;
byte showrdserrors;
byte showSWMIBand;
byte submenu;
byte stationlistid;
byte nowToggleSWMIBand = 1;
byte stepsize;
byte StereoLevel;
byte subnetclient;
byte TEF;
byte tot;
byte tunemode;
byte unit;
byte spispeed;
char buff[16];
char eonpicodeold[20][6];
char programTypePrevious[18];
char rabbitearstime[100][21];
const uint8_t* currentFont = nullptr;
float vPerold;
int ActiveColor;
int ActiveColorSmooth;
int AGC;
int AMLevelOffset;
int BackgroundColor;
int BackgroundColor1;
int BackgroundColor2;
int BackgroundColor3;
int BackgroundColor4;
int BackgroundColor5;
int BarSignificantColor;
int BarInsignificantColor;
int BatteryValueColor;
int BatteryValueColorSmooth;
int batupdatetimer;
int berPercentold;
int BWAutoColor;
int BWAutoColorSmooth;
int BWOld;
int bwupdatetimer;
int DeEmphasis;
int DisplayedSegments;
int ForceMono;
int FrameColor;
int FreqColor;
int FreqColorSmooth;
int freq_in = 0;
int freqold;
int GreyoutColor;
int InsignificantColor;
int InsignificantColorSmooth;
int menuoption = ITEM1;
int ModBarInsignificantColor;
int ModBarSignificantColor;
int MStatusold;
bool modLevelForceRedraw = true;
int offsetupdatetimer;
int OStatusold;
int peakholdold;
int peakholdtimer;
int PrimaryColor;
int PrimaryColorSmooth;
int RDSColor;
int RDSColorSmooth;
int RDSDropoutColor;
int RDSDropoutColorSmooth;
int SignificantColor;
int SignificantColorSmooth;
int StereoColor;
int StereoColorSmooth;
int WifiColorHigh;
int WifiColorLow;
int SquelchShow;
int rotary;
int rotarycounter;
int rotarycounteraccelerator;
int rssi;
int rssiold = 200;
int scanner_filter;
int SecondaryColor;
int SecondaryColorSmooth;
int SNRupdatetimer;
int Sqstatusold;
int Squelch;
int Squelchold;
int SStatusold;
int Stereostatus;
int volume;
int XDRBWset;
int XDRBWsetold;
int xPos;
int xPos2;
int xPos3;
int xPos4;
int xPos5;
int16_t OStatus;
int16_t SAvg;
int16_t SAvg2;
int16_t SAvg3;
int16_t SAvg4;
int16_t SAvg5;
int16_t SStatus;
int16_t MP;
int16_t US;
int8_t MPold = 0;
int8_t USold = 0;
int8_t LevelOffset;
int8_t LowLevelSet;
int8_t NTPoffset;    // UTC offset of the clock in whole hours
byte NTPoffsetmin;   // and 0, 15, 30 or 45 minutes further from UTC
int8_t CN;
int8_t CNold;
int8_t VolSet;
float batteryVold;
IPAddress remoteip;
String AIDString;
String cryptedpassword;
String ECColdString;
String ECCString;
String eonpsold[20];
String LIColdString;
String LICString;
String pinstringold;
String PIold;
String PSold;
String ptynold = " ";
String PTYold;
String RabbitearsPassword;
String RabbitearsUser;
String RabbitearsHeader = "POST /tvdx/fm_spot HTTP/1.1\r\nHost: rabbitears.info\r\nUser-Agent: ESP32\r\nAccept: */*\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: ";
String rds_clock;
String rds_clockold;
String rds_date;
String rds_dateold;
String RDSSPYRDS;
String RTold;
String salt;
String saltkey = "                ";
String stationIDold;
String stationStateold;
String StereoStatusCommand;
String StereoStatusCommandold;
String SWMIBandstring = String();
String SWMIBandstringold = String();
String XDRGTK_key;
String XDRGTKRDS;
String XDRGTKRDSold;
uint16_t BW;
uint16_t MStatus;
uint16_t rabbitearspi[100]; // first is for 88.1, 2nd 88.3, etc. to 107.9 MHz
uint16_t SWMIBandPos;
uint16_t SWMIBandPosold;
uint16_t TouchCalData[5];
uint16_t USN;
uint16_t WAM;
uint8_t buff_pos;
unsigned int ConverterSet;
unsigned int freq_scan;
unsigned int frequency;
unsigned int frequency_OIRT;
unsigned int frequency_AM;
unsigned int frequency_LW;
unsigned int frequency_MIBand_11M;
unsigned int frequency_MIBand_120M;
unsigned int frequency_MIBand_13M;
unsigned int frequency_MIBand_15M;
unsigned int frequency_MIBand_160M;
unsigned int frequency_MIBand_16M;
unsigned int frequency_MIBand_19M;
unsigned int frequency_MIBand_22M;
unsigned int frequency_MIBand_25M;
unsigned int frequency_MIBand_31M;
unsigned int frequency_MIBand_41M;
unsigned int frequency_MIBand_49M;
unsigned int frequency_MIBand_60M;
unsigned int frequency_MIBand_75M;
unsigned int frequency_MIBand_90M;
unsigned int frequency_MW;
unsigned int frequency_SW;
#ifdef HAS_AIR_BAND
unsigned int frequency_AIR;
unsigned int AIRHighEdgeSet;
unsigned int AIRLowEdgeSet;
#endif
unsigned int frequencyold;
unsigned int HighEdgeOIRTSet;
unsigned int HighEdgeSet;
unsigned int LowEdgeOIRTSet;
unsigned int logcounter;
unsigned int LowEdgeSet;
unsigned int LWHighEdgeSet;
unsigned int LWLowEdgeSet;
unsigned int mappedfreqold[20];
unsigned int mappedfreqold2[20];
unsigned int mappedfreqold3[20];
unsigned int memstartfreq;
unsigned int memstopfreq;
unsigned int MWHighEdgeSet;
unsigned int MWLowEdgeSet;
unsigned int scanner_end;
unsigned int scanner_start;
unsigned int scanner_step;
unsigned int SWHighEdgeSet;
unsigned int SWLowEdgeSet;
unsigned long afticker;
unsigned long aftickerhold;
unsigned long aftimer;
unsigned long autosquelchtimer;
unsigned long batteryWarningTimer;
unsigned long blockcounterold[33];
unsigned long eonticker;
unsigned long eontickerhold;
unsigned long flashingtimer;
unsigned long keypadtimer;
unsigned long keypadpolltimer;
bool keypadpresent;
unsigned long lastTouchTime = 0;
unsigned long lowsignaltimer;
unsigned long ModulationpreviousMillis;
unsigned long ModulationpeakPreviousMillis;
unsigned long NTPtimer;
unsigned long peakholdmillis;
unsigned long processed_rdsblocksold[33];
unsigned long pslongticker;
unsigned long pslongtickerhold;
unsigned long rtplusticker;
unsigned long rtplustickerhold;
unsigned long rtticker;
unsigned long rttickerhold;
unsigned long rotarytimer;
unsigned long scantimer;
unsigned long screensavertimer;
unsigned long signalstatustimer;
unsigned long tottimer;
unsigned long tuningtimer;
unsigned long udplogtimer;
unsigned long udptimer;
const size_t language_totalnumber = sizeof(myLanguage) / sizeof(myLanguage[0]);
const size_t language_entrynumber = sizeof(myLanguage[0]) / sizeof(myLanguage[0][0]);

struct HSV {
  float h;
  float s;
  float v;
};

mem presets[EE_PRESETS_CNT];
TEF6686 radio;
ESP32Time rtc(0);

TFT_eSprite FrequencySprite = TFT_eSprite(&tft);
TFT_eSprite RDSSprite = TFT_eSprite(&tft);
TFT_eSprite SquelchSprite = TFT_eSprite(&tft);
TFT_eSprite FullLineSprite = TFT_eSprite(&tft);
TFT_eSprite OneBigLineSprite = TFT_eSprite(&tft);
TFT_eSprite SignalSprite = TFT_eSprite(&tft);
TFT_eSprite PSSprite = TFT_eSprite(&tft);

WiFiConnect wc;
WiFiServer Server(7373);
WiFiClient RemoteClient;
WiFiUDP Udp;
WebServer webserver(80);

// Tuner start-up (patch, clock, init table) runs on the other core while the boot
// animation plays; it only uses I2C, the animation only SPI.
struct {
  uint16_t device, hw, sw;
  volatile bool done;
} tunerBoot;

static void TunerBootTask(void *) {
  radio.init(TEF);
  radio.getIdentification(tunerBoot.device, tunerBoot.hw, tunerBoot.sw);
  tunerBoot.done = true;
  vTaskDelete(NULL);
}

// AM audio profile (NXP TEF668X user manual, cmd 45 / 55-58 / 80 for the AM module). Default: the TEF cuts the treble
// down to 1.8 kHz below ~40 dBuV, caps it at 6 kHz, cuts bass dynamically and softmutes weak stations. Wide: none of
// it, and the widest IF filter the chip will take; the level is left alone.
void applyAMAudio() {
  if (ssbMode) return;                          // SSB has its own audio profile
  if (amWide) {
    devTEF_Set_Cmd(TEF_AM, 55, 7, 0, 7000);     // Set_Highcut_Max: dynamic treble cut off
    devTEF_Set_Cmd(TEF_AM, 56, 7, 0, 15000);    // Set_Highcut_Min: no fixed treble limit
    devTEF_Set_Cmd(TEF_AM, 57, 7, 0, 30);       // Set_Lowcut_Max: dynamic bass cut off
    devTEF_Set_Cmd(TEF_AM, 58, 7, 0, 20);       // Set_Lowcut_Min: no fixed bass limit
    devTEF_Set_Cmd(TEF_AM, 45, 7, 0, 250);      // Set_Softmute_Max: off
    radio.setAMNoiseBlanker(amnb);
    devTEF_Set_Cmd(TEF_AM, 80, 5, 0);           // Set_Scaler: 0 dB - wide is about bandwidth, not loudness
  } else if (amCar) {                           // car style, the NXP manual's "improved field performance" values
    devTEF_Set_Cmd(TEF_AM, 52, 9, 2, 470, 200);  // Set_Highcut_Level: start at 47 dBuV (MW / SW advice), 20 dB range
    devTEF_Set_Cmd(TEF_AM, 55, 7, 1, 2700);     // Set_Highcut_Max: weak stations down to 2.7 kHz, not 1.8
    devTEF_Set_Cmd(TEF_AM, 56, 7, 1, 6000);
    devTEF_Set_Cmd(TEF_AM, 57, 7, 1, 120);
    devTEF_Set_Cmd(TEF_AM, 58, 7, 1, 20);
    radio.setSoftmuteAM(softmuteam);
    devTEF_Set_Cmd(TEF_AM, 24, 7, amnb ? 1 : 0, 1200);   // audio noise blanker 120 % ("more suppression")
    devTEF_Set_Cmd(TEF_AM, 80, 5, 0);
  } else {                                      // NXP defaults
    devTEF_Set_Cmd(TEF_AM, 52, 9, 2, 400, 200);  // Set_Highcut_Level default
    devTEF_Set_Cmd(TEF_AM, 55, 7, 1, 1800);
    devTEF_Set_Cmd(TEF_AM, 56, 7, 1, 6000);
    devTEF_Set_Cmd(TEF_AM, 57, 7, 1, 120);
    devTEF_Set_Cmd(TEF_AM, 58, 7, 1, 20);
    radio.setSoftmuteAM(softmuteam);            // the menu setting
    radio.setAMNoiseBlanker(amnb);              // noise blankers back to the menu setting (audio blanker 100 %)
    devTEF_Set_Cmd(TEF_AM, 80, 5, 0);
  }
}

// Screen reader "screen curtain": the panel sleeps (ILI9341 SLEEP IN: its oscillator and charge pumps stop), the
// backlight is off, and the display lines (SCK 18, MOSI 23, DC 17, CS 5) are taken from the SPI bus and left as
// inputs, so the firmware's drawing - still needed, the menu speech reads what is drawn - no longer reaches the
// wires: no SPI edges to be heard on MW. ESP-IDF calls are used, not pinMode(), which would take the SPI bus down.
static const int EE_SCREEN_DARK = 2308;   // 0x5A = off
void saveScreenDark() { EEPROM.writeByte(EE_SCREEN_DARK, screenDarkSet ? 0xA5 : 0x5A); EEPROM.commit(); }
static bool screenDarkNow = false;
static const gpio_num_t screenLines[] = {GPIO_NUM_18, GPIO_NUM_23, (gpio_num_t)TFT_DC, (gpio_num_t)TFT_CS};
static void screenLinesRelease() {
  for (gpio_num_t pin : screenLines) {
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);   // not driven by the SPI unit any more
    gpio_set_direction(pin, GPIO_MODE_INPUT);
  }
  gpio_set_pull_mode((gpio_num_t)TFT_CS, GPIO_PULLUP_ONLY);                // chip select stays inactive
}
static void screenLinesRestore() {
  gpio_set_level((gpio_num_t)TFT_CS, 1);
  gpio_set_direction((gpio_num_t)TFT_CS, GPIO_MODE_OUTPUT);
  gpio_set_direction((gpio_num_t)TFT_DC, GPIO_MODE_OUTPUT);
  gpio_set_direction(GPIO_NUM_18, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(GPIO_NUM_18, VSPICLK_OUT_IDX, false, false);
  gpio_set_direction(GPIO_NUM_23, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(GPIO_NUM_23, VSPID_OUT_IDX, false, false);
}
void applyScreenDark() {
  const bool dark = screenDarkSet && speechEnabled();
  if (dark && !screenDarkNow) {
    tft.writecommand(0x28);                     // DISPLAY OFF
    tft.writecommand(0x10);                     // SLEEP IN
    delay(5);
    analogWrite(CONTRASTPIN, 0);
    screenLinesRelease();
  } else if (!dark && screenDarkNow) {
    screenLinesRestore();
    tft.writecommand(0x11);                     // SLEEP OUT
    delay(120);
    tft.writecommand(0x29);                     // DISPLAY ON
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    if (menu) BuildMenu(); else { BuildDisplay(); SelectBand(); }   // what was drawn meanwhile never arrived
  }
  screenDarkNow = dark;
}
static void keepScreenDark() {                // parts of the firmware set the backlight again
  static uint32_t at = 0;
  if (!screenDarkNow || millis() - at < 1000) return;
  at = millis();
  analogWrite(CONTRASTPIN, 0);
  for (gpio_num_t pin : screenLines) gpio_set_direction(pin, GPIO_MODE_INPUT);
}

// The tuner settings from EEPROM; also after a TEF restart (extended short wave), which forgets them.
void applyRadioSettings() {
  radio.setVolume(VolSet);
  radio.setOffset(LevelOffset);
  radio.setAMOffset(AMLevelOffset);
  if (band > BAND_GAP && band != BAND_AIR) {
    radio.setAMCoChannel(amcodect, amcodectcount);
    radio.setAMAttenuation(amgain);
  }
  radio.setStereoLevel(StereoLevel);
  radio.setHighCutLevel(HighCutLevel);
  radio.setHighCutOffset(HighCutOffset);
  if (!StereoToggle) radio.setMono(true);
  radio.setSoftmuteFM(softmutefm);
  radio.setSoftmuteAM(softmuteam);
  radio.setAMNoiseBlanker(amnb);
  radio.setFMNoiseBlanker(fmnb);
  radio.setAudio(audiomode);
  radio.setDeemphasis(fmdeemphasis);
  radio.setAGC(fmagc);
  radio.setAMAGC(amagc);
  if (fmsi) radio.setFMSI(2); else radio.setFMSI(1);
  applyAMAudio();
}

static bool speechToggledAtBoot = false;

void setup() {
  speechReserve();
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  gpio_set_drive_capability((gpio_num_t) 5, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 16, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 17, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 18, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 19, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 21, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 22, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 23, GPIO_DRIVE_CAP_0);

  setupmode = true;
  EEPROM.begin(EE_TOTAL_CNT);
  if (EEPROM.readByte(EE_BYTE_CHECKBYTE) != EE_CHECKBYTE_VALUE) DefaultSettings();
  speechLoadSettings();
  amWide = EEPROM.readByte(EE_AM_WIDE) == 0xA5;
  amCar = EEPROM.readByte(2307) == 0xA5;
  speechExtraLoad();
  screenDarkSet = EEPROM.readByte(EE_SCREEN_DARK) != 0x5A;

  // An erased or new byte reads 0xFF and means enabled; existing settings are kept.
  freqKeypadEnabled = EEPROM.readByte(EE_BYTE_FREQ_KEYPAD) != 0;
  // A build with ARS defined in the TFT_eSPI User_Setup keeps working: the panel type
  // defaults to ARS until it is set in the menu (a new byte reads 0xFF).
#ifdef ARS
  arsdisplay = EEPROM.readByte(EE_BYTE_ARS_DISPLAY) != 0;
#else
  arsdisplay = EEPROM.readByte(EE_BYTE_ARS_DISPLAY) == 1;
#endif
  frequency = EEPROM.readUInt(EE_UINT16_FREQUENCY_FM);
  frequency_OIRT = EEPROM.readUInt(EE_UINT16_FREQUENCY_OIRT);
  VolSet = EEPROM.readByte(EE_BYTE_VOLSET);
  ConverterSet = EEPROM.readUInt(EE_UINT16_CONVERTERSET);
  LowEdgeSet = EEPROM.readUInt(EE_UINT16_FMLOWEDGESET);
  HighEdgeSet = EEPROM.readUInt(EE_UINT16_FMHIGHEDGESET);
  ContrastSet = EEPROM.readByte(EE_BYTE_CONTRASTSET);
  StereoLevel = EEPROM.readByte(EE_BYTE_STEREOLEVEL);
  bandFM = EEPROM.readByte(EE_BYTE_BANDFM);
  bandAM = EEPROM.readByte(EE_BYTE_BANDAM);
  HighCutLevel = EEPROM.readByte(EE_BYTE_HIGHCUTLEVEL);
  HighCutOffset = EEPROM.readByte(EE_BYTE_HIGHCUTOFFSET);
  LevelOffset = EEPROM.readByte(EE_BYTE_LEVELOFFSET);
  radio.rds.rtbuffer = EEPROM.readByte(EE_BYTE_RTBUFFER);
  audiofeedback = EEPROM.readByte(EE_BYTE_EDGEBEEP);
  if (audiofeedback > AUDIO_MORSE) audiofeedback = AUDIO_OFF;
  softmuteam = EEPROM.readByte(EE_BYTE_SOFTMUTEAM);
  softmutefm = EEPROM.readByte(EE_BYTE_SOFTMUTEFM);
  frequency_AM = EEPROM.readUInt(EE_UINT16_FREQUENCY_AM);
  language = EEPROM.readByte(EE_BYTE_LANGUAGE);
  if (language >= sizeof(myLanguage) / sizeof(myLanguage[0])) language = 0;   // only English in this build
  showrdserrors = EEPROM.readByte(EE_BYTE_SHOWRDSERRORS);
  TEF = EEPROM.readByte(EE_BYTE_TEF);
  displayflip = EEPROM.readByte(EE_BYTE_DISPLAYFLIP);
  rotarymode = EEPROM.readByte(EE_BYTE_ROTARYMODE);
  tunemode = EEPROM.readByte(EE_BYTE_TUNEMODE);
  if (tunemode == TUNE_MAN) stepsize = EEPROM.readByte(EE_BYTE_STEPSIZE); else stepsize = 0;
  optenc = EEPROM.readByte(EE_BYTE_OPTENC);
  iMSset = EEPROM.readByte(EE_BYTE_IMSSET);
  EQset = EEPROM.readByte(EE_BYTE_EQSET);
  band = EEPROM.readByte(EE_BYTE_BAND);
  LowLevelSet = EEPROM.readByte(EE_BYTE_LOWLEVELSET);
  memorypos = EEPROM.readByte(EE_BYTE_MEMORYPOS);
  memoryposprevious = memorypos;
  radio.rds.region = EEPROM.readByte(EE_BYTE_REGION);
  radio.underscore = EEPROM.readByte(EE_BYTE_RDS_UNDERSCORE);
  USBmode = EEPROM.readByte(EE_BYTE_USBMODE);
  wifi = EEPROM.readByte(EE_BYTE_WIFI);
  subnetclient = EEPROM.readByte(EE_BYTE_SUBNETCLIENT);
  wifiStaticIP = (EEPROM.readByte(EE_BYTE_WIFI_STATICIP) == 1);
  wifiIP = EEPROM.readUInt(EE_UINT16_WIFI_IP);
  wifiGateway = EEPROM.readUInt(EE_UINT16_WIFI_GATEWAY);
  wifiSubnet = EEPROM.readUInt(EE_UINT16_WIFI_SUBNET);
  showSWMIBand = EEPROM.readByte(EE_BYTE_SHOWSWMIBAND);
  radio.rds.filter = EEPROM.readByte(EE_BYTE_RDS_FILTER);
  radio.rds.pierrors = EEPROM.readByte(EE_BYTE_RDS_PIERRORS);
  frequency_LW = EEPROM.readUInt(EE_UINT16_FREQUENCY_LW);
  frequency_MW = EEPROM.readUInt(EE_UINT16_FREQUENCY_MW);
  frequency_SW = EEPROM.readUInt(EE_UINT16_FREQUENCY_SW);
#ifdef HAS_AIR_BAND
  frequency_AIR = EEPROM.readUInt(EE_UINT16_FREQUENCY_AIR);
#endif
  XDRGTK_key = EEPROM.readString(EE_STRING_XDRGTK_KEY);
  RabbitearsUser = EEPROM.readString(EE_STRING_RABBITEARSUSER);
  RabbitearsPassword = EEPROM.readString(EE_STRING_RABBITEARSPASSWORD);
  usesquelch = EEPROM.readByte(EE_BYTE_USESQUELCH);
  showmodulation = EEPROM.readByte(EE_BYTE_SHOWMODULATION);
  amnb = EEPROM.readByte(EE_BYTE_AM_NB);
  fmnb = EEPROM.readByte(EE_BYTE_FM_NB);
  audiomode = EEPROM.readByte(EE_BYTE_AUDIOMODE);
  touchrotating = EEPROM.readByte(EE_BYTE_TOUCH_ROTATING);
  hardwaremodel = EEPROM.readByte(EE_BYTE_HARDWARE_MODEL);
  poweroptions = EEPROM.readByte(EE_BYTE_POWEROPTIONS);
  CurrentTheme = EEPROM.readByte(EE_BYTE_CURRENTTHEME);
  if (CurrentTheme >= sizeof(Theme) / sizeof(Theme[0])) CurrentTheme = 0;
  fmdefaultstepsize = EEPROM.readByte(EE_BYTE_FMDEFAULTSTEPSIZE);
  screensaverset = EEPROM.readByte(EE_BYTE_SCREENSAVERSET);
  AMLevelOffset = EEPROM.readInt(EE_INT16_AMLEVELOFFSET);
  unit = EEPROM.readByte(EE_BYTE_UNIT);
  af = EEPROM.readByte(EE_BYTE_AF);
  // AF cannot work behind a converter: the RDS AF list carries the real broadcast
  // frequencies, which do not exist on the tuner side of the converter.
  if (ConverterSet != 0 && af != 0) {
    af = 0;
    EEPROM.writeByte(EE_BYTE_AF, 0);
    EEPROM.commit();
  }
  if (af == 2) radio.rds.afreg = true; else radio.rds.afreg = false;
  StereoToggle = EEPROM.readByte(EE_BYTE_STEREO);
  batteryoptions = EEPROM.readByte(EE_BYTE_BATTERY_OPTIONS);
  amcodect = EEPROM.readByte(EE_BYTE_AM_CO_DECT);
  amcodectcount = EEPROM.readByte(EE_BYTE_AM_CO_DECT_COUNT);
  amgain = EEPROM.readByte(EE_BYTE_AM_RF_GAIN);
  radio.rds.sortaf = EEPROM.readByte(EE_BYTE_SORTAF);
  stationlistid = EEPROM.readByte(EE_BYTE_STATIONLISTID);
  fmdeemphasis = EEPROM.readByte(EE_BYTE_FM_DEEMPHASIS);
  BWsetFM = EEPROM.readByte(EE_BYTE_BWSET_FM);
  BWsetAM = EEPROM.readByte(EE_BYTE_BWSET_AM);
  nowToggleSWMIBand = EEPROM.readByte(EE_BYTE_BANDAUTOSW);
  radio.rds.fastps = EEPROM.readByte(EE_BYTE_FASTPS);
  tot = EEPROM.readByte(EE_BYTE_TOT);
  mwstepsize = EEPROM.readByte(EE_BYTE_MWREGION);
#ifdef HAS_AIR_BAND
  airstepsize = EEPROM.readByte(EE_BYTE_AIRSTEPSIZE);
#endif
  spispeed = EEPROM.readByte(EE_BYTE_SPISPEED);
  amscansens = EEPROM.readByte(EE_BYTE_AMSCANSENS);
  fmscansens = EEPROM.readByte(EE_BYTE_FMSCANSENS);
  freqfont = EEPROM.readByte(EE_BYTE_FREQFONT);
  CurrentSkin = EEPROM.readByte(EE_BYTE_SKIN);
  XDRGTKMuteScreen = EEPROM.readByte(EE_BYTE_XDRGTKMUTE);
  fmagc = EEPROM.readByte(EE_BYTE_FMAGC);
  amagc = EEPROM.readByte(EE_BYTE_AMAGC);
  fmsi = EEPROM.readByte(EE_BYTE_FMSI);
  scanstart = EEPROM.readByte(EE_BYTE_SCANSTART);
  scanstop = EEPROM.readByte(EE_BYTE_SCANSTOP);
  scanhold = EEPROM.readByte(EE_BYTE_SCANHOLD);
  scanmem = EEPROM.readByte(EE_BYTE_SCANMEM);
  scancancel = EEPROM.readByte(EE_BYTE_SCANCANCEL);
  scanmute = EEPROM.readByte(EE_BYTE_SCANMUTE);
  autosquelch = EEPROM.readByte(EE_BYTE_AUTOSQUELCH);
  longbandpress = EEPROM.readByte(EE_BYTE_LONGBANDPRESS);
  showclock = EEPROM.readByte(EE_BYTE_SHOWCLOCK);
  showlongps = EEPROM.readByte(EE_BYTE_SHOWLONGPS);
  memstartfreq = EEPROM.readUInt(EE_UINT16_MEMSTARTFREQ);
  memstopfreq = EEPROM.readUInt(EE_UINT16_MEMSTOPFREQ);
  memstartpos = EEPROM.readByte(EE_BYTE_MEMSTARTPOS);
  memstoppos = EEPROM.readByte(EE_BYTE_MEMSTOPPOS);
  mempionly = EEPROM.readByte(EE_BYTE_MEMPIONLY);
  memdoublepi = EEPROM.readByte(EE_BYTE_MEMDOUBLEPI);
  scanholdonsignal = EEPROM.readByte(EE_BYTE_WAITONLYONSIGNAL);
  TouchCalData[0] = EEPROM.readUInt(EE_UINT16_CALTOUCH1);
  TouchCalData[1] = EEPROM.readUInt(EE_UINT16_CALTOUCH2);
  TouchCalData[2] = EEPROM.readUInt(EE_UINT16_CALTOUCH3);
  TouchCalData[3] = EEPROM.readUInt(EE_UINT16_CALTOUCH4);
  TouchCalData[4] = EEPROM.readUInt(EE_UINT16_CALTOUCH5);
  invertdisplay = EEPROM.readByte(EE_BYTE_INVERTDISPLAY);
  NTPoffset = EEPROM.readByte(EE_BYTE_NTPOFFSET);
  NTPoffsetmin = EEPROM.readByte(EE_BYTE_NTPOFFSET_MIN);
  if (NTPoffsetmin > 45) NTPoffsetmin = 0;  // new byte reads 0xFF
  autolog = EEPROM.readByte(EE_BYTE_AUTOLOG);
  autoDST = EEPROM.readByte(EE_BYTE_AUTODST);
  clockampm = EEPROM.readByte(EE_BYTE_CLOCKAMPM);
  logcounter = EEPROM.readUInt(EE_UINT16_LOGCOUNTER);
  radio.rds.PICTlock = EEPROM.readUInt(EE_UINT16_PICTLOCK);

  ApplySPISpeed();

  LWLowEdgeSet = FREQ_LW_LOW_EDGE_MIN;
  LWHighEdgeSet = FREQ_LW_HIGH_EDGE_MAX;
  MWLowEdgeSet = mwstepsize == false ? FREQ_MW_LOW_EDGE_MIN_9K : FREQ_MW_LOW_EDGE_MIN_10K;
  MWHighEdgeSet = mwstepsize == false ? FREQ_MW_HIGH_EDGE_MAX_9K : FREQ_MW_HIGH_EDGE_MAX_10K;
  SWLowEdgeSet = FREQ_SW_LOW_EDGE_MIN;
  SWHighEdgeSet = FREQ_SW_HIGH_EDGE_MAX;
  LowEdgeOIRTSet = FREQ_FM_OIRT_START;
  HighEdgeOIRTSet = FREQ_FM_OIRT_END;

  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].band = EEPROM.readByte(i + EE_PRESETS_BAND_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].frequency = EEPROM.readUInt((i * 4) + EE_PRESETS_FREQUENCY_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].bw = EEPROM.readByte(i + EE_PRESET_BW_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].ms = EEPROM.readByte(i + EE_PRESET_MS_START);

  for (int i = 0; i < EE_PRESETS_CNT; i++) {
    for (int y = 0; y < 9; y++) {
      presets[i].RDSPS[y] = EEPROM.readByte((i * 9) + y + EE_PRESETS_RDSPS_START);
    }
    for (int y = 0; y < 5; y++) {
      presets[i].RDSPI[y] = EEPROM.readByte((i * 5) + y + EE_PRESETS_RDSPI_START);
    }
  }

  if (USBmode) Serial.begin(19200); else Serial.begin(115200);

  if (iMSset && EQset) iMSEQ = 2;
  else if (!iMSset && EQset) iMSEQ = 3;
  else if (iMSset && !EQset) iMSEQ = 4;
  else iMSEQ = 1;

  switch (band) {
    case BAND_LW:
      frequency_LW = frequency_AM;
      if (stepsize > 3) stepsize = 3;
      break;
    case BAND_MW:
      frequency_MW = frequency_AM;
      if (stepsize > 3) stepsize = 3;
      break;
    case BAND_SW: frequency_SW = frequency_AM; break;
    case BAND_FM:
      if (frequency % 10 != 0) {
        if (fmdefaultstepsize == 1) Round100K(frequency); else Round50K(frequency);
      }
      break;
    case BAND_OIRT:
      if (frequency % FREQ_OIRT_STEP_30K != 2) {
        Round30K(frequency_OIRT);
      }
      break;
  }

  if (arsdisplay) tft.setPanelSize(320, 240);

  tft.init();
  tft.initDMA();

  doTheme();

  SetDisplayRotation();

  tft.invertDisplay(!invertdisplay);

  pinMode(BANDBUTTON, INPUT);
  pinMode(MODEBUTTON, INPUT);
  pinMode(BWBUTTON, INPUT);
  pinMode(ROTARY_BUTTON, INPUT);
  pinMode(ROTARY_PIN_A, INPUT);
  pinMode(ROTARY_PIN_B, INPUT);
  pinMode (STANDBYLED, OUTPUT);
  pinMode(TOUCHIRQ, INPUT);
  pinMode(EXT_IRQ, INPUT_PULLUP);
  digitalWrite(STANDBYLED, HIGH);

  attachInterrupt(digitalPinToInterrupt(TOUCHIRQ), Touch_IRQ_Handler, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ROTARY_PIN_A), read_encoder, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ROTARY_PIN_B), read_encoder, CHANGE);

  tft.setSwapBytes(true);
  tft.fillScreen(BackgroundColor);

  SPIFFS.begin(true);

  FrequencySprite.setColorDepth(SPRITE_BPP);
  FrequencySprite.createSprite(200, 50);
  FrequencySprite.setTextDatum(TR_DATUM);
  FrequencySprite.setSwapBytes(true);
  FrequencySprite.setTextWrap(false);

  RDSSprite.setColorDepth(SPRITE_BPP);
  RDSSprite.createSprite(165, 19);
  RDSSprite.setTextDatum(TL_DATUM);
  RDSSprite.setTextWrap(false);

  PSSprite.setColorDepth(SPRITE_BPP);
  PSSprite.createSprite(150, 32);
  PSSprite.setTextDatum(TL_DATUM);
  PSSprite.setSwapBytes(true);
  PSSprite.setTextWrap(false);

  SquelchSprite.setColorDepth(SPRITE_BPP);
  SquelchSprite.createSprite(27, 19);
  SquelchSprite.setTextDatum(TL_DATUM);
  SquelchSprite.setSwapBytes(true);
  SquelchSprite.setTextWrap(false);

  FullLineSprite.setColorDepth(SPRITE_BPP);
  FullLineSprite.createSprite(308, 19);
  FullLineSprite.setSwapBytes(true);
  FullLineSprite.setTextWrap(false);

  OneBigLineSprite.setColorDepth(SPRITE_BPP);
  OneBigLineSprite.createSprite(270, 30);
  OneBigLineSprite.setSwapBytes(true);
  OneBigLineSprite.setTextWrap(false);

  SignalSprite.setColorDepth(SPRITE_BPP);
  SignalSprite.createSprite(80, 48);
  SignalSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  SignalSprite.setTextDatum(TR_DATUM);
  SignalSprite.setSwapBytes(true);
  SignalSprite.setTextWrap(false);

  UpdateFonts(0);

  // Speech build: MODE + BAND held at power-on switch the voice on or off (no help needed to get it back).
  if (digitalRead(BWBUTTON) == HIGH && digitalRead(ROTARY_BUTTON) == HIGH && digitalRead(MODEBUTTON) == LOW && digitalRead(BANDBUTTON) == LOW) {
    speechSetEnabled(!speechEnabled());
    speechSaveSettings();
    speechToggledAtBoot = true;
    Infoboxprint(speechEnabled() ? "Speech on" : "Speech off");
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(MODEBUTTON) == LOW || digitalRead(BANDBUTTON) == LOW) delay(50);
  }
  if (digitalRead(BWBUTTON) == LOW && digitalRead(ROTARY_BUTTON) == HIGH && digitalRead(MODEBUTTON) == HIGH && digitalRead(BANDBUTTON) == HIGH) {
    if (rotarymode == 0) rotarymode = 1; else rotarymode = 0;
    EEPROM.writeByte(EE_BYTE_ROTARYMODE, rotarymode);
    EEPROM.commit();
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(1));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(BWBUTTON) == LOW) delay(50);
  }

  if (digitalRead(BWBUTTON) == HIGH && digitalRead(ROTARY_BUTTON) == HIGH && digitalRead(MODEBUTTON) == LOW && digitalRead(BANDBUTTON) == HIGH) {
    ApplyScreenFlip(!displayflip);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(3));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(MODEBUTTON) == LOW) delay(50);
  }

  // MODE + encoder button at boot: toggle the panel type. Needed when the stored
  // setting does not match the panel and the menu is unreadable.
  if (digitalRead(BWBUTTON) == HIGH && digitalRead(ROTARY_BUTTON) == LOW && digitalRead(MODEBUTTON) == LOW && digitalRead(BANDBUTTON) == HIGH) {
    ApplyArsDisplay(!arsdisplay);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint((String(textUI(350)) + ": " + textUI(arsdisplay ? 31 : 30)).c_str());
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(MODEBUTTON) == LOW || digitalRead(ROTARY_BUTTON) == LOW) delay(50);
  }

  if (digitalRead(BWBUTTON) == HIGH && digitalRead(ROTARY_BUTTON) == HIGH && digitalRead(MODEBUTTON) == HIGH && digitalRead(BANDBUTTON) == LOW) {
    analogWrite(SMETERPIN, 511);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(4));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(BANDBUTTON) == LOW) delay(50);
    analogWrite(SMETERPIN, 0);
  }

  if (digitalRead(BWBUTTON) == HIGH && digitalRead(ROTARY_BUTTON) == LOW && digitalRead(MODEBUTTON) == HIGH && digitalRead(BANDBUTTON) == HIGH) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    if (optenc == 0) {
      optenc = 1;
      Infoboxprint(textUI(6));
    } else {
      optenc = 0;
      Infoboxprint(textUI(7));
    }
    EEPROM.writeByte(EE_BYTE_OPTENC, optenc);
    EEPROM.commit();
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
  }

  if (digitalRead(BWBUTTON) == LOW && digitalRead(ROTARY_BUTTON) == LOW && digitalRead(MODEBUTTON) == HIGH && digitalRead(BANDBUTTON) == HIGH) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    DefaultSettings();
    Infoboxprint(textUI(66));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (digitalRead(ROTARY_BUTTON) == LOW && digitalRead(BWBUTTON) == LOW) delay(50);
    ESP.restart();
  }

  if (digitalRead(BWBUTTON) == LOW && digitalRead(ROTARY_BUTTON) == HIGH && digitalRead(MODEBUTTON) == LOW && digitalRead(BANDBUTTON) == HIGH) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    RunTouchCalibration();
  }

  if (digitalRead(BWBUTTON) == LOW && digitalRead(ROTARY_BUTTON) == HIGH && digitalRead(MODEBUTTON) == HIGH && digitalRead(BANDBUTTON) == LOW) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(69));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    invertdisplay = !invertdisplay;
    tft.invertDisplay(!invertdisplay);
    while (digitalRead(BWBUTTON) == LOW && digitalRead(BANDBUTTON) == LOW) delay(50);
    EEPROM.writeByte(EE_BYTE_INVERTDISPLAY, invertdisplay);
    EEPROM.commit();
  }

  tft.setTouch(TouchCalData);

  tft.fillScreen(BackgroundColor);
  tftPrint(ACENTER, textUI(8), 160, 3, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "Software " + String(VERSION), 160, 152, PrimaryColor, PrimaryColorSmooth, 16);

  tft.fillRect(136, 230, 16, 6, GreyoutColor);
  tft.fillRect(168, 230, 16, 6, GreyoutColor);

  TEF = EEPROM.readByte(EE_BYTE_TEF);
  if (TEF != 102 && TEF != 205) SetTunerPatch();  // first boot: finds the patch version and restarts

  // Boot animation. The tuner loads its patch on the other core meanwhile, and the SPI
  // bus runs at full speed so the animation plays smoothly.
  tunerBoot.done = false;
  xTaskCreatePinnedToCore(TunerBootTask, "tunerboot", 8192, NULL, 1, NULL, 0);
#ifdef DYNAMIC_SPI_SPEED
  tft.setSPISpeed(40);
#endif
#ifndef SPEECH_NO_SPLASH
  SplashIntro();
#else
  tft.fillScreen(TFT_BLACK);
#endif
  for (int x = 0; x <= ContrastSet; x++) {
    analogWrite(CONTRASTPIN, map(x, 0, 100, 15, 255));
    delay(5);
  }
#ifndef SPEECH_NO_SPLASH
  SplashPlay();
#endif
  ApplySPISpeed();
  while (!tunerBoot.done) delay(1);

  tft.fillRect(136, 230, 16, 6, PrimaryColor);

  uint16_t device = tunerBoot.device;
  uint16_t hw = tunerBoot.hw;
  uint16_t sw = tunerBoot.sw;
  if (TEF != (highByte(hw) * 100 + highByte(sw))) SetTunerPatch();

  if (lowByte(device) == 14) {
    fullsearchrds = false;
    fmsi = false;
    chipmodel = 0;
    tft.fillRect(168, 230, 16, 6, PrimaryColor);
    tftPrint(ACENTER, "TEF6686 Lithio", 160, 172, ActiveColor, ActiveColorSmooth, 28);
  } else if (lowByte(device) == 1) {
    fullsearchrds = true;
    chipmodel = 1;
    tft.fillRect(168, 230, 16, 6, PrimaryColor);
    tftPrint(ACENTER, "TEF6687 Lithio FMSI", 160, 172, ActiveColor, ActiveColorSmooth, 28);
  } else if (lowByte(device) == 9) {
    fullsearchrds = false;
    chipmodel = 2;
    fmsi = false;
    tft.fillRect(168, 230, 16, 6, PrimaryColor);
    tftPrint(ACENTER, "TEF6688 Lithio DR", 160, 172, ActiveColor, ActiveColorSmooth, 28);
  } else if (lowByte(device) == 3) {
    fullsearchrds = true;
    chipmodel = 3;
    tft.fillRect(168, 230, 16, 6, PrimaryColor);
    tftPrint(ACENTER, "TEF6689 Lithio FMSI DR", 160, 172, ActiveColor, ActiveColorSmooth, 28);
  } else {
    tftPrint(ACENTER, textUI(9), 160, 172, SignificantColor, SignificantColorSmooth, 28);
    tft.fillRect(168, 230, 16, 6, SignificantColor);
    for (;;);
  }
  tftPrint(ACENTER, "Patch: v" + String(TEF), 160, 202, ActiveColor, ActiveColorSmooth, 28);

  Wire.beginTransmission(0x20);
  Wire.write(0x06);
  Wire.write(0xFF);
  Wire.write(0xFF);
  keypadpresent = (Wire.endTransmission() == 0);
  if (keypadpresent) {
    // Let the inputs settle, then discard one sample. The read also clears a pending INT.
    delay(50);
    Wire.beginTransmission(0x20);
    Wire.write(0x00);
    Wire.endTransmission();
    Wire.requestFrom(0x20, 2);
    while (Wire.available()) Wire.read();
  }

  // Detect and read RX8010SJ RTC if present
  if (rx8010_init()) {
    struct tm t;
    if (rx8010_getTime(&t)) {
      rtc.setTime(mktime(&t));
      rtcset = true;
    }
  }

  if (analogRead(BATTERY_PIN) < 200) batterydetect = false;
  if (!SPIFFS.exists("/logbook.csv")) handleCreateNewLogbook();

  tryWiFi();
  delay(1500);

  applyRadioSettings();
  radio.clearRDS(fullsearchrds);
  radio.setMute();
  LowLevelInit = true;

  if (ConverterSet >= 200) {
    Wire.beginTransmission(0x12);
    Wire.write(ConverterSet >> 8);
    Wire.write(ConverterSet & (0xFF));
    Wire.endTransmission();
  }

  BuildDisplay();
  SelectBand();
  if (tunemode == TUNE_MEM) DoMemoryPosTune();

  setupmode = false;

  if (audiofeedback) radio.tone(50, -5, 2000);
  if (!usesquelch) radio.setUnMute();

  screensavertimer = millis();
  tottimer = millis();

  DBG("[speech] setup done: knob button=%d rotary=%d USBmode=%d\n", digitalRead(ROTARY_BUTTON), rotary, USBmode);
  speechBeforePlay = [] { if (ssbMode) radio.setVolume(VolSet); };       // the voice keeps its level in SSB
  speechAfterPlay = [] { if (ssbMode) radio.setVolume(ssbVolume()); };
  speechMidPlay = [] {                                                     // RDS keeps coming in while the voice speaks
    if (band >= BAND_GAP) return;
    const bool fast = Data_Accelerator;
    Data_Accelerator = true;                                               // no 2 ms pause after the I2C write
    radio.readRDS(showrdserrors);
    Data_Accelerator = fast;
  };
  speechBegin();                     // built-in voice
  applyScreenDark();                 // screen reader: panel and backlight off (setting) (eSpeak NG en+max through the TEF wave generator)
  speechAbortCheck = [] {               // any control stops the voice; the loop then does what was asked
    if (rotary != 0 || digitalRead(ROTARY_BUTTON) == LOW || digitalRead(MODEBUTTON) == LOW ||
        digitalRead(BANDBUTTON) == LOW || digitalRead(BWBUTTON) == LOW) return true;
    if (!keypadpresent || digitalRead(EXT_IRQ) == HIGH) return false;
    // The keypad signals presses and releases alike: read it, and stop only for a key that is down.
    speechBusRelease();
    uint16_t raw = 0xFFFF;
    Wire.beginTransmission(0x20);
    Wire.write(0x00);
    if (Wire.endTransmission() == 0 && Wire.requestFrom(0x20, 2) == 2) { raw = Wire.read(); raw |= Wire.read() << 8; }
    speechBusResume();
    return ((~raw) & 0x0FFF) != 0;
  };
  if (speechToggledAtBoot && !speechEnabled()) cueOnOff(false);          // off: a falling beep instead of words
  {
    String hello = speechTakeEarly() + (speechToggledAtBoot ? "Speech on. Radio ready" : "Radio ready");
    if (!speechBrief && batterydetect) hello += ", battery " + speechBatteryText().substring(0, speechBatteryText().indexOf(','));
    speak(hello + ".");
  }
}

// The frequency as it is shown, for the voice.
static String speechFrequencyText() {
#ifdef SPEECH_AIR_EXPERIMENT
  if (airMode) {
    uint32_t hz = exHz[exBand];
    String k = String(hz % 1000000UL / 100 + 10000).substring(1);   // four decimals: 145.5125
    while (k.length() > 1 && k.endsWith("0")) k.remove(k.length() - 1);
    return String(hz / 1000000UL) + (k == "0" ? "" : "." + k) + " megahertz" + (airAM ? ", A M" : "");
  }
#endif
  if (band == BAND_FM || band == BAND_OIRT) {
    unsigned int f = band == BAND_FM ? frequency + ConverterSet * 100 : frequency_OIRT;   // as on the display
    String dec = String(f % 100 + 100).substring(1);   // two decimals, trailing zero dropped
    if (dec.endsWith("0")) dec.remove(1);
    return String(f / 100) + (dec == "0" ? "" : "." + dec) + " megahertz";
  }
  if (ssbMode && band > BAND_GAP) {      // SSB: to the tens of hertz
    int32_t hz = (int32_t)frequency_AM * 1000 + ssbFineHz;
    String f = String(hz / 1000000) + "." + String(hz % 1000000 / 10 + 100000).substring(1);
    while (f.endsWith("0")) f.remove(f.length() - 1);
    if (f.endsWith(".")) f.remove(f.length() - 1);
    return f + " megahertz" + (ssbMode == 1 ? ", L S B" : ", U S B");
  }
  if (frequency_AM >= 2000) {
    String m = String(frequency_AM / 1000) + "." + String(frequency_AM % 1000 + 1000).substring(1);
    while (m.endsWith("0")) m.remove(m.length() - 1);
    if (m.endsWith(".")) m.remove(m.length() - 1);
    return m + " megahertz" + (ssbMode == 1 ? ", L S B" : ssbMode == 2 ? ", U S B" : "");
  }
  return String(frequency_AM) + " kilohertz" + (ssbMode == 1 ? ", L S B" : ssbMode == 2 ? ", U S B" : "");
}

static const char *speechBandName(byte b) {
  static const char *const names[] = {"O I R T", "F M", "", "Long wave", "Medium wave", "Short wave", "Air band"};
  return b < sizeof(names) / sizeof(names[0]) ? names[b] : "";
}

// Says the frequency when it has stopped changing for a moment (tuning, band change, memory, seek), with the band
// and tuning mode first when they have changed; again when a menu or selector closes. After tuning, the station
// name (RDS PS) is said once when it has arrived.
static uint32_t speechTunedAt = 0;
static void speechWatchFrequency() {
  static uint32_t lastKey = 0, changedAt = 0;
  static byte lastBand = 255, lastMode = 255, lastMem = 255;
  static bool pending = true, wasAway = false, psPending = false;
  static String psSeen;
  static uint32_t psSince = 0;
  const bool away = menu || BWtune || freqkeypadtune || freqBandPicker;
  if (away) { wasAway = true; return; }
  if (wasAway) { wasAway = false; pending = true; changedAt = millis() - speechTuneDelay(); }   // back on the main screen
  const uint32_t key = (uint32_t)tunemode << 28 ^ (uint32_t)memorypos << 20 ^ band * 1000000UL +
                       (band == BAND_OIRT ? frequency_OIRT : band == BAND_FM ? frequency : frequency_AM) ^ ((uint32_t)(ssbFineHz + 1000) << 10)
#ifdef SPEECH_AIR_EXPERIMENT
                       ^ (airMode ? exHz[exBand] / 100 : 0)
#endif
                       ;
  if (key != lastKey) { lastKey = key; changedAt = millis(); pending = true; psPending = band < BAND_GAP; psSeen = ""; return; }
  if (pending && millis() - changedAt >= speechTuneDelay() && !seek) {
    pending = false;
    String s;
    byte shownBand = band;
#ifdef SPEECH_AIR_EXPERIMENT
    if (airMode) shownBand = 100 + exBand;   // experimental band
#endif
    if (shownBand != lastBand) { s = String(shownBand >= 100 ? exBands[shownBand - 100].name : speechBandName(shownBand)) + ", "; lastBand = shownBand; }
    if (tunemode != lastMode) {
      static const char *const modes[] = {"Manual", "Auto", "Memory", "Broadcast band"};
      if (tunemode < sizeof(modes) / sizeof(modes[0]) && tunemode != TUNE_MEM) s += String(modes[tunemode]) + ", ";
    }
    if (tunemode == TUNE_MEM && (memorypos != lastMem || tunemode != lastMode)) {
      s += "Memory " + String(memorypos + 1) + (IsStationEmpty() ? ", empty, " : ", ");
    }
    lastMode = tunemode;
    lastMem = memorypos;
    if (speechAFJumped) { s = "Alternative frequency, " + s; speechAFJumped = false; }
    speak(s + speechFrequencyText());
    speechTunedAt = millis();
  }
  // station name, once per tuning, when it has been the same for a second
  if (psPending && !pending && band < BAND_GAP) {
    String ps = radio.rds.stationName; ps.trim();
    if (ps != psSeen) { psSeen = ps; psSince = millis(); }
    else if (ps.length() && millis() - psSince > 1000 && !speechBusy()) {
      psPending = false;
      String pty = radio.rds.stationType; pty.trim();
      speak(ps + (!speechBrief && pty.length() && pty != "None" ? ", " + pty : ""));   // Full: with the programme type
    }
    if (millis() - changedAt > 30000) psPending = false;
  }
}


// ---- events that only beeped before: watched here, said when they change ----------------------------------------
static String speechStepText() {
  if (stepsize == 0) return "Step normal";
  static const char *const fm[] = {"", "10 kilohertz", "100 kilohertz", "1 megahertz", "10 megahertz"};
  static const char *const am[] = {"", "1 kilohertz", "10 kilohertz", "100 kilohertz", "1 megahertz"};
  return String("Step ") + (band < BAND_GAP ? fm[stepsize % 5] : am[stepsize % 5]);
}
static void speechWatchEvents() {
  static bool first = true;
  static byte lastStep, lastIMS, lastEQ;
  static bool lastStereo, lastSeek, lastStore, lastTA, lastCo;
  static int lastSquelch;
  static uint32_t squelchAt = 0, coAt = 0, batAt = 0, totWarnedFor = 0;
  static String lastMIBand;
  static int lastBatStep = 100;
  if (first) {
    first = false;
    lastStep = stepsize; lastIMS = iMSset; lastEQ = EQset; lastStereo = StereoToggle; lastSeek = seek;
    lastStore = memorystore; lastTA = radio.rds.hasTA; lastCo = WAM; lastSquelch = Squelch; lastMIBand = SWMIBandstring;
    return;
  }
  if (menu || freqkeypadtune || freqBandPicker) { lastStep = stepsize; lastSquelch = Squelch; return; }
  if (stepsize != lastStep) { lastStep = stepsize; speak(speechStepText()); }
  if (StereoToggle != lastStereo && band < BAND_GAP) { lastStereo = StereoToggle; speak(StereoToggle ? "Stereo" : "Mono"); }
  if ((iMSset != lastIMS || EQset != lastEQ) && !BWtune) {     // in the selector the buttons speak for themselves
    lastIMS = iMSset; lastEQ = EQset;
    speak(String("i M S ") + (!iMSset ? "on" : "off") + ", E Q " + (!EQset ? "on" : "off"));
  }
  if (BWtune) { lastIMS = iMSset; lastEQ = EQset; }
  if (seek != lastSeek) {
    lastSeek = seek;
    if (seek) speak(direction ? "Seeking up" : "Seeking down");
  }
  if (memorystore != lastStore) {
    lastStore = memorystore;
    if (memorystore) speak("Store to memory " + String(memorypos + 1) + (IsStationEmpty() ? "" : ", in use") + (speechBrief ? "" : ". Turn to choose, press to store."));
    else speak(IsStationEmpty() ? "Memory " + String(memorypos + 1) + " cleared" : "Stored in memory " + String(memorypos + 1));
  }
  if (band < BAND_GAP && radio.rds.hasTP && radio.rds.hasTA != lastTA) {
    lastTA = radio.rds.hasTA;
    speak(lastTA ? "Traffic announcement" : "Traffic announcement ended");
  } else if (!radio.rds.hasTP) lastTA = radio.rds.hasTA;
  if (band > BAND_GAP && (bool)WAM != lastCo) {                // AM co-channel detector
    lastCo = WAM;
    if (lastCo && millis() - coAt > 30000) { coAt = millis(); speak("Co-channel interference"); }
  }
  if (tunemode == TUNE_MI_BAND && SWMIBandstring != lastMIBand) {
    lastMIBand = SWMIBandstring;
    String b = SWMIBandstring; b.replace(" m", " metres");
    if (b.length()) speak(b + " band");
  }
  // squelch knob: said when it has stopped moving
  if (usesquelch && abs(Squelch - lastSquelch) > 15) { lastSquelch = Squelch; squelchAt = millis(); }
  if (squelchAt && millis() - squelchAt > 700) {
    squelchAt = 0;
    speak(Squelch <= -100 ? String("Squelch off") : Squelch >= 920 ? String("Squelch stereo") : "Squelch " + String(SquelchShow));
  }
  // battery: once at 20 % and at 10 %
  if (batterydetect && millis() - batAt > 30000) {
    batAt = millis();
    float v = analogReadMilliVolts(BATTERY_PIN) * 0.002;
    int pct = constrain((v - BATTERY_LOW_VALUE) / (BATTERY_FULL_VALUE - BATTERY_LOW_VALUE), 0.0, 1.0) * 100;
    int stepNow = pct <= 10 ? 10 : pct <= 20 ? 20 : 100;
    if (stepNow < lastBatStep) speak("Battery " + String(pct) + " percent");
    if (pct > 30) stepNow = 100;
    lastBatStep = stepNow;
  }
  // auto power-off: a warning one minute before
  if (tot > 0) {
    uint32_t end = tottimer + (uint32_t)tot * 60000UL;
    if (millis() + 60000UL >= end && totWarnedFor != tottimer) {
      totWarnedFor = tottimer;
      speak("Switching off in one minute. Press any button to stay on.");
    }
  }
}


// ---- long keypad presses -----------------------------------------------------------------------------------------
static void speechRecallMemory(byte n) {
  byte old = memorypos;
  memorypos = n - 1;
  if (IsStationEmpty()) { memorypos = old; speak("Memory " + String(n) + ", empty"); return; }
  if (tunemode != TUNE_MEM) { tunemode = TUNE_MEM; ShowTuneMode(); }
  DoMemoryPosTune();                          // the frequency watcher says "Memory n, ..."
}
static uint32_t sleepAt = 0, sleepSetAt = 0;
static byte sleepMinutes = 0;
static void speechSleepTimerStep() {
  static const byte steps[] = {0, 15, 30, 60, 90};
  byte i = 0;
  while (i < 5 && steps[i] != sleepMinutes) i++;
  sleepMinutes = steps[(i + 1) % 5];
  sleepSetAt = millis();
  sleepAt = sleepMinutes ? millis() + sleepMinutes * 60000UL : 0;
  speak(sleepMinutes ? "Sleep timer " + String(sleepMinutes) + " minutes" : String("Sleep timer off"));
}
static void speechSleepTimerService() {
  static bool warned = false;
  if (!sleepAt) { warned = false; return; }
  if (!warned && millis() + 60000UL >= sleepAt) { warned = true; speak("Sleep timer, switching off in one minute"); }
  if ((int32_t)(millis() - sleepAt) >= 0) { sleepAt = 0; speechSayNow("Switching off"); deepSleep(); }
}

// Screen reader settings kept in the freed EEPROM bytes: verbosity (2310), signal after tuning (2311),
// hourly time (2312); 0xA5 = on (brief for verbosity).
void speechExtraLoad() {
  speechBrief = EEPROM.readByte(2310) == 0xA5;
  speechSignalAfterTune = EEPROM.readByte(2311) == 0xA5;
  speechHourly = EEPROM.readByte(2312) == 0xA5;
  speechAutoRT = EEPROM.readByte(2313) == 0xA5;
  byte d = EEPROM.readByte(2314);
  speechTuneDelayIdx = d <= 2 ? d : 1;
}
void speechExtraSave() {
  EEPROM.writeByte(2310, speechBrief ? 0xA5 : 0);
  EEPROM.writeByte(2311, speechSignalAfterTune ? 0xA5 : 0);
  EEPROM.writeByte(2312, speechHourly ? 0xA5 : 0);
  EEPROM.writeByte(2313, speechAutoRT ? 0xA5 : 0);
  EEPROM.writeByte(2314, speechTuneDelayIdx);
  EEPROM.commit();
}
static String speechSignalWord() {
  int dbuv = SStatus / 10;                    // dBuV, as the level reads
  if (band < BAND_GAP) return dbuv < 10 ? "no signal" : dbuv < 25 ? "weak" : dbuv < 45 ? "medium" : "strong";
  return dbuv < 15 ? "no signal" : dbuv < 30 ? "weak" : dbuv < 50 ? "medium" : "strong";
}
static void speechAfterTuneService() {        // "strong / weak ..." a second after the frequency was said
  static uint32_t lastTuned = 0;
  if (!speechSignalAfterTune || !speechTunedAt || speechTunedAt == lastTuned) return;
  if (millis() - speechTunedAt < 1300 || speechBusy()) return;
  lastTuned = speechTunedAt;
  if (!menu && !BWtune && !seek) speak(speechSignalWord());
}
static void speechHourlyService() {
  static int lastHour = -1;
  if (!speechHourly) return;
  String t = rds_clock; t.trim();
  if (t.length() < 5 || t[2] != ':') return;
  int h = t.substring(0, 2).toInt(), m = t.substring(3, 5).toInt();
  if (m == 0 && h != lastHour && !menu && !speechBusy()) { lastHour = h; speak("It is " + t.substring(0, 5)); }
  if (m != 0) lastHour = -1;
}

static void speechAutoRTService() {      // radio text read when it changes (and has held for 2 s)
  static String said, seen;
  static uint32_t seenAt = 0, lastTune = 0;
  if (!speechAutoRT || band > BAND_GAP || menu || BWtune || freqkeypadtune) return;
  if (speechTunedAt != lastTune) { lastTune = speechTunedAt; said = ""; seen = ""; }
  String rt = radio.rds.stationText + " " + radio.rds.stationText32; rt.trim();
  if (rt != seen) { seen = rt; seenAt = millis(); return; }
  if (!rt.length() || rt == said || millis() - seenAt < 2000 || speechBusy()) return;
  said = rt;
  speak(rt);
}
static void speechWifiService() {
  static int last = -1;
  int now = wifi ? (WiFi.status() == WL_CONNECTED ? 2 : 1) : 0;
  if (last == -1) { last = now; return; }
  if (now == last) return;
  if (now == 2) speak("Wi-Fi connected, " + WiFi.localIP().toString());
  else if (last == 2) speak("Wi-Fi disconnected");
  last = now;
}

// Long DX press: one phrase with where the radio is.
static String speechStateText() {
  String t = String(band == BAND_FM || band == BAND_OIRT || band > BAND_GAP ? speechBandName(band) : "") + ", " + speechFrequencyText();
  static const char *const modes[] = {"manual", "auto", "memory", "broadcast band"};
  if (tunemode < 4) t += ", " + String(modes[tunemode]) + (tunemode == TUNE_MEM ? " " + String(memorypos + 1) : "");
  if (band < BAND_GAP) {
    String ps = radio.rds.stationName; ps.trim();
    if (ps.length()) t += ", " + ps;
    t += Stereostatus ? ", stereo" : ", mono";
  } else if (ssbMode) t += ssbMode == 1 ? ", L S B" : ", U S B";
  t += ", signal " + speechSignalText();
  return t;
}
static void speechWhereAmI() { speak(speechStateText()); }

// AF screen: the knob goes through the list one entry at a time (alternative frequencies, then other networks);
// RDS statistics: through the screen items. The original firmware leaves the knob unused on these screens.
static void speechListStep(int dir) {
  if (rdsstatscreen) { speechReaderStep(dir); return; }
  static int idx = -1;
  int nAF = 0, nEON = 0;
  while (nAF < 50 && radio.af[nAF].frequency) nAF++;
  byte eonIdx[20];
  for (byte i = 0; i < 20; i++) if (radio.eon[i].picode[0]) eonIdx[nEON++] = i;
  int total = nAF + nEON;
  if (!total) { speak("No alternative frequencies or other networks yet"); return; }
  idx = (idx + dir + total) % total;
  if (idx < 0) idx += total;
  if (idx < nAF) {
    uint16_t f = radio.af[idx].frequency;
    speak("Alternative frequency " + String(idx + 1) + " of " + String(nAF) + ", " + String(f / 100) + "." + String(f % 100 / 10) + " megahertz");
  } else {
    const eon_ &e = radio.eon[eonIdx[idx - nAF]];
    String ps = e.ps; ps.trim();
    String t = "Network " + String(idx - nAF + 1) + " of " + String(nEON) + ", " + (ps.length() ? ps + ", " : String("")) + "P I " + speechSpell(e.picode);
    if (e.mappedfreq) t += ", " + String(e.mappedfreq / 100) + "." + String(e.mappedfreq % 100 / 10);
    if (e.ta) t += ", traffic";
    speak(t);
  }
}


// Entering Advanced RDS, the AF screen or RDS statistics: their name; back on the main screen: where the radio is.
static void speechWatchView() {
  static byte last = 255;
  if (menu || BWtune || freqkeypadtune || freqBandPicker) return;     // those speak for themselves
  byte view = afscreen ? 2 : advancedRDS ? 1 : rdsstatscreen ? 3 : 0;
  if (last == 255) { last = view; return; }
  if (view == last) return;
  if (view == 1) speak("Advanced R D S. D X reads the details.");
  else if (view == 2) speak("Alternative frequencies and other networks. Turn the knob to go through them.");
  else if (view == 3) speak("R D S statistics. Turn the knob or press D X to read.");
  else speak("Main screen, " + speechStateText());
  last = view;
}

// ---- screen reader: DX reads the next item of the screen, Enter (nothing typed) the previous one ---------------
// The item last read stays in focus: when its value changes it is read again (signal at most every 5 s).
static String speechSpell(const char *code) {   // "D3C4" -> "D 3 C 4"
  String o;
  for (const char *p = code; *p; p++) { if (*p != ' ') { if (o.length()) o += ' '; o += *p; } }
  return o;
}
static String speechSignalText() {
  int v = SStatus;                     // as on the display: dBuV, dBf or dBm
  if (unit == 1) v = ((SStatus * 100) + 10875) / 100;
  if (unit == 2) v = round((float(SStatus) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0);
  String s = (v < 0 ? "minus " : "") + String(abs(v) / 10) + "." + String(abs(v) % 10) +
             (unit == 1 ? " dB femtowatt" : unit == 2 ? " dBm" : " dB microvolt");
  if (band < BAND_GAP && CN > 0) s += ", C N " + String(CN) + " dB";
  return s;
}
static String speechBatteryText() {
  float v = analogReadMilliVolts(BATTERY_PIN) * 0.002;
  int pct = constrain((v - BATTERY_LOW_VALUE) / (BATTERY_FULL_VALUE - BATTERY_LOW_VALUE), 0.0, 1.0) * 100;
  return String(pct / 5 * 5) + " percent, " + String(v, 1) + " volt";
}
static String speechAFText() {
  String s; int n = 0;
  for (byte i = 0; i < 50 && radio.af[i].frequency; i++, n++) {
    if (n < 12) s += (s.length() ? ", " : "") + String(radio.af[i].frequency / 100) + "." + String(radio.af[i].frequency % 100 / 10);
  }
  return n ? String(n) + " frequencies: " + s : "none";
}
static String speechEONText() {
  String s; int n = 0;
  for (byte i = 0; i < 20; i++) {
    if (!radio.eon[i].picode[0]) continue;
    n++;
    if (n <= 6) {
      String ps = radio.eon[i].ps; ps.trim();
      s += (s.length() ? ". " : "") + (ps.length() ? ps : speechSpell(radio.eon[i].picode));
      if (radio.eon[i].mappedfreq) s += " " + String(radio.eon[i].mappedfreq / 100) + "." + String(radio.eon[i].mappedfreq % 100 / 10);
    }
  }
  return n ? String(n) + " networks: " + s : "none";
}
static String speechOr(String v, const char *empty) { v.trim(); return v.length() ? v : String(empty); }

// Time and date as the station (RDS CT) or the clock gives them; refreshed here too, the screen does not do it
// while it is off.
static String speechClockText() {
  showCT();
  String t = rds_clock; t.trim();
  if (!t.length()) return "not set";
  String d = rds_date; d.trim();                  // DD-MM-YY
  if (d.length() >= 8 && d[2] == '-' && d[5] == '-') {
    static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                         "September", "October", "November", "December"};
    int day = d.substring(0, 2).toInt(), mon = d.substring(3, 5).toInt(), yr = d.substring(6, 8).toInt();
    if (mon >= 1 && mon <= 12 && day >= 1) t += ", " + String(day) + " " + months[mon - 1] + " " + String(2000 + yr);
  }
  return t;
}

static String speechModeText() {
  static const char *const modes[] = {"Manual", "Auto", "Memory", "Broadcast band"};
  String t = tunemode < 4 ? modes[tunemode] : "";
  if (tunemode == TUNE_MEM) t += " " + String(memorypos + 1) + (memorystore ? ", storing" : "");
  return t + ", " + speechStepText();
}
static String speechFiltersText() {
  if (band > BAND_GAP) return String(BW) + " kilohertz" + (ssbMode == 1 ? ", L S B" : ssbMode == 2 ? ", U S B" : "") + (amWide ? ", wide audio" : "");
  return String(BWset == 0 ? "auto bandwidth" : "fixed bandwidth") + ", i M S " + (!iMSset ? "on" : "off") + ", E Q " + (!EQset ? "on" : "off");
}
static String speechRdsQualityText() {
  if (!radio.rds.hasRDS) return "no R D S";
  int bad = radio.rds.rdsAerror + radio.rds.rdsBerror + radio.rds.rdsCerror + radio.rds.rdsDerror;
  if (!bad) return "all blocks good";
  String t = "errors in block";
  if (radio.rds.rdsAerror) t += " A"; if (radio.rds.rdsBerror) t += " B"; if (radio.rds.rdsCerror) t += " C"; if (radio.rds.rdsDerror) t += " D";
  return t;
}
static String speechRTPlusText() {
  if (!radio.rds.hasRDSplus) return "none";
  String t;
  if (radio.rds.rdsplusTag1 != 169) t += String(textUI(radio.rds.rdsplusTag1)) + ": " + radio.rds.RTContent1;
  if (radio.rds.rdsplusTag2 != 169) t += (t.length() ? ". " : "") + String(textUI(radio.rds.rdsplusTag2)) + ": " + radio.rds.RTContent2;
  return speechOr(t, "none");
}

struct SpeechItem { const char *name; String (*value)(); bool rdsOnly; };
static const SpeechItem speechMainItems[] = {
  {"Frequency", []() -> String {
#ifdef SPEECH_AIR_EXPERIMENT
    if (airMode) return String(exBands[exBand].name) + ", " + speechFrequencyText();
#endif
    return String(speechBandName(band)) + ", " + speechFrequencyText(); }, false},
  {"Station", []() -> String { return speechOr(radio.rds.stationName, "no name"); }, true},
  {"Radio text", []() -> String { String t = radio.rds.stationText + " " + radio.rds.stationText32; return speechOr(t, "none"); }, true},
  {"Signal", []() -> String { return speechSignalText(); }, false},
  {"Stereo", []() -> String { return String(!StereoToggle ? "mono forced" : Stereostatus ? "stereo" : "mono"); }, true},
  {"Program type", []() -> String { return speechOr(String(radio.rds.stationType), "none"); }, true},
  {"P I", []() -> String { return radio.rds.picode[0] ? speechSpell(radio.rds.picode) : String("none"); }, true},
  {"Traffic", []() -> String { return String(radio.rds.hasTP ? "T P" : "no T P") + (radio.rds.hasTA ? ", announcement" : ""); }, true},
  {"Bandwidth", []() -> String { return String(BW) + " kilohertz" + (ssbMode == 1 ? ", L S B" : ssbMode == 2 ? ", U S B" : BWset == 0 ? ", auto" : ""); }, false},
  {"Squelch", []() -> String { return usesquelch ? String(SquelchShow) : String("off"); }, false},
  {"Clock", []() -> String { return speechClockText(); }, false},
  {"Battery", []() -> String { return speechBatteryText(); }, false},
  {"Mode", []() -> String { return speechModeText(); }, false},
  {"Country", []() -> String { return speechOr(radio.rds.ECCtext, "unknown"); }, true},
  {"Modulation", []() -> String { return String(MStatus) + " percent"; }, true},
  {"Multipath and noise", []() -> String { return band < BAND_GAP ? "multipath " + String(constrain(map(MP, 0, 1000, 0, 99), 0, 99)) + ", noise " + String(constrain(map(US, 0, 1000, 0, 99), 0, 99)) : String("not on A M"); }, false},
  {"Offset", []() -> String { return String(OStatus < 0 ? "minus " : "") + String(abs(OStatus) / 10) + "." + String(abs(OStatus) % 10) + " kilohertz"; }, false},
  {"Filters", []() -> String { return speechFiltersText(); }, false},
  {"R D S quality", []() -> String { return speechRdsQualityText(); }, true},
};
static const SpeechItem speechAdvancedItems[] = {
  {"Station", []() -> String { return speechOr(radio.rds.stationName, "no name"); }, true},
  {"Long name", []() -> String { return speechOr(radio.rds.stationNameLong, "none"); }, true},
  {"Program type name", []() -> String { return speechOr(radio.rds.PTYN, "none"); }, true},
  {"Radio text", []() -> String { String t = radio.rds.stationText + " " + radio.rds.stationText32; return speechOr(t, "none"); }, true},
  {"Radio text plus", []() -> String { return speechRTPlusText(); }, true},
  {"P I", []() -> String { return radio.rds.picode[0] ? speechSpell(radio.rds.picode) : String("none"); }, true},
  {"Program type", []() -> String { return speechOr(String(radio.rds.stationType), "none"); }, true},
  {"Decoder flags", []() -> String { return String(radio.rds.hasStereo ? "stereo" : "mono") + (radio.rds.hasArtificialhead ? ", artificial head" : "") + (radio.rds.hasCompressed ? ", compressed" : "") + (radio.rds.hasDynamicPTY ? ", dynamic program type" : ""); }, true},
  {"T M C", []() -> String { return radio.rds.hasTMC ? String("present") : String("none"); }, true},
  {"D A B alternative", []() -> String { return radio.rds.hasDABAF ? "ensemble " + speechSpell(radio.rds.dabafeid) + ", channel " + speechSpell(radio.rds.dabafchannel) : String("none"); }, true},
  {"R D S quality", []() -> String { return speechRdsQualityText(); }, true},
  {"Enhanced radio text", []() -> String { return speechOr(radio.rds.enhancedRTtext, "none"); }, true},
  {"Country", []() -> String { return speechOr(radio.rds.ECCtext, "unknown"); }, true},
  {"Language", []() -> String { return speechOr(radio.rds.LICtext, "unknown"); }, true},
  {"Program item", []() -> String { return radio.rds.hasPIN ? "day " + String(radio.rds.pinDay) + ", " + String(radio.rds.pinHour) + ":" + String(radio.rds.pinMin + 100).substring(1) : String("none"); }, true},
  {"Music or speech", []() -> String { return String(radio.rds.MS == 1 ? "music" : radio.rds.MS == 2 ? "speech" : "unknown"); }, true},
  {"Traffic", []() -> String { return String(radio.rds.hasTP ? "T P" : "no T P") + (radio.rds.hasTA ? ", announcement" : ""); }, true},
  {"Alternative frequencies", []() -> String { return speechAFText(); }, true},
  {"Other networks", []() -> String { return speechEONText(); }, true},
  {"Signal", []() -> String { return speechSignalText(); }, false},
};
static const SpeechItem speechAFItems[] = {
  {"Alternative frequencies", []() -> String { return speechAFText(); }, true},
  {"Other networks", []() -> String { return speechEONText(); }, true},
  {"Station", []() -> String { return speechOr(radio.rds.stationName, "no name"); }, true},
  {"Signal", []() -> String { return speechSignalText(); }, false},
};

static const SpeechItem speechStatsItems[] = {
  {"R D S quality", []() -> String { return speechRdsQualityText(); }, true},
  {"Station", []() -> String { return speechOr(radio.rds.stationName, "no name"); }, true},
  {"P I", []() -> String { return radio.rds.picode[0] ? speechSpell(radio.rds.picode) : String("none"); }, true},
  {"Program type", []() -> String { return speechOr(String(radio.rds.stationType), "none"); }, true},
  {"Signal", []() -> String { return speechSignalText(); }, false},
};

static const SpeechItem *speechItems(byte &count) {
  if (rdsstatscreen) { count = sizeof(speechStatsItems) / sizeof(speechStatsItems[0]); return speechStatsItems; }
  if (afscreen) { count = sizeof(speechAFItems) / sizeof(speechAFItems[0]); return speechAFItems; }
  if (advancedRDS) { count = sizeof(speechAdvancedItems) / sizeof(speechAdvancedItems[0]); return speechAdvancedItems; }
  count = sizeof(speechMainItems) / sizeof(speechMainItems[0]);
  return speechMainItems;
}

static int speechFocus = -1;                 // item in focus on the current view, -1 = none
static const SpeechItem *speechFocusList = nullptr;
static String speechFocusValue;
static uint32_t speechFocusSaidAt = 0;

static void speechReaderStep(int dir) {
  byte count;
  const SpeechItem *items = speechItems(count);
  if (items != speechFocusList) { speechFocusList = items; speechFocus = dir > 0 ? -1 : 0; }
  for (byte tries = 0; tries < count; tries++) {           // skip the RDS items on AM
    speechFocus = (speechFocus + dir + count) % count;
    if (!items[speechFocus].rdsOnly || band < BAND_GAP) break;
  }
  speechFocusValue = items[speechFocus].value();
  speechFocusSaidAt = millis();
  speak(String(items[speechFocus].name) + ", " + speechFocusValue);
}

// The item in focus is read again when it changes (and has stayed changed for a second).
static void speechReaderLive() {
  static uint32_t checkedAt = 0, changedAt = 0;
  static String candidate;
  if (speechFocus < 0 || millis() - checkedAt < 300) return;
  checkedAt = millis();
  byte count;
  const SpeechItem *items = speechItems(count);
  if (items != speechFocusList || speechFocus >= count || menu || BWtune || freqkeypadtune || freqBandPicker) return;
  const SpeechItem &it = items[speechFocus];
  if ((it.rdsOnly && band > BAND_GAP) || !strcmp(it.name, "Frequency")) return;   // tuning is said anyway
  String v = it.value();
  if (!strcmp(it.name, "Signal")) {                         // changes all the time: only steps of 3 dB, every 4 s
    if (abs(v.toFloat() - speechFocusValue.toFloat()) < 3.0 || millis() - speechFocusSaidAt < 4000 || speechBusy()) return;
    speechFocusValue = v;
    speechFocusSaidAt = millis();
    speak(v);
    return;
  }
  if (v == speechFocusValue) { candidate = v; return; }
  if (v != candidate) { candidate = v; changedAt = millis(); return; }
  if (millis() - changedAt < 1000 || speechBusy()) return;
  speechFocusValue = v;
  speechFocusSaidAt = millis();
  speak(v);
}

void loop() {
  if (ssbMode && band < BAND_GAP) { ssbMode = 0; amTuneOffset = 0; bfoStop(); radio.setVolume(VolSet); applyAMAudio(); }
  if (ssbMode) bfoStart((uint32_t)frequency_AM * 1000UL + ssbFineHz);   // the carrier on the dial frequency
#ifdef SPEECH_AIR_EXPERIMENT
  if (airMode && (band != BAND_FM || frequency != exClaimed(exHz[exBand]))) { exBand = 0; bfoStop(); }   // retuned elsewhere
  if (exBand != 1) airAM = false;
  airLog();
#endif
  {
    static uint32_t heapLogAt = 0;   // speech build diagnostics
    if (millis() - heapLogAt > 3000) { heapLogAt = millis(); DBG("[heap] %u free, largest %u, min ever %u, wifi=%d\n", ESP.getFreeHeap(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), ESP.getMinFreeHeap(), wifi); }
  }
  speechWatchFrequency();
  speechWatchEvents();
  keepScreenDark();
  speechSleepTimerService();
  speechAfterTuneService();
  speechHourlyService();
  speechAutoRTService();
  speechWifiService();
  speechWatchView();
  speechReaderLive();
  speechService();
#ifdef SPEECH_AIR_EXPERIMENT
  if (airAM && !menu && !BWtune && !freqkeypadtune && !freqBandPicker && !speechBusy() && rotary == 0) levelAMRun();
#endif
  morseStep();
  wifiPoll();

  if (wifi && !menu) {
    webserver.handleClient();
    ntpPoll();

    if (remoteip != IPAddress(0, 0, 0, 0) && millis() >= udplogtimer + 500) {
      sendUDPlog();
      udplogtimer = millis();
    }

    if (millis() >= NTPtimer + 1800000) {
      NTPupdate();
      NTPtimer = millis();
    }
  }

  if (screenDarkNow) touch_detect = false;   // screen curtain: no touch (its SPI lines are off; a hand on the glass would press things)
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && touch_detect) {
    if (tft.getTouchRawZ() > 100) {  // Check if the touch is active
      uint16_t x = 0, y = 0;
      // Failed or unstable samples must never become screen coordinates.
      if (tft.getTouch(&x, &y) && x < 320 && y < 240) {
        if (!firstTouchHandled) {
          // Handle the initial touch event immediately
          doTouchEvent(x, y);
          firstTouchHandled = true;  // Mark the first touch as handled
          lastTouchTime = millis(); // Start tracking the time for the delay
        } else if (touchrepeat) {
          // Check if the initial 0.5-second delay has passed
          if (millis() - lastTouchTime >= 500) {
            // Repeat the touch action continuously without delay
            doTouchEvent(x, y);
          }
        }
      }
    } else {
      // Touch has been released
      firstTouchHandled = false;  // Reset the first touch flag
      touch_detect = false;       // Reset the touch detection flag
    }
  }

  Communication();

  if (tot != 0) {
    unsigned long totprobe = tot * 60000;
    if (millis() >= tottimer + totprobe) deepSleep();
  }

  CheckBatteryWarning();

  if (!batteryWarningActive) {
  if (!freqkeypadtune && !freqBandPicker && freq_in != 0 && millis() >= keypadtimer + 3000) {
    freq_in = 0;
    ShowFreq(0);
  }

  if (scandxmode) {
    unsigned long waitTime = (scanhold == 0) ? 500 : (scanhold * 1000);
    if (!scanholdflag) scanholdflag = (USN < fmscansens * 30) && (WAM < 230) && (OStatus < 80) && (OStatus > -80);
    bool bypassMillisCheck = scanholdonsignal && !scanholdflag;
    bool shouldScan = bypassMillisCheck || (!bypassMillisCheck && (millis() >= scantimer + waitTime));

    if (shouldScan) {
      if (scanmute && scanholdonsignal) {
        radio.setMute();
        if (!screenmute) tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
        SQ = true;
      }
      scanholdflag = false;
      if (scanmem) {
        memorypos++;
        if (memorypos > scanstop) memorypos = scanstart;
        while (IsStationEmpty() || (presets[memorypos].band != BAND_FM && presets[memorypos].band != BAND_OIRT)) {
          memorypos++;
          if (memorypos > scanstop) {
            memorypos = scanstart;
            break;
          }
        }
        doLog();
        if (memorypos == scanstart) rabbitearssend();
        DoMemoryPosTune();
        radio.clearRDS(fullsearchrds);
        autologged = false;
        ShowMemoryPos();
      } else {
        doLog();
        TuneUp();
        autologged = false;
        ShowFreq(0);
        if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10) + "\n");
      }
      scantimer = millis();
      initdxscan = false;
    } else {
      if (scanmute && scanholdonsignal) {
        radio.setUnMute();
        SQ = false;
        if (!screenmute) tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
      }
    }

    if (millis() >= flashingtimer + 500) {
      flashing = !flashing;
      if (flashing) {
        tft.fillRoundRect(2, 80, 40, 18, 2, SecondaryColor);
        tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, SecondaryColor, 16);
      } else {
        tft.fillRoundRect(2, 80, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, GreyoutColor, 16);
      }
      flashingtimer = millis();
    }

    if (!scanholdflag) delay(100);
    radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);

    if (RabbitearsUser.length() && RabbitearsPassword.length() && radio.rds.region != 0 && radio.rds.correctPI != 0 && frequency >= 8810 && frequency <= 10790 && !(frequency % 10) && ((frequency / 10) % 2)) {
      byte i = (frequency / 10 - 881) / 2;
      if (!rabbitearspi[i]) {
        rabbitearspi[i] = radio.rds.correctPI;

        const time_t epoch = rtc.getEpoch() + rtc.offset;
        strftime(rabbitearstime[i], 21, "%FT%TZ", localtime(&epoch));
      }
    }

    if (!initdxscan) {
      switch (scancancel) {
        case CORRECTPI:
          if (RDSstatus && radio.rds.correctPI != 0) cancelDXScan();
          break;
        case SIGNAL:
          if ((USN < fmscansens * 30) && (WAM < 230) && (OStatus < 80 && OStatus > -80) && (Squelch < SStatus || Squelch == 920)) cancelDXScan();
          break;
      }
    }
  }

  if (millis() >= tuningtimer + 200) rdsflagreset = false;

  if (millis() >= tuningtimer + 2000) {
    if (store) {
      StoreFrequency();
      store = false;
      MorseFrequency(false);
    }
  }

  if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && !afscreen && !rdsstatscreen && !scandxmode) {
    if (af != 0 && dropout && millis() >= aftimer + 1000) {
      aftimer = millis();
      if (radio.af_counter == 0) {
        if (findMemoryAF && radio.rds.correctPI != 0 && tunemode == TUNE_MEM && (USN > 250 || WAM > 250)) {
          radio.setMute();
          tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
          SQ = true;
          if (!screenmute) {
            if (advancedRDS) {
              tft.drawRoundRect(10, 30, 300, 170, 2, ActiveColor);
              tft.fillRoundRect(12, 32, 296, 166, 2, BackgroundColor);
              tftPrint(ACENTER, textUI(34), 160, 100, ActiveColor, ActiveColorSmooth, 28);
            } else {
              ShowFreq(1);
            }
          }

          bool foundmemaf = false;
          for (int x = 8750; x <= 10800; x += 10) {
            if (rotary != 0 || digitalRead(BANDBUTTON) == LOW || digitalRead(MODEBUTTON) == LOW || digitalRead(BWBUTTON) == LOW || digitalRead(ROTARY_BUTTON) == LOW) break;
            radio.SetFreq(x);
            unsigned long millisold = millis();
            while (millis() - millisold < 187) {
              if (!screenmute && !advancedRDS) ShowModLevel();
            }
            if (radio.rds.correctPI == radio.getBlockA()) {
              frequency = x;
              foundmemaf = true;
              break;
            }
          }

          if (!foundmemaf) {
            frequency = freqold;
            radio.SetFreq(frequency);
          }

          if (!screenmute) {
            if (advancedRDS) {
              leave = true;
              BuildAdvancedRDS();
              freq_in = 0;
            } else {
              ShowFreq(0);
            }
          }

          radio.setUnMute();
          SQ = false;
          tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
        }
        findMemoryAF = false;
      } else {
        { unsigned int afFrom = frequency; frequency = radio.TestAF(); if (frequency != afFrom) speechAFJumped = true; }
      }
      if (freqold != frequency) {
        ShowFreq(0);
        dropout = true;
        if (radio.afmethodB) {
          afmethodBold = true;
          radio.clearRDS(fullsearchrds);
        }
      }
      if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10) + "\n");
      if (screenmute) {
        freqold = frequency;
        dropout = false;
      }
      store = true;
    }

    if (band == BAND_FM && af != 0 && radio.rds.correctPI != 0) {
      if ((aftest && millis() >= aftimer + 3000) || ((USN > 250 || WAM > 250) && millis() >= aftimer + 1000)) {
        aftimer = millis();
        aftest = false;
        { unsigned int afFrom = frequency; frequency = radio.TestAF(); if (frequency != afFrom) speechAFJumped = true; }
        if (freqold != frequency) {
          ShowFreq(0);
          dropout = true;
          if (radio.afmethodB) {
            afmethodBold = true;
            radio.clearRDS(fullsearchrds);
          }
          if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10) + "\n");
          if (screenmute) {
            freqold = frequency;
            dropout = false;
          }
          store = true;
        }
      }

      if (band == BAND_FM && millis() >= aftimer + 10000) {
        aftimer = millis();
        if (USN > 150 || WAM > 150) {
          { unsigned int afFrom = frequency; frequency = radio.TestAF(); if (frequency != afFrom) speechAFJumped = true; }
          if (freqold != frequency) {
            ShowFreq(0);
            dropout = true;
            if (radio.afmethodB) {
              afmethodBold = true;
              radio.clearRDS(fullsearchrds);
            }
            if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10) + "\n");
            store = true;
            if (screenmute) {
              freqold = frequency;
              dropout = false;
            }
          }
        }
      }
    }
  }

  if (seek) Seek(direction);

  if ((SStatus / 10 > LowLevelSet) && !LowLevelInit && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && band < BAND_GAP) {
    if (!screenmute && !advancedRDS && !rdsstatscreen && !afscreen) {
      if (showmodulation) {
        tftPrint(ALEFT, "10", 24, 144, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ALEFT, "30", 54, 144, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ALEFT, "50", 84, 144, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ALEFT, "70", 114, 144, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ALEFT, "100", 160, 144, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ACENTER, "A", 7, 128, ActiveColor, ActiveColorSmooth, 16);
        for (byte segments = 0; segments < 87; segments++) {
          if (segments > 54) {
            if (((segments - 53) % 10) == 0) tft.fillRect(16 + (2 * segments), 141, 2, 2, BarSignificantColor);
          } else {
            if (((segments + 1) % 6) == 0) tft.fillRect(16 + (2 * segments), 141, 2, 2, ModBarInsignificantColor);
          }
        }
      }
      if (radio.rds.region == 0) {
        tftPrint(ALEFT, "PI:", 212, 193, ActiveColor, ActiveColorSmooth, 16);
      } else {
        tftPrint(ALEFT, "PI:", 212, 184, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ALEFT, "ID:", 212, 201, ActiveColor, ActiveColorSmooth, 16);
      }
      tftPrint(ALEFT, "PS:", 3, 193, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ALEFT, "RT:", 3, 221, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ALEFT, "PTY:", 3, 163, ActiveColor, ActiveColorSmooth, 16);
      if (!showmodulation) tft.drawLine(16, 143, 189, 143, GreyoutColor); else tft.drawLine(16, 143, 189, 143, ActiveColor);
    }
    LowLevelInit = true;
  }

  if ((SStatus / 10 <= LowLevelSet) && band < BAND_GAP) {
    if (LowLevelInit && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
      if (!screenmute && !rdsstatscreen && !afscreen && !advancedRDS) {
        for (byte segments = 0; segments < 87; segments++) {
          if (segments > 54) {
            if (((segments - 53) % 10) == 0) tft.fillRect(16 + (2 * segments), 141, 2, 2, GreyoutColor);
          } else {
            if (((segments + 1) % 6) == 0) tft.fillRect(16 + (2 * segments), 141, 2, 2, GreyoutColor);
          }
        }
        if (showmodulation) {
          tftPrint(ALEFT, "10", 24, 144, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "30", 54, 144, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "50", 84, 144, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "70", 114, 144, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "100", 160, 144, GreyoutColor, BackgroundColor, 16);
          tftPrint(ACENTER, "A", 7, 128, GreyoutColor, BackgroundColor, 16);
          tft.fillRect(16, 133, 174, 6, GreyoutColor);
        }
        if (radio.rds.region == 0) {
          tftPrint(ALEFT, "PI:", 212, 193, GreyoutColor, BackgroundColor, 16);
        } else {
          tftPrint(ALEFT, "PI:", 212, 184, GreyoutColor, BackgroundColor, 16);
          tftPrint(ALEFT, "ID:", 212, 201, GreyoutColor, BackgroundColor, 16);
        }
        tftPrint(ALEFT, "PS:", 3, 193, GreyoutColor, BackgroundColor, 16);
        tftPrint(ALEFT, "RT:", 3, 221, GreyoutColor, BackgroundColor, 16);
        tftPrint(ALEFT, "PTY:", 3, 163, GreyoutColor, BackgroundColor, 16);
        tft.drawLine(16, 143, 189, 143, GreyoutColor);
        tft.drawBitmap(68, 5, RDSLogo, 35, 22, GreyoutColor);
      }
      modLevelForceRedraw = true;
      LowLevelInit = false;
    }

    if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && (screenmute || radio.rds.correctPI != 0)) readRds();
    if (millis() >= lowsignaltimer + 300) {
      lowsignaltimer = millis();
      if (af || (!screenmute || (screenmute && (XDRGTKTCP || XDRGTKUSB)))) {
        if (band < BAND_GAP) {
          radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
        } else {
          radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
        }
      }
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        doSquelch();
        GetData();
      }
    }

  } else {
    if (af || (!screenmute || (screenmute && (XDRGTKTCP || XDRGTKUSB)))) {
      if (band < BAND_GAP) {
        radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
      } else {
        radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
      }
    }
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
      doSquelch();
      if (millis() >= tuningtimer + 200) readRds();
      GetData();
      if (!screenmute && !rdsstatscreen && !afscreen && !advancedRDS) ShowModLevel();
    }
  }
  }

  if (rotary == -1) {
    tottimer = millis();
    if (batteryWarningActive) {
      batteryWarningActive = false;
      BuildDisplay();
    } else if (screensavertriggered) {
      if (!touchrotating) {
        rotary = 0;
        WakeToSleep(REVERSE);
      } else {
        if (BWtune) doBWtuneUp(); else if (freqBandPicker) FreqPickerMove(true); else if (freqkeypadtune) FreqInputMove(true); else KeyUp();
      }
    } else {
      if (BWtune) doBWtuneUp(); else if (freqBandPicker) FreqPickerMove(true); else if (freqkeypadtune) FreqInputMove(true); else KeyUp();
      if (rotaryaccelerate && rotarycounter > 2 && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        for (int i = 0; i < rotarycounteraccelerator; i++) KeyUp();
        rotarycounter = 0;
      }
      if (screensaverset > 0 && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !screensavertriggered) screensavertimer = millis();
    }
  }

  if (rotary == 1) {
    tottimer = millis();
    if (batteryWarningActive) {
      batteryWarningActive = false;
      BuildDisplay();
    } else if (screensavertriggered) {
      if (!touchrotating) {
        rotary = 0;
        WakeToSleep(REVERSE);
      } else {
        if (BWtune) doBWtuneDown(); else if (freqBandPicker) FreqPickerMove(false); else if (freqkeypadtune) FreqInputMove(false); else KeyDown();
      }
    } else {
      if (BWtune) doBWtuneDown(); else if (freqBandPicker) FreqPickerMove(false); else if (freqkeypadtune) FreqInputMove(false); else KeyDown();
      if (rotaryaccelerate && rotarycounter > 2 && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        for (int i = 0; i < rotarycounteraccelerator; i++) KeyDown();
        rotarycounter = 0;
      }
      if (screensaverset > 0 && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !screensavertriggered) screensavertimer = millis();
    }
  }

  if (digitalRead(BANDBUTTON) == LOW) {
    tottimer = millis();
    if (batteryWarningActive) {
      batteryWarningActive = false;
      BuildDisplay();
      while (digitalRead(BANDBUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (digitalRead(BANDBUTTON) == LOW);
    } else {
      if (freqkeypadtune) {
        FreqInputCycleBand();
        while (digitalRead(BANDBUTTON) == LOW) delay(50);
      } else if (!freqBandPicker) {
        BANDBUTTONPress();
      }
    }
  }

  if (digitalRead(ROTARY_BUTTON) == LOW) {
    tottimer = millis();
    if (batteryWarningActive) {
      batteryWarningActive = false;
      BuildDisplay();
      while (digitalRead(ROTARY_BUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (digitalRead(ROTARY_BUTTON) == LOW);
    } else {
      if (freqBandPicker) {
        FreqPickerConfirm();
        while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
      } else if (freqkeypadtune) {
        FreqInputAction(freqKeyFocus);
        while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
      } else if (!afscreen && !rdsstatscreen) {
        ButtonPress();
      } else if (speechEnabled()) {
        speechRepeat();                      // AF / RDS statistics: the knob button repeats the entry
        while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
      }
    }
  }

  if (digitalRead(MODEBUTTON) == LOW) {
    tottimer = millis();
    if (batteryWarningActive) {
      batteryWarningActive = false;
      BuildDisplay();
      while (digitalRead(MODEBUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (digitalRead(MODEBUTTON) == LOW);
    } else {
      if (freqBandPicker || freqkeypadtune) {
        cueBack();
        CancelFreqEntry();
        while (digitalRead(MODEBUTTON) == LOW) delay(50);
      } else if (!screenmute) {
        ModeButtonPress();
      }
    }
  }

  if (digitalRead(BWBUTTON) == LOW && freqkeypadtune && !screensavertriggered && !batteryWarningActive) {
    tottimer = millis();
    FreqInputBackspace();
    while (digitalRead(BWBUTTON) == LOW) delay(50);
  }

  if (digitalRead(BWBUTTON) == LOW && !BWtune && !freqkeypadtune && !freqBandPicker) {
    tottimer = millis();
    if (batteryWarningActive) {
      batteryWarningActive = false;
      BuildDisplay();
      while (digitalRead(BWBUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (digitalRead(BWBUTTON) == LOW);
    } else {
      if (!screenmute) BWButtonPress();
    }
  }

  // Read the keypad on interrupt, and poll every 25 ms as a safety net.
  // The PCA9555 releases INT by itself when the input returns to the last
  // read state, so a short press between two loop passes would be lost otherwise.
  if (digitalRead(EXT_IRQ) == LOW || (keypadpresent && millis() - keypadpolltimer >= 25)) {
    keypadpolltimer = millis();
    int num;
    num = GetNum();
    if (num != -1)
    {
      if (screensavertriggered) WakeToSleep(REVERSE);
      const bool readerFree = speechEnabled() && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !scandxmode;
      if (readerFree && num >= 201 && num <= 209) {
        speechRecallMemory(num - 200);       // long 1-9: memory 1-9
      } else if (readerFree && num == 200) {
        speechSleepTimerStep();              // long 0: sleep timer 15 / 30 / 60 / 90 / off
      } else if (num == 213) {
        speechRepeat();                      // long Enter: the last phrase again
      } else if (num >= 200) {
        // other long presses: nothing
      } else if (readerFree && num == 126) {
        speechWhereAmI();                    // long DX: band, frequency, mode, station, signal in one phrase
      } else if (readerFree && num == 127) {
        speechReaderStep(1);                 // speech build: DX reads the screen, item by item
      } else if (readerFree && num == 13 && freq_in == 0 && !memorystore) {
        speechReaderStep(-1);                // Enter with nothing typed: the previous item
      } else
      if ((!screenmute || speechEnabled()) && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !advancedRDS && !rdsstatscreen && !afscreen)   // speech build: also with the screen off
      {
        NumpadProcess(num);
      } else if (freqkeypadtune) {
        FreqInputNumber(num);
      } else if (freqBandPicker && num >= 1 && num <= freqPickerCount) {
        freqPickerSel = num - 1;  // digit picks the row directly
        FreqPickerConfirm();
      } else if (freqBandPicker && num == 13) {
        FreqPickerConfirm();
      }
    }
  }

  if (screensaverset > 0 && !screensavertriggered && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && millis() >= screensavertimer + 1000 * screensaverOptions[screensaverset]) WakeToSleep(true);
}

void GetData() {
  if (!afscreen && !rdsstatscreen) ShowSignalLevel();
  if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && !rdsstatscreen) showPS();

  if (band < BAND_GAP && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
    if (advancedRDS && !afscreen && !rdsstatscreen && !screenmute) ShowAdvancedRDS();
    if (!advancedRDS && !afscreen && rdsstatscreen && !screenmute) ShowRDSStatistics();
    if (afscreen && !screenmute) ShowAFEON();
    if (!afscreen && !rdsstatscreen) {
      if (!screenmute) ShowErrors();
      showPTY();
      showECC();
      showRadioText();
      if (millis() >= tuningtimer + 200) doAF();
    }
    showPI();
  }

  ShowStereoStatus();

  if (!screenmute) {
    showCT();
    ShowRSSI();
    ShowOffset();
    ShowBW();
    updateCodetect();
    if (millis() >= tuningtimer + 200 && !wifi) ShowBattery();
  }
}

void WakeToSleep(bool yes) {
  if (yes) {
    screensavertriggered = true;
    switch (poweroptions) {
      case LCD_OFF:
        MuteScreen(1);
        StoreFrequency();
        break;
      case LCD_BRIGHTNESS_1_PERCENT:
        analogWrite(CONTRASTPIN, map(ContrastSet / 100, 0, 100, 15, 255));
        break;
      case LCD_BRIGHTNESS_A_QUARTER:
        analogWrite(CONTRASTPIN, map(ContrastSet / 4, 0, 100, 15, 255));
        break;
      case LCD_BRIGHTNESS_HALF:
        analogWrite(CONTRASTPIN, map(ContrastSet / 2, 0, 100, 15, 255));
        break;
    }
  } else {
    switch (poweroptions) {
      case LCD_OFF:
        MuteScreen(0);
        screensavertriggered = false;
        screensavertimer = millis();
        break;
      case LCD_BRIGHTNESS_1_PERCENT:
      case LCD_BRIGHTNESS_A_QUARTER:
      case LCD_BRIGHTNESS_HALF:
        MuteScreen(0);
        screensavertriggered = false;
        screensavertimer = millis();
        break;
    }
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
  }
}

void CheckBandForbiddenFM () {
  switch (band) {
    case BAND_FM:
      if (bandFM == FM_BAND_OIRT) bandforbidden = 1; else bandforbidden = 0;
      break;
    case BAND_OIRT:
      if (bandFM == FM_BAND_FM) bandforbidden = 1; else bandforbidden = 0;
      break;
  }
}

void doBandSelectionFM() {
  if (band > BAND_GAP) return;

  switch (bandFM) {
    case FM_BAND_ALL:
      break;
    case FM_BAND_OIRT:
      if (band == BAND_FM) {
        band = BAND_OIRT;
        if (frequency_OIRT > FREQ_FM_OIRT_END) {
          frequency_OIRT = FREQ_FM_OIRT_START;
          if (audiofeedback) EdgeBeeper();
        } else if (frequency_OIRT < FREQ_FM_OIRT_START) {
          frequency_OIRT = FREQ_FM_OIRT_END;
          if (audiofeedback) EdgeBeeper();
        }
        SelectBand();
      }
      break;
    case FM_BAND_FM:
      if (band == BAND_OIRT) {
        band = BAND_FM;
        if (frequency > HighEdgeSet * 10) {
          frequency = LowEdgeSet * 10;
          if (audiofeedback) EdgeBeeper();
        } else if (frequency < LowEdgeSet * 10) {
          frequency = HighEdgeSet * 10;
          if (audiofeedback) EdgeBeeper();
        }
        SelectBand();
      }
      break;
    case FM_BAND_NONE:
      ToggleBand(band);
      SelectBand();
      break;
  }
}

void CheckBandForbiddenAM() {
#ifdef HAS_AIR_BAND
  switch (band) {
    case BAND_LW:
      if (bandAM == AM_BAND_MW_SW_AIR || bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_MW_AIR || bandAM == AM_BAND_SW_AIR || bandAM == AM_BAND_MW || bandAM == AM_BAND_SW || bandAM == AM_BAND_AIR)
        bandforbidden = 1;
      else
        bandforbidden = 0;
      break;
    case BAND_MW:
      if (bandAM == AM_BAND_LW_SW_AIR || bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_LW_AIR || bandAM == AM_BAND_SW_AIR || bandAM == AM_BAND_LW || bandAM == AM_BAND_SW || bandAM == AM_BAND_AIR)
        bandforbidden = 1;
      else
        bandforbidden = 0;
      break;
    case BAND_SW:
      if (bandAM == AM_BAND_LW_MW_AIR || bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_LW_AIR || bandAM == AM_BAND_MW_AIR || bandAM == AM_BAND_LW || bandAM == AM_BAND_MW || bandAM == AM_BAND_AIR)
        bandforbidden = 1;
      else
        bandforbidden = 0;
      break;
    case BAND_AIR:
      if (bandAM == AM_BAND_LW_MW_SW || bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_LW || bandAM == AM_BAND_MW || bandAM == AM_BAND_SW)
        bandforbidden = 1;
      else
        bandforbidden = 0;
      break;
  }
#else
  switch (band) {
    case BAND_LW:
      if (bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_MW || bandAM == AM_BAND_SW) bandforbidden = 1;
      else bandforbidden = 0;
      break;
    case BAND_MW:
      if (bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_LW || bandAM == AM_BAND_SW) bandforbidden = 1;
      else bandforbidden = 0;
      break;
    case BAND_SW:
      if (bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_LW || bandAM == AM_BAND_MW) bandforbidden = 1;
      else bandforbidden = 0;
      break;
  }
#endif
}

void doBandSelectionAM() {
  if (band < BAND_GAP) return;

#ifdef HAS_AIR_BAND  // has air band
  switch (bandAM) {
    case AM_BAND_ALL:
      break;
    case AM_BAND_LW_MW_SW:
      if (band == BAND_AIR) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_LW_MW_AIR:
      if (band == BAND_SW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_LW_SW_AIR:
      if (band == BAND_MW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_MW_SW_AIR:
      if (band == BAND_LW) {
        band = BAND_MW;
        SelectBand();
      }
      break;
    case AM_BAND_LW_MW:
      if (band == BAND_SW || band == BAND_AIR) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_LW_SW:
      if (band == BAND_MW || band == BAND_AIR) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_LW_AIR:
      if (band == BAND_MW || band == BAND_SW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_MW_SW:
      if (band == BAND_LW || band == BAND_AIR) {
        band = BAND_MW;
        SelectBand();
      }
      break;
    case AM_BAND_MW_AIR:
      if (band == BAND_LW || band == BAND_SW) {
        band = BAND_MW;
        SelectBand();
      }
      break;
    case AM_BAND_SW_AIR:
      if (band == BAND_LW || band == BAND_MW) {
        band = BAND_SW;
        SelectBand();
      }
      break;
    case AM_BAND_LW:
      if (band != BAND_LW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_MW:
      if (band != BAND_MW) {
        band = BAND_MW;
        SelectBand();
      }
      break;
    case AM_BAND_SW:
      if (band != BAND_SW) {
        band = BAND_SW;
        SelectBand();
      }
      break;
    case AM_BAND_AIR:
      if (band != BAND_AIR) {
        band = BAND_AIR;
        SelectBand();
      }
      break;
  }
#else  // has no air band
  switch (bandAM) {
    case AM_BAND_ALL:
      break;
    case AM_BAND_LW_MW:
      if (band == BAND_SW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_LW_SW:
      if (band == BAND_MW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_MW_SW:
      if (band == BAND_LW) {
        band = BAND_MW;
        SelectBand();
      }
      break;
    case AM_BAND_LW:
      if (band != BAND_LW) {
        band = BAND_LW;
        SelectBand();
      }
      break;
    case AM_BAND_MW:
      if (band != BAND_MW) {
        band = BAND_MW;
        SelectBand();
      }
      break;
    case AM_BAND_SW:
      if (band != BAND_SW) {
        band = BAND_SW;
        SelectBand();
      }
      break;
    case AM_BAND_NONE:
      ToggleBand(band);
      SelectBand();
      break;
  }
#endif
}

void AMjumptoFM() {
  if (bandFM != FM_BAND_NONE) {
    if (bandFM == FM_BAND_FM) band = BAND_FM; else band = BAND_OIRT;
  } else {
    FMjumptoAM();
  }
}

void FMjumptoAM() {
#ifdef HAS_AIR_BAND
  if (bandAM == AM_BAND_ALL || bandAM == AM_BAND_LW_MW_AIR || bandAM == AM_BAND_LW_SW_AIR || bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_LW_AIR || bandAM == AM_BAND_LW) {
    band = BAND_LW;
    if (stepsize > 3) stepsize = 3;
  } else if (bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_MW_AIR || bandAM == AM_BAND_MW) {
    band = BAND_MW;
  } else if (bandAM == AM_BAND_SW_AIR || bandAM == AM_BAND_SW) {
    band = BAND_SW;
  } else if (bandAM == AM_BAND_AIR) {
    band = BAND_AIR;
  }
#else
  if (bandAM == AM_BAND_ALL || bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_LW) {
    band = BAND_LW;
    if (stepsize > 3) stepsize = 3;
  } else if (bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_MW) {
    band = BAND_MW;
  } else if (bandAM == AM_BAND_SW) {
    band = BAND_SW;
  }
#endif
}

#ifdef SPEECH_AIR_EXPERIMENT
// Experimental air band (118 - 137 MHz) on the FM receiver: BAND steps FM -> Air -> AM bands. The TEF6686 is
// specified for 65 - 108 MHz and its FM demodulator does not detect AM, so this is a test of what comes through.
// Converter without wires: GPIO0 radiates a local oscillator; it mixes with the air / VHF signal in the TEF's input
// stage, and the product at 70 MHz is received as usual. Air: LO = f - 70 MHz (48 - 67 MHz). VHF: the LO's 3rd
// harmonic is used, LO = (f - 70 MHz) / 3.
static uint32_t exLOHz(uint32_t t) { return t - EX_IF_HZ <= 60000000UL ? t - EX_IF_HZ : (t - EX_IF_HZ) / 3; }
static uint16_t exClaimed(uint32_t realHz) {     // what the TEF has to be told, in its 10 kHz units
  return (uint16_t)(((uint64_t)realHz * XTAL_CLAIM / XTAL_REAL + 5000) / 10000);
}
// Full restart of the TEF with another declared clock (the reference can only be set at start-up).
static void tefRestartClock(uint32_t claimHz) {
  Tuner_Reset();
  delay(50);
  uint8_t st = 1;
  for (byte r = 0; r < 40 && !(devTEF_APPL_Get_Operation_Status(&st) && st == 0); r++) delay(10);
  Tuner_Patch(TEF);
  delay(50);
  Tuner_Init_ClockHz(claimHz, 0);
  radio.power(1);
  Tuner_Init(tuner_init_tab);
  radio.power(0);                    // normal operation and a preset tune: wakes the receiver (jump tunes alone do not)
  delay(50);
  applyRadioSettings();
  radio.setUnMute();
  DBG("[clock] TEF restarted, declared %lu Hz (boot status %u)\n", (unsigned long)claimHz, st);
}
static void exApplyTuning() {
  frequency = exClaimed(exHz[exBand]);
  radio.SetFreq(frequency);
}

static void airTune(int dir) {
  const ExBand &e = exBands[exBand];
  uint32_t &hz = exHz[exBand];
  hz += dir * (int32_t)e.step;
  if (hz > e.high * 1000UL) hz = e.low * 1000UL; else if (hz < e.low * 1000UL) hz = e.high * 1000UL;
  exApplyTuning();
  radio.clearRDS(fullsearchrds);
  ShowFreq(0);
  levelAMReset();
}
static void airApply() {           // narrowest filter, mono, tuned through the clock trick
  if (!tefShifted) { tefRestartClock(XTAL_CLAIM); tefShifted = true; }
  radio.setFMBandw(56);
  radio.setMono(true);
  exApplyTuning();
}
static void airLog() {
  static uint32_t at = 0;
  if (!airMode || millis() - at < 1000) return;
  at = millis();
  DBG("[%s] %lu Hz (LO %lu, TEF %u): level %d.%d dBuV, USN %u, WAM %u, offset %d, bandwidth %u kHz, mute %d, SQ %d, squelch %d/%d, usesquelch %d\n", exBands[exBand].name, (unsigned long)exHz[exBand], (unsigned long)exLOHz(exHz[exBand]), frequency,
                SStatus / 10, abs(SStatus % 10), USN, WAM, OStatus, BW, radio.mute, SQ, Squelch, SquelchShow, usesquelch);
}
#endif

// Tuning test for the experimental bands: the BFO (a square wave on GPIO0) also radiates its 3rd harmonic, so a
// BFO at a third of the frequency is a small test transmitter. The level is measured with it off and on, at 100 MHz
// (inside the TEF's range, as a control) and at the air / VHF frequency.
static int16_t tuningTestLevel(uint16_t tef, uint32_t beaconHz) {
  if (beaconHz) bfoStart(beaconHz); else bfoStop();
  radio.SetFreq(tef);
  delay(200);
  int32_t sum = 0;
  for (byte i = 0; i < 10; i++) {
    int16_t lv, off; uint16_t usn, wam, bw, mod; int8_t snr;
    radio.getStatus(lv, usn, wam, off, bw, mod, snr);
    sum += lv;
    delay(25);
  }
  return sum / 10;
}

// Harmonic search: can the TEF receive the target on a harmonic of its local oscillator? The test transmitter (BFO
// 3rd harmonic) sits on the target; the FM receiver is swept around target / 2 and the AM receiver around
// target / 5, and the strongest rise of the level over the transmitter-off level is reported.
static int16_t levelNow(bool am) {
  int16_t lv, off; uint16_t a, b2, bw, mod; int8_t snr;
  if (am) radio.getStatusAM(lv, a, b2, off, bw, mod, snr); else radio.getStatus(lv, a, b2, off, bw, mod, snr);
  return lv;
}
// Result through gain/at (Arduino's prototype generator cannot return a struct defined in the .ino).
static void harmonicSweep(bool am, uint32_t centre, uint32_t span, uint32_t step, uint32_t beaconHz, int16_t &gain, uint32_t &at) {
  // centre/span/step in the receiver's own units: FM 10 kHz, AM kHz
  struct { int16_t gain; uint32_t at; } r = {-999, 0};
  if (am) { radio.setAMBandw(8); } else radio.setFMBandw(56);
  for (int pass = 0; pass < 2; pass++) {     // pass 0: transmitter off (noise per point), pass 1: on
    if (pass) bfoStart(beaconHz); else bfoStop();
    static int16_t off[201];
    int i = 0;
    for (uint32_t f = centre - span; f <= centre + span && i < 201; f += step, i++) {
      if (am) radio.SetFreqAM(f); else radio.SetFreq(f);
      delay(am ? 60 : 40);
      int16_t lv = levelNow(am);
      if (!pass) off[i] = lv;
      else if (lv - off[i] > r.gain) { r.gain = lv - off[i]; r.at = f; }
      if (speechAbortCheck && speechAbortCheck()) { bfoStop(); gain = -999; at = 0; return; }
    }
  }
  bfoStop();
  gain = r.gain; at = r.at;
}

// Converter test without any outside signal: the backlight pin (GPIO2) makes 40 MHz, whose 3rd harmonic is a test
// signal at 120 MHz. The TEF listens at 70 MHz. The product appears only when the oscillator on GPIO0 is on as well,
// so the level with both on, over the higher of the two alone, shows whether the mixing works.
// Test signal source: the display's SPI clock (GPIO18) runs continuously from the other core, with the display
// deselected. Its 3rd harmonic is the test signal (26.67 MHz -> 80 MHz, received directly; 40 MHz -> 120 MHz).
static volatile bool spiTestRun = false, spiTestDone = true;
static uint32_t spiTestHz = 0;
static void spiTestTask(void *) {
  static uint8_t zeros[256] = {0};
  digitalWrite(TFT_CS, HIGH);
  SPI.beginTransaction(SPISettings(spiTestHz, MSBFIRST, SPI_MODE0));
  while (spiTestRun) SPI.writeBytes(zeros, sizeof zeros);
  SPI.endTransaction();
  spiTestDone = true;
  vTaskDelete(nullptr);
}
static void spiTest(uint32_t hz) {
  if (spiTestRun) { spiTestRun = false; while (!spiTestDone) delay(1); }
  if (!hz) return;
  spiTestHz = hz;
  spiTestRun = true;
  spiTestDone = false;
  xTaskCreatePinnedToCore(spiTestTask, "spitest", 3072, nullptr, 1, nullptr, 0);
}

static int16_t convLevel(uint32_t rfHz, uint32_t lo) {
  spiTest(rfHz);
  if (lo) bfoStart(lo); else bfoStop();
  delay(250);
  int32_t sum = 0;
  for (byte i = 0; i < 10; i++) { sum += levelNow(false); delay(25); }
  return sum / 10;
}

// Band edge test: where does reception stop above 108 MHz? The test transmitter (BFO on GPIO0, full strength,
// 3rd harmonic) is put on each frequency and the TEF tuned to it. A cliff right after 108.0 MHz points to the tuning
// limit in the chip's ROM; a gradual fall points to the input filter.
// Clock trick test: the test transmitter (BFO 3rd harmonic, full strength) on real 100, 118.1, 125 and 137 MHz, the
// TEF told the shifted frequency. A rise at 118 - 137 means the TEF really tunes there.
// Clock test: how far can the declared clock go before the TEF stops working? For each value the TEF restarts, and
// the test transmitter (BFO 3rd harmonic) is measured at a real 100 MHz (does the chip work at all?) and at a real
// 118.1 MHz where the shift reaches it. The lowest value that works is kept for the air band.
// Clock trick test with the values the TEF supports: 12 MHz (true, control) and 9.216 MHz (x1.302). The test
// transmitter (BFO 3rd harmonic) is put on real 100, 118.1, 125 and 137 MHz, the TEF told the shifted frequency.
// AM detector test: the test transmitter on the air frequency in use, switched on and off at 150 - 2000 Hz, and the
// detector's response read out (how much of each tone gets through, against 150 Hz).
static void airTuningTest() {
  while (digitalRead(BWBUTTON) == LOW) delay(10);
  delay(100);
  rotary = 0;
  speechSayNow("A M detector test. Do not press boot.");
  const uint32_t savedHz = exHz[exBand];
  exHz[exBand] = 136975000UL;               // the strongest point of the test transmitter (+46 dB at 137 MHz)
  exApplyTuning();
  bfoSetStrong(true);
  bfoStart(exHz[exBand] / 3);
  delay(300);
  static const uint16_t tones[] = {150, 300, 600, 1000, 1500, 2000};
  int16_t dB[6];
  levelAMResponse(bfoGate, tones, 6, dB);
  bfoStop();
  bfoSetStrong(false);
  exHz[exBand] = savedHz;
  exApplyTuning();
  String say;
  for (byte i = 0; i < 6; i++) say += String(tones[i]) + " hertz " + String(dB[i]) + ". ";
  speak(say);
}

// AM range test: where does the AM receiver stop, and do the clock tricks move it? The test transmitter is the BFO on
// GPIO0 at its fundamental (full strength). Normal 12 MHz clock: 10 - 30 MHz. Declared 9.216 MHz (x1.302): real 28 -
// 33 MHz. Declared 4 MHz (x3): real 30 - 60 MHz. The radio restarts afterwards to put everything back.
static int16_t amLevelAt(uint16_t khz, uint32_t beaconHz) {
  if (beaconHz) bfoStart(beaconHz); else bfoStop();
  radio.SetFreqAM(khz);
  delay(250);
  int32_t sum = 0;
  for (byte i = 0; i < 8; i++) {
    int16_t lv, off; uint16_t a, b2, bw, mod; int8_t snr;
    radio.getStatusAM(lv, a, b2, off, bw, mod, snr);
    sum += lv;
    delay(25);
  }
  return sum / 8;
}
static void amRangeTest() {
  while (digitalRead(BWBUTTON) == LOW) delay(10);
  delay(100);
  rotary = 0;
  speechSayNow("A M range test, about a minute. Do not press boot.");
  ssbMode = 0; amTuneOffset = 0;
  bfoSetStrong(true);
  String say;
  struct Step { uint32_t claim; uint32_t realKHz; };
  const Step steps[] = {
    {12000000UL, 26900}, {12000000UL, 27000},
    {9216000UL, 10000}, {9216000UL, 27000}, {9216000UL, 27250}, {9216000UL, 27500}, {9216000UL, 27750}, {9216000UL, 28000},
    {9216000UL, 28250}, {9216000UL, 28500}, {9216000UL, 28750}, {9216000UL, 29000}, {9216000UL, 29250}, {9216000UL, 29500},
    {9216000UL, 29750}, {9216000UL, 30000}};
  amClockShift = false;
  uint32_t clock = 0;
  for (const Step &st : steps) {
    if (st.claim != clock) {
      clock = st.claim;
      tefRestartClock(clock);
      say += clock == 12000000UL ? "Normal. " : clock == 9216000UL ? "Times 1.3. " : "Times 3. ";
    }
    uint16_t told = (uint16_t)((uint64_t)st.realKHz * clock / XTAL_REAL);
    // no limit here: whether the TEF takes more than 27 MHz is what is measured
    int16_t off = amLevelAt(told, 0), on = amLevelAt(told, st.realKHz * 1000UL);
    int d = (on - off) / 10;
    DBG("[AM range] clock %lu: real %lu kHz (told %u): %d -> %d, %+d dB\n", (unsigned long)clock, (unsigned long)st.realKHz, told, off, on, d);
    say += String(st.realKHz / 1000) + (st.realKHz % 1000 ? "." + String(st.realKHz % 1000 / 100) : "") + ": " + String(d) + ". ";
    if (speechAbortCheck && speechAbortCheck()) { say = "Stopped. " + say; break; }
  }
  bfoStop();
  bfoSetStrong(false);
  speechSayNow(say);
  delay(500);
  ESP.restart();                       // back to the true clock and all settings
}

// LW low edge test at the normal clock: the test transmitter (BFO fundamental) on 150 down to 30 kHz.
static void lwRangeTest() {
  while (digitalRead(BWBUTTON) == LOW) delay(10);
  delay(100);
  rotary = 0;
  speechSayNow("Long wave range test. Do not press boot.");
  ssbMode = 0; amTuneOffset = 0;
  bfoSetStrong(true);
  const uint16_t ks[] = {150, 144, 140, 130, 100, 70, 50, 30};
  String say;
  for (uint16_t k : ks) {
    int16_t off = amLevelAt(k, 0), on = amLevelAt(k, k * 1000UL);
    int d = (on - off) / 10;
    DBG("[LW range] %u kHz: %d -> %d, %+d dB\n", k, off, on, d);
    say += String(k) + ": " + String(d) + ". ";
  }
  bfoStop();
  bfoSetStrong(false);
  radio.SetFreqAM(frequency_AM);
  speak(say);
}

void ToggleBand(byte nowBand) {
#ifdef SPEECH_AIR_EXPERIMENT
  if (EX_BANDS_IN_CYCLE && nowBand == BAND_FM && exBand < 2) {   // FM -> Air -> VHF (switched off)
    if (exBand == 0) airSavedFM = frequency;
    exBand++;
    if (exBand == 1) airAM = true;               // air is AM: the level detector
    frequency = exClaimed(exHz[exBand]);         // airApply() restarts the TEF with the shifted clock
    return;
  }
  if (exBand) {                                  // VHF -> on as from FM
    exBand = 0;
    bfoStop();
    frequency = airSavedFM;
  }
#endif
  switch (nowBand) {
#ifdef HAS_AIR_BAND
    case BAND_LW:
      if (bandAM == AM_BAND_LW_MW_SW || bandAM == AM_BAND_LW_MW_AIR || bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_ALL) {
        band = BAND_MW;
      } else if (bandAM == AM_BAND_LW_SW_AIR || bandAM == AM_BAND_LW_SW) {
        band = BAND_SW;
      } else if (bandAM == AM_BAND_LW_MW_AIR || bandAM == AM_BAND_LW_SW_AIR || bandAM == AM_BAND_LW_AIR) {
        band = BAND_AIR;
      } else if (bandAM == AM_BAND_LW || bandAM == AM_BAND_NONE) {
        AMjumptoFM();
      }
      break;
    case BAND_MW:
      if (bandAM == AM_BAND_LW_MW_SW || bandAM == AM_BAND_MW_SW_AIR || bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_ALL) {
        band = BAND_SW;
      } else if (bandAM == AM_BAND_LW_MW_AIR || bandAM == AM_BAND_MW_AIR) {
        band = BAND_AIR;
      } else if (bandAM == AM_BAND_MW || bandAM == AM_BAND_NONE) {
        AMjumptoFM();
      }
      break;
    case BAND_SW:
      if (bandAM == AM_BAND_LW_SW_AIR || bandAM == AM_BAND_MW_SW_AIR || bandAM == AM_BAND_SW_AIR || bandAM == AM_BAND_ALL) {
        band = BAND_AIR;
      } else if (bandAM == AM_BAND_LW_MW_SW || bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_SW || bandAM == AM_BAND_NONE) {
        AMjumptoFM();
      }
      break;
    case BAND_AIR:
      AMjumptoFM();
      break;
#else  // has no air band
    case BAND_LW:
      if (bandAM == AM_BAND_LW_MW || bandAM == AM_BAND_ALL) {
        band = BAND_MW;
      } else if (bandAM == AM_BAND_LW_SW) {
        band = BAND_SW;
      } else if (bandAM == AM_BAND_LW || bandAM == AM_BAND_NONE) {
        AMjumptoFM();
      }
      break;
    case BAND_MW:
      if (bandAM == AM_BAND_MW_SW || bandAM == AM_BAND_ALL) {
        band = BAND_SW;
      } else if (bandAM == AM_BAND_LW_MW) {
        if (bandFM != FM_BAND_NONE) {
          if (bandFM == FM_BAND_FM) band = BAND_FM; else band = BAND_OIRT;
        } else {
          band = BAND_LW;
        }
      } else if (bandAM == AM_BAND_MW || bandAM == AM_BAND_NONE) {
        AMjumptoFM();
      }
      break;
    case BAND_SW:
      if (bandFM != FM_BAND_NONE) {
        if (bandFM == FM_BAND_FM) band = BAND_FM;
        else band = BAND_OIRT;
      } else { // FM be disabled
        if (bandAM == AM_BAND_LW_SW || bandAM == AM_BAND_ALL) {
          band = BAND_LW;
        } else if (bandAM == AM_BAND_MW_SW) {
          band = BAND_MW;
        } else if (bandAM == AM_BAND_SW || bandAM == AM_BAND_NONE) {
          AMjumptoFM();
        }
      }
      break;
#endif
    case BAND_OIRT:
      if (bandFM == FM_BAND_ALL || bandFM == FM_BAND_FM) {
        band = BAND_FM;
      } else if (bandFM == FM_BAND_OIRT) {
        if (bandAM != AM_BAND_NONE) {
          FMjumptoAM();
        } else {
          // do nothing
        }
      }
      break;
    case BAND_FM:
      if (bandAM != AM_BAND_NONE) {
        FMjumptoAM();
      } else {
        if (bandFM == FM_BAND_OIRT || bandFM == FM_BAND_ALL) {
          band = BAND_OIRT;
        } else if (bandFM == FM_BAND_FM) {
          // do nothing
        }
      }
      break;
  }
}

void BANDBUTTONPress() {
  morseStop();
  if (seek) radio.setUnMute();
  seek = false;
  if (scandxmode) {
    ShowFreq(5);
    ShowFreq(0);
  } else {
    if (memorystore) {
      EEPROM.writeByte(memorypos + EE_PRESETS_BAND_START, BAND_FM);
      EEPROM.writeUInt((memorypos * 4) + EE_PRESETS_FREQUENCY_START, EE_PRESETS_FREQUENCY);
      EEPROM.commit();
      presets[memorypos].band = BAND_FM;
      presets[memorypos].frequency = EE_PRESETS_FREQUENCY;
      memorystore = false;
      cueBack();
      ShowTuneMode();
      if (memoryposstatus == MEM_DARK || memoryposstatus == MEM_EXIST) {
        memoryposstatus = MEM_NORMAL;
        ShowMemoryPos();
      }
    } else {
      if (!usesquelch) radio.setUnMute();
      unsigned long counterold = millis();
      unsigned long counter = millis();
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        while (digitalRead(BANDBUTTON) == LOW && counter - counterold <= 1000) counter = millis();

        if (counter - counterold < 1000) {
          if (afscreen || rdsstatscreen) {
            leave = true;
            BuildAdvancedRDS();
            freq_in = 0;
          } else if (advancedRDS) {
            leave = true;
            BuildDisplay();
            freq_in = 0;
            SelectBand();
            screensavertimer = millis();
          } else {
            doBandToggle();
          }
        } else {
          if (band < BAND_GAP) {
            if (advancedRDS && !seek) {
              BuildAFScreen();
              freq_in = 0;
            } else {
              BuildAdvancedRDS();
              freq_in = 0;
            }
          } else {
            WakeToSleep(true);
          }
          while (digitalRead(BANDBUTTON) == LOW && counter - counterold <= 2500) counter = millis();
          if (counter - counterold > 2499) {
            switch (longbandpress) {
              case STANDBY:
                deepSleep();
                break;

              case SCREENOFF:
                screensavertriggered = true;
                MuteScreen(1);
                break;
            }
          }
        }
      }
    }
  }
  while (digitalRead(BANDBUTTON) == LOW) delay(50);
  delay(100);
}

void StoreFrequency() {
  switch (band) {
    case BAND_LW: freqold = frequency_LW; frequency_AM = frequency_LW; break;
    case BAND_MW: freqold = frequency_MW; frequency_AM = frequency_MW; break;
    case BAND_SW: freqold = frequency_SW; frequency_AM = frequency_SW; break;
#ifdef HAS_AIR_BAND
    case BAND_AIR: freqold = frequency_AIR; frequency_AM = frequency_AIR; break;
#endif
  }
#ifdef SPEECH_AIR_EXPERIMENT
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_FM, airMode ? airSavedFM : frequency);
#else
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_FM, frequency);
#endif
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_OIRT, frequency_OIRT);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_AM, frequency_AM);
  EEPROM.writeByte(EE_BYTE_BAND, band);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_LW, frequency_LW);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_MW, frequency_MW);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_SW, frequency_SW);
#ifdef HAS_AIR_BAND
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_AIR, frequency_AIR);
#endif
  EEPROM.commit();
}

void LimitAMFrequency() {//todo air
  switch (band) {
    case BAND_LW:
      frequency_AM = frequency_LW;
      if (frequency_AM > LWHighEdgeSet || frequency_AM < LWLowEdgeSet) {
        frequency_AM = LWLowEdgeSet;
      }
      break;
    case BAND_MW:
      frequency_AM = frequency_MW;
      if (frequency_AM > MWHighEdgeSet || frequency_AM < MWLowEdgeSet) {
        frequency_AM = MWLowEdgeSet;
      }
      break;
    case BAND_SW:
      frequency_AM = frequency_SW;
      if (frequency_AM > SWHighEdgeSet || frequency_AM < SWLowEdgeSet) {
        frequency_AM = SWLowEdgeSet;
      }
      break;
  }
}

void DivdeSWMIBand() {
  if (frequency_AM >= FREQ_SW_160M_START && frequency_AM <= FREQ_SW_160M_END) {
    SWMIBandPos = SW_MI_BAND_160M;
    frequency_MIBand_160M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_120M_START && frequency_AM <= FREQ_SW_120M_END) {
    SWMIBandPos = SW_MI_BAND_120M;
    frequency_MIBand_120M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_90M_START && frequency_AM <= FREQ_SW_90M_END) {
    SWMIBandPos = SW_MI_BAND_90M;
    frequency_MIBand_90M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_75M_START && frequency_AM <= FREQ_SW_75M_END) {
    SWMIBandPos = SW_MI_BAND_75M;
    frequency_MIBand_75M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_60M_START && frequency_AM <= FREQ_SW_60M_END) {
    SWMIBandPos = SW_MI_BAND_60M;
    frequency_MIBand_60M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_49M_START && frequency_AM <= FREQ_SW_49M_END) {
    SWMIBandPos = SW_MI_BAND_49M;
    frequency_MIBand_49M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_41M_START && frequency_AM <= FREQ_SW_41M_END) {
    SWMIBandPos = SW_MI_BAND_41M;
    frequency_MIBand_41M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_31M_START && frequency_AM <= FREQ_SW_31M_END) {
    SWMIBandPos = SW_MI_BAND_31M;
    frequency_MIBand_31M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_25M_START && frequency_AM <= FREQ_SW_25M_END) {
    SWMIBandPos = SW_MI_BAND_25M;
    frequency_MIBand_25M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_22M_START && frequency_AM <= FREQ_SW_22M_END) {
    SWMIBandPos = SW_MI_BAND_22M;
    frequency_MIBand_22M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_19M_START && frequency_AM <= FREQ_SW_19M_END) {
    SWMIBandPos = SW_MI_BAND_19M;
    frequency_MIBand_19M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_16M_START && frequency_AM <= FREQ_SW_16M_END) {
    SWMIBandPos = SW_MI_BAND_16M;
    frequency_MIBand_16M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_15M_START && frequency_AM <= FREQ_SW_15M_END) {
    SWMIBandPos = SW_MI_BAND_15M;
    frequency_MIBand_15M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_13M_START && frequency_AM <= FREQ_SW_13M_END) {
    SWMIBandPos = SW_MI_BAND_13M;
    frequency_MIBand_13M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else if (frequency_AM >= FREQ_SW_11M_START && frequency_AM <= FREQ_SW_11M_END) {
    SWMIBandPos = SW_MI_BAND_11M;
    frequency_MIBand_11M = frequency_AM;
    SWMIBandstring = (String) "" + SWMIBandPos + " m";
  } else {
    if (SWMIBandPos > SW_MI_BAND_GAP) {
      SWMIBandPosold = SWMIBandPos;
      SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
    }
    SWMIBandPos = SW_MI_BAND_GAP;
  }

}

void ToggleSWMIBand(bool frequencyup) {
  switch (SWMIBandPosold) {
    case SW_MI_BAND_GAP:
      if (frequencyup) {
        SWMIBandPos = SW_MI_BAND_160M;
        SWMIBandPosold = SWMIBandPos;
        frequency_AM = FREQ_SW_160M_START;
      } else {
        SWMIBandPos = SW_MI_BAND_11M;
        SWMIBandPosold = SWMIBandPos;
        frequency_AM = FREQ_SW_11M_END;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_11M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_160M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_160M == 0 ? FREQ_SW_160M_START : frequency_MIBand_160M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_13M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_13M == 0 ? FREQ_SW_13M_END : frequency_MIBand_13M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_13M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_11M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_11M == 0 ? FREQ_SW_11M_START : frequency_MIBand_11M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_15M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_15M == 0 ? FREQ_SW_15M_END : frequency_MIBand_15M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_15M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_13M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_13M == 0 ? FREQ_SW_13M_START : frequency_MIBand_13M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_16M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_16M == 0 ? FREQ_SW_16M_END : frequency_MIBand_16M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_16M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_15M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_15M == 0 ? FREQ_SW_15M_START : frequency_MIBand_15M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_19M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_19M == 0 ? FREQ_SW_19M_END : frequency_MIBand_19M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_19M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_16M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_16M == 0 ? FREQ_SW_16M_START : frequency_MIBand_16M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_22M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_22M == 0 ? FREQ_SW_22M_END : frequency_MIBand_22M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_22M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_19M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_19M == 0 ? FREQ_SW_19M_START : frequency_MIBand_19M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_25M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_25M == 0 ? FREQ_SW_25M_END : frequency_MIBand_25M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_25M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_22M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_22M == 0 ? FREQ_SW_22M_START : frequency_MIBand_22M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_31M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_31M == 0 ? FREQ_SW_31M_END : frequency_MIBand_31M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_31M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_25M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_25M == 0 ? FREQ_SW_25M_START : frequency_MIBand_25M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_41M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_41M == 0 ? FREQ_SW_41M_END : frequency_MIBand_41M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_41M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_31M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_31M == 0 ? FREQ_SW_31M_START : frequency_MIBand_31M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_49M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_49M == 0 ? FREQ_SW_49M_END : frequency_MIBand_49M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_49M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_41M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_41M == 0 ? FREQ_SW_41M_START : frequency_MIBand_41M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_60M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_60M == 0 ? FREQ_SW_60M_END : frequency_MIBand_60M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_60M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_49M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_49M == 0 ? FREQ_SW_49M_START : frequency_MIBand_49M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_75M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_75M == 0 ? FREQ_SW_75M_END : frequency_MIBand_75M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_75M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_60M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_60M == 0 ? FREQ_SW_60M_START : frequency_MIBand_60M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_90M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_90M == 0 ? FREQ_SW_90M_END : frequency_MIBand_90M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_90M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_75M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_75M == 0 ? FREQ_SW_75M_START : frequency_MIBand_75M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_120M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_120M == 0 ? FREQ_SW_120M_END : frequency_MIBand_120M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_120M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_90M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_90M == 0 ? FREQ_SW_90M_START : frequency_MIBand_90M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_160M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_160M == 0 ? FREQ_SW_160M_END : frequency_MIBand_160M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
    case SW_MI_BAND_160M:
      if (frequencyup) {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_120M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_120M == 0 ? FREQ_SW_120M_START : frequency_MIBand_120M;
      } else {
        SWMIBandstringold = (String) "" + SWMIBandPosold + " m";
        SWMIBandPos = SW_MI_BAND_11M;
        SWMIBandPosold = SWMIBandPos;
        SWMIBandstring = (String) "" + SWMIBandPos + " m";
        frequency_AM = frequency_MIBand_11M == 0 ? FREQ_SW_49M_END : frequency_MIBand_11M;
      }
      radio.SetFreqAM(frequency_AM);
      frequency_SW = frequency_AM;
      break;
  }
}

void SelectBand() {
  if (afscreen || advancedRDS || rdsstatscreen) {
    BuildDisplay();
    freq_in = 0;
  }

  if (band > BAND_GAP) {
    if (!screenmute) tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
    if (tunemode == TUNE_MI_BAND && band != BAND_SW) tunemode = TUNE_MAN;
    BWreset = true;
    BWset = BWsetAM;
    switch (band) {
      case BAND_LW: freqold = frequency_LW; frequency_AM = frequency_LW; break;
      case BAND_MW: freqold = frequency_MW; frequency_AM = frequency_MW; break;
      case BAND_SW: freqold = frequency_SW; frequency_AM = frequency_SW; break;
#ifdef HAS_AIR_BAND
      case BAND_AIR: freqold = frequency_AIR; frequency_AM = frequency_AIR; break;
#endif
    }
    LimitAMFrequency();
    if (!externaltune && tunemode != TUNE_MEM) CheckBandForbiddenAM();
#ifdef HAS_AIR_BAND
    if (band == BAND_AIR) {
      radio.SetFreqAIR(10700);
    } else {
      radio.SetFreqAM(frequency_AM);
    }
#else
    radio.SetFreqAM(frequency_AM);
#endif
    radio.setAMAttenuation(amgain);
    radio.setAMCoChannel(amcodect, amcodectcount);
    doBW();
    if (!screenmute) {
      if (radio.rds.region == 0) {
        tftPrint(ALEFT, "PI:", 212, 193, GreyoutColor, BackgroundColor, 16);
      } else {
        tftPrint(ALEFT, "PI:", 212, 184, GreyoutColor, BackgroundColor, 16);
        tftPrint(ALEFT, "ID:", 212, 201, GreyoutColor, BackgroundColor, 16);
      }

      tftPrint(ALEFT, "PS:", 3, 193, GreyoutColor, BackgroundColor, 16);
      tftPrint(ALEFT, "RT:", 3, 221, GreyoutColor, BackgroundColor, 16);
      tftPrint(ALEFT, "PTY:", 3, 163, GreyoutColor, BackgroundColor, 16);
      tft.drawBitmap(68, 5, RDSLogo, 35, 22, GreyoutColor);
      tft.fillRoundRect(249, 57, 30, 18, 2, GreyoutColor);
      tftPrint(ACENTER, "iMS", 265, 59, BackgroundColor, GreyoutColor, 16);
      tft.fillRoundRect(287, 57, 30, 18, 2, GreyoutColor);
      tftPrint(ACENTER, "EQ", 301, 59, BackgroundColor, GreyoutColor, 16);
      tftReplace(ALEFT, "MHz", "kHz", 258, 76, ActiveColor, ActiveColorSmooth, BackgroundColor, 28);
      // todo
      // if (band == AM_BAND_AIR) tftPrint(ALEFT, "MHz", 258, 76, ActiveColor, ActiveColorSmooth, 28);
      // else tftPrint(ALEFT, "KHz", 258, 76, ActiveColor, ActiveColorSmooth, 28);
    }
  } else {
    if (tunemode == TUNE_MI_BAND) tunemode = TUNE_MAN;

    if (!leave) {
      radio.power(0);
      delay(50);
      if (band == BAND_FM) radio.SetFreq(frequency);
      if (band == BAND_OIRT) radio.SetFreq(frequency_OIRT);
    }

    BWreset = true;
    BWset = BWsetFM;
    freqold = frequency_AM;
    if (!externaltune && tunemode != TUNE_MEM) CheckBandForbiddenFM();
    doBW();
    if (radio.rds.region == 0) {
      tftPrint(ALEFT, "PI:", 212, 193, ActiveColor, ActiveColorSmooth, 16);
    } else {
      tftPrint(ALEFT, "PI:", 212, 184, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ALEFT, "ID:", 212, 201, ActiveColor, ActiveColorSmooth, 16);
    }
    tftPrint(ALEFT, "PS:", 3, 193, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ALEFT, "RT:", 3, 221, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ALEFT, "PTY:", 3, 163, ActiveColor, ActiveColorSmooth, 16);

    tftReplace(ALEFT, "kHz", "MHz", 258, 76, ActiveColor, ActiveColorSmooth, BackgroundColor, 28);
  }

  if (!leave) radio.clearRDS(fullsearchrds);
  ShowFreq(0);

  if (!screenmute) {
    tft.fillRect(113, 38, 124, 4, BackgroundColor);
    ShowErrors();
    showPTY();
    showRadioText();
    showPI();
    updateiMS();
    updateEQ();
    ShowTuneMode();
    ShowStepSize();

    tftPrint(ALEFT, textUI(102), 70, 32, BackgroundColor, BackgroundColor, 16);
    tftPrint(ALEFT, textUI(103), 70, 32, BackgroundColor, BackgroundColor, 16);
    tftPrint(ALEFT, textUI(104), 70, 32, BackgroundColor, BackgroundColor, 16);
    tftPrint(ALEFT, textUI(105), 70, 32, BackgroundColor, BackgroundColor, 16);
    tftPrint(ALEFT, textUI(106), 70, 32, BackgroundColor, BackgroundColor, 16);

#ifdef HAS_AIR_BAND
    tftPrint(ALEFT, textUI(223), 70, 32, BackgroundColor, BackgroundColor, 16);
#endif

    switch (band) {
      case BAND_LW: tftPrint(ALEFT, textUI(102), 70, 32, (bandforbidden ? GreyoutColor : PrimaryColor), (bandforbidden ? BackgroundColor : PrimaryColorSmooth), 16); break;
      case BAND_MW: tftPrint(ALEFT, textUI(103), 70, 32, (bandforbidden ? GreyoutColor : PrimaryColor), (bandforbidden ? BackgroundColor : PrimaryColorSmooth), 16); break;
      case BAND_SW: tftPrint(ALEFT, textUI(104), 70, 32, (bandforbidden ? GreyoutColor : PrimaryColor), (bandforbidden ? BackgroundColor : PrimaryColorSmooth), 16); break;
      case BAND_FM: tftPrint(ALEFT, textUI(105), 70, 32, (bandforbidden ? GreyoutColor : PrimaryColor), (bandforbidden ? BackgroundColor : PrimaryColorSmooth), 16); break;
      case BAND_OIRT: tftPrint(ALEFT, textUI(106), 70, 32, (bandforbidden ? GreyoutColor : PrimaryColor), (bandforbidden ? BackgroundColor : PrimaryColorSmooth), 16); break;

#ifdef HAS_AIR_BAND
      case BAND_AIR: tftPrint(ALEFT, textUI(223), 70, 32, (bandforbidden ? GreyoutColor : PrimaryColor), (bandforbidden ? BackgroundColor : PrimaryColorSmooth), 16); break;
#endif
    }
  }
  leave = false;
}

void BWButtonPress() {
  morseStop();
  if (seek) radio.setUnMute();
  seek = false;
  if (afscreen || rdsstatscreen) {
    BuildRDSStatScreen();
  } else {
    if (scandxmode) {
      unsigned long counterold = millis();
      unsigned long counter = millis();
      while (digitalRead(BWBUTTON) == LOW && counter - counterold <= 1000) counter = millis();

      if (counter - counterold < 1000) {
        ShowFreq(5);
        ShowFreq(0);
      } else {
        cancelDXScan();
      }
    } else {
      if (!usesquelch) radio.setUnMute();
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        if (!screenmute) tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
        unsigned long counterold = millis();
        unsigned long counter = millis();
        while (digitalRead(BWBUTTON) == LOW && counter - counterold <= 1000) counter = millis();

        if (counter - counterold < 1000) {
#ifdef SPEECH_AIR_EXPERIMENT
          if (airMode && exBand == 1) {      // air band: BW switches the experimental AM detector
            airAM = !airAM;
            speak(airAM ? "A M on" : "A M off");
          } else
#endif
          BWSelectorOpen();
        } else {
#ifdef SPEECH_AIR_EXPERIMENT
          if (airMode) airTuningTest(); else      // air / VHF: long BW press runs the tuning test
#endif
          if (band == BAND_FM || band == BAND_OIRT) {
            doStereoToggle();
          } else {
            BWSelectorOpen();
          }
        }
      }
    }
  }
  while (digitalRead(BWBUTTON) == LOW) delay(50);
  delay(100);
}

void doStereoToggle() {
  if (StereoToggle) {
    if (!screenmute) {
      tft.drawBitmap(32, 5, Stereo, 32, 22, BackgroundColor);
      tft.drawBitmap(38, 5, Mono, 22, 22, SecondaryColor);
    }
    radio.setMono(true);
    StereoToggle = false;
  } else {
    if (!screenmute) {
      tft.drawBitmap(38, 5, Mono, 22, 22, BackgroundColor);
      tft.drawBitmap(32, 5, Stereo, 32, 22, GreyoutColor);
    }
    radio.setMono(false);
    Stereostatusold = false;
    StereoToggle = true;
  }
  EEPROM.writeByte(EE_BYTE_STEREO, StereoToggle);
  EEPROM.commit();
  cueOnOff(StereoToggle);
}

void ModeButtonPress() {
  morseStop();
#ifndef SPEECH_NO_GAMES
  // Held for three seconds in the menu: the games. A shorter press does what it did, on release.
  if (menu && digitalRead(MODEBUTTON) == LOW) {
    unsigned long start = millis();
    while (digitalRead(MODEBUTTON) == LOW && millis() - start < 3000) delay(10);
    if (millis() - start >= 3000) {
#ifdef DYNAMIC_SPI_SPEED
      tft.setSPISpeed(40);
#endif
      GamesMenu(ROTARY_BUTTON, MODEBUTTON, BWBUTTON, BANDBUTTON);
#ifdef DYNAMIC_SPI_SPEED
      if (spispeed != 7) ApplySPISpeed();  // the menu itself runs at 40 MHz in auto mode
#endif
      CancelSetupMenu();
      menuopen = false;
      BuildMenu();
      while (digitalRead(MODEBUTTON) == LOW) delay(50);
      delay(100);
      return;
    }
  }
#endif
  if (menu && IsSetupPage(menupage)) {
    BackSetupMenu();
    while (digitalRead(MODEBUTTON) == LOW) delay(50);
    delay(100);
    return;
  }
  if (BWtune) {  // back out of the bandwidth selector: nothing is saved
    BWSelectorClose(false);
    while (digitalRead(MODEBUTTON) == LOW) delay(50);
    delay(100);
    return;
  }
  if (seek) radio.setUnMute();
  seek = false;
  if (scandxmode) {
    ShowFreq(5);
    ShowFreq(0);
  } else {
    if (!usesquelch) radio.setUnMute();
    if (advancedRDS) {
      BuildDisplay();
      freq_in = 0;
      SelectBand();
      screensavertimer = millis();
    } else if (afscreen) {
      if (afpagenr == 1) afpagenr = 2; else if (afpagenr == 2 && afpage) afpagenr = 3; else afpagenr = 1;
      BuildAFScreen();
      freq_in = 0;
    } else if (rdsstatscreen) {
      BuildAFScreen();
      freq_in = 0;
    } else {
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        if (!screenmute) {
          tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
        }
        memorystore = false;
        unsigned long counterold = millis();
        unsigned long counter = millis();
        while (digitalRead(MODEBUTTON) == LOW && counter - counterold <= 1000) counter = millis();

        if (counter - counterold <= 1000) {
          doTuneMode();
        } else {
          if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
            menuoption = ITEM1;
            menupage = INDEX;
            menuitem = 0;
#ifdef DYNAMIC_SPI_SPEED
            if (spispeed == 7) tft.setSPISpeed(40);
#endif
            PSSprite.unloadFont();
            if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT16);
            BuildMenu();
            freq_in = 0;
            menu = true;
            cueOpen();
          }
        }
      } else {
        if (menuopen && !submenu) {
          ButtonPress();
        } else if (!submenu) {
          cueBack();
          OStatusold = 1000;
          Stereostatusold = false;
          SStatusold = 2000;
          BWOld = 0;
          radio.clearRDS(fullsearchrds);
          RDSstatus = false;
          if (frequency % 10 != 0) {
            if (fmdefaultstepsize == 1) Round100K(frequency); else Round50K(frequency);
            EEPROM.writeUInt(EE_UINT16_FREQUENCY_FM, frequency);
          }
          CheckBandForbiddenFM();
          CheckBandForbiddenAM();
          if (!usesquelch) radio.setUnMute();
          MWLowEdgeSet = mwstepsize == false ? FREQ_MW_LOW_EDGE_MIN_9K : FREQ_MW_LOW_EDGE_MIN_10K;
          MWHighEdgeSet = mwstepsize == false ? FREQ_MW_HIGH_EDGE_MAX_9K : FREQ_MW_HIGH_EDGE_MAX_10K;
          doBandSelectionFM();
          doBandSelectionAM();
          screensavertimer = millis();
          endMenu();
        } else {
          if (submenu) {
            cueBack();
            if (menuopen) {
              if (menupage == CONNECTIVITY && menuoption == ITEM2 && wifi) {
                tryWiFi();
              }
              if (menupage == DISPLAYSETTINGS && menuoption == ITEM5) {
                doTheme();
              }
              menuopen = false;
            }
            submenu = false;
            menuoption = ITEM1;
            menupage = INDEX;
            menuitem = 0;
            PSSprite.unloadFont();
            if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT16);
            BuildMenu();
            freq_in = 0;
          }
        }
      }
    }
  }
  while (digitalRead(MODEBUTTON) == LOW) delay(50);
  delay(100);
}

void ShowStepSize() {
  if (!advancedRDS) {
    tft.fillRect(191, 38, 15, 4, GreyoutColor);
    tft.fillRect(222, 38, 15, 4, GreyoutColor);
    if (band < BAND_GAP) tft.fillRect(113, 38, 15, 4, GreyoutColor); else if (band != BAND_LW && band != BAND_MW) tft.fillRect(129, 38, 15, 4, GreyoutColor);
    if (band < BAND_GAP) tft.fillRect(144, 38, 15, 4, GreyoutColor); else tft.fillRect(159, 38, 15, 4, GreyoutColor);
    if (stepsize == 1) tft.fillRect(222, 38, 15, 4, InsignificantColor);
    if (stepsize == 2) tft.fillRect(191, 38, 15, 4, InsignificantColor);
    if (stepsize == 3) {
      if (band < BAND_GAP) tft.fillRect(144, 38, 15, 4, InsignificantColor); else tft.fillRect(159, 38, 15, 4, InsignificantColor);
    }
    if (stepsize == 4) {
      if (band < BAND_GAP) tft.fillRect(113, 38, 15, 4, InsignificantColor); else tft.fillRect(129, 38, 15, 4, InsignificantColor);
    }
  }
}

void Round30K(unsigned int freq) {
  if (freq % FREQ_OIRT_STEP_30K == 1) {
    frequency_OIRT = (freq + 1);
  } else if (freq % FREQ_OIRT_STEP_30K == 0) {
    frequency_OIRT = (freq - 1);
  }
}

void Round50K(unsigned int freq) {
  if (freq % 10 < 3) {
    frequency = (freq - freq % 10);
  } else if (freq % 10 > 2 && freq % 10 < 8) {
    frequency = (freq - (freq % 10 - 5));
  } else if (freq % 10 > 7) {
    frequency = (freq - (freq % 10) + 10);
  }
}

void Round100K(unsigned int freq) {
  if (freq % 10 < 5) {
    frequency = (freq - freq % 10);
  } else {
    frequency = (freq - (freq % 10) + 10);
  }
}

void Round200K(unsigned int freq) {
  frequency = (freq / 10) * 10;

  if (freq % 10 >= 5) frequency += 10;
  if ((frequency / 100) % 2 == 0) frequency += 10;
  if (frequency > 10800) frequency = 10790;
  if (frequency % 20 == 0 && (frequency / 10) % 2 == 0) frequency -= 10;
}

void Round5K(unsigned int freqAM) {
  if (freqAM % 10 < 3) {
    frequency_AM = (freqAM - freqAM % 10);
  } else if (freqAM % 10 > 2 && freqAM % 10 < 8) {
    frequency_AM = (freqAM - (freqAM % 10 - 5));
  } else if (freqAM % 10 > 7) {
    frequency_AM = (freqAM - (freqAM % 10) + 10);
  }
}

void RoundStep() {//todo air
  if (band == BAND_FM) {
    unsigned int freq = frequency;
    switch (fmdefaultstepsize) {
      case 0: Round50K(freq); break;
      case 1: Round100K(freq); break;
      case 2: Round200K(freq); break;
    }
    radio.SetFreq(frequency);
  } else if (band == BAND_OIRT) {
    Round30K(frequency_OIRT);
    radio.SetFreq(frequency_OIRT);
  } else {
    if (band == BAND_LW) {
      unsigned int freq = frequency_AM / (mwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_AM = freq * (mwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_LW = frequency_AM;
      radio.SetFreqAM(frequency_AM);
    } else if (band == BAND_MW) {
      unsigned int freq = frequency_AM / (mwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_AM = freq * (mwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_MW = frequency_AM;
      radio.SetFreqAM(frequency_AM);
    } else if (band == BAND_SW) {
      Round5K(frequency_AM);
      frequency_SW = frequency_AM;
      radio.SetFreqAM(frequency_AM);
    }
  }

  StoreFrequency();

  while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
}

void ButtonPress() {
  morseStop();
  if (seek) radio.setUnMute();
  seek = false;
  if (scandxmode) {
    ShowFreq(5);
    ShowFreq(0);
  } else {
    if (!usesquelch) radio.setUnMute();
    if (advancedRDS && !BWtune) {  // the bandwidth selector may be open on top of it
      BuildDisplay();
      freq_in = 0;
      SelectBand();
    }
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
      if (tunemode == TUNE_MEM) {
        if (!memorystore) {
          memorystore = true;
          cueOpen();
          if (!IsStationEmpty()) memoryposstatus = MEM_EXIST;
          else memoryposstatus = MEM_NORMAL;
          ShowMemoryPos();

          ShowTuneMode();
        } else {
          memorystore = false;
          StoreMemoryPos(memorypos);
          cueConfirm();

          ShowTuneMode();
          if (memoryposstatus == MEM_DARK || memoryposstatus == MEM_EXIST) {
            memoryposstatus = MEM_NORMAL;
            ShowMemoryPos();
          }
        }
      } else {
        if (!screenmute) tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
        unsigned long counterold = millis();
        unsigned long counter = millis();
        while (digitalRead(ROTARY_BUTTON) == LOW && counter - counterold <= 1000) counter = millis();

        if (counter - counterold < 1000) {
          if (tunemode == TUNE_MAN) {
            stepsize++;
            if (band == BAND_SW || band < BAND_GAP) {
              if (stepsize > 4) stepsize = 0;
            } else {
              if (stepsize > 3) stepsize = 0;
            }

            if (!screenmute) ShowStepSize();
            cuePosition(stepsize, (band == BAND_SW || band < BAND_GAP) ? 5 : 4);

            EEPROM.writeByte(EE_BYTE_STEPSIZE, stepsize);
            EEPROM.commit();
            if (stepsize == 0) {
              RoundStep();
              ShowFreq(0);
            }
          }
        } else {
          if (band < BAND_GAP) {
            switch (addRowToCSV()) {
              case 0: ShowFreq(2); break;
              case 1: ShowFreq(3); break;
              case 2: ShowFreq(4); break;
            }
            delay(200);
            if (audiofeedback) EdgeBeeper();
            while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
            ShowFreq(0);
          } else {
            if (band == BAND_SW && tunemode != TUNE_MEM) {
              nowToggleSWMIBand = !nowToggleSWMIBand;
              cueOnOff(nowToggleSWMIBand);
              tunemode = TUNE_MAN;
              EEPROM.writeByte(EE_BYTE_BANDAUTOSW, nowToggleSWMIBand);
              EEPROM.commit();
              if (!screenmute) {
                tftPrint(ACENTER, "AUTO", 22, 60, BackgroundColor, BackgroundColor, 16);
                tftPrint(ACENTER, "BAND", 22, 60, BackgroundColor, BackgroundColor, 16);
              }
              doTuneMode();
              ShowTuneMode();
            }
          }
        }
      }
      screensavertimer = millis();
    } else {
      if (menu) DoMenu();
      if (BWtune) {
        if (band < BAND_GAP && (BWsettemp == 18 || BWsettemp == 19)) {
          BWSelectorToggle(BWsettemp == 18);
          drawBWButton(BWsettemp, true);
        } else if (band > BAND_GAP && BWsettemp == 8) {     // AM wide audio on / off
          amWide = !amWide;
          applyAMAudio();
          EEPROM.writeByte(EE_AM_WIDE, amWide ? 0xA5 : 0);
          EEPROM.commit();
          cueOnOff(amWide);
          drawBWButton(BWsettemp, true);
        } else {
          BWSelectorClose(true);  // the filter under the cursor, or OK, confirms
        }
      }
    }
  }
  while (digitalRead(ROTARY_BUTTON) == LOW) delay(50);
}

void KeyUp() {
  morseStop();
  rotary = 0;
  if ((afscreen || rdsstatscreen) && speechEnabled() && !menu) {   // speech build: the knob reads the list here
    speechListStep(1);
    return;
  }
  if (ssbMode && band > BAND_GAP && tunemode == TUNE_MAN && !scandxmode && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
    ssbFine(1);
    return;
  }
#ifdef SPEECH_AIR_EXPERIMENT
  if (airMode && !scandxmode && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
    airTune(1);
    return;
  }
#endif
  if (scandxmode) {
    ShowFreq(5);
    ShowFreq(0);
  } else {
    if (!afscreen && !rdsstatscreen) {
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        switch (tunemode) {
          case TUNE_MAN:
            TuneUp();
            break;

          case TUNE_AUTO:
            direction = true;
            seek = true;
            seekinit = true;
            Seek(direction);
            break;

          case TUNE_MEM:
            {
              byte oldmemorypos = memorypos;
              memorypos++;
              if (memorypos > EE_PRESETS_CNT - 1) memorypos = 0;
              if (!memorystore) {
                while (IsStationEmpty()) {
                  memorypos++;
                  if (memorypos > EE_PRESETS_CNT - 1) {
                    memorypos = 0;
                    break;
                  }
                }
                memoryposprevious = oldmemorypos;
              }
            }
            if (!memorystore) {
              DoMemoryPosTune();
            } else {
              if (!IsStationEmpty()) memoryposstatus = MEM_EXIST; else memoryposstatus = MEM_DARK;
            }
            ShowMemoryPos();
            cuePosition(memorypos, EE_PRESETS_CNT);
            EEPROM.writeByte(EE_BYTE_MEMORYPOS, memorypos);
            EEPROM.commit();
            break;

          case TUNE_MI_BAND:
            if (showSWMIBand) {
              if (displayflip) {
                ToggleSWMIBand(true);
              } else {
                ToggleSWMIBand(REVERSE);
              }
            }
            break;
        }
        if (XDRGTKUSB || XDRGTKTCP) {
          if (band == BAND_FM) DataPrint("M0\nT" + String(frequency * 10) + "\n"); else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10) + "\n"); else DataPrint("M1\nT" + String(frequency_AM) + "\n");
        }
        if (!memorystore) {
          if (!memtune) radio.clearRDS(fullsearchrds);
          memtune = false;
          ShowFreq(0);
          store = true;
        }
      } else {
        MenuUpDown(true);
      }
    }
  }
}

void KeyDown() {
  morseStop();
  rotary = 0;
  if ((afscreen || rdsstatscreen) && speechEnabled() && !menu) {   // speech build: the knob reads the list here
    speechListStep(-1);
    return;
  }
  if (ssbMode && band > BAND_GAP && tunemode == TUNE_MAN && !scandxmode && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
    ssbFine(-1);
    return;
  }
#ifdef SPEECH_AIR_EXPERIMENT
  if (airMode && !scandxmode && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
    airTune(-1);
    return;
  }
#endif
  if (scandxmode) {
    ShowFreq(5);
    ShowFreq(0);
  } else {
    if (!afscreen && !rdsstatscreen) {
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        switch (tunemode) {
          case TUNE_MAN:
            TuneDown();
            break;

          case TUNE_AUTO:
            direction = false;
            seek = true;
            seekinit = true;
            Seek(direction);
            break;

          case TUNE_MEM:
            {
              byte oldmemorypos = memorypos;
              memorypos--;
              if (memorypos > EE_PRESETS_CNT - 1) memorypos = EE_PRESETS_CNT - 1;
              if (!memorystore) {
                while (IsStationEmpty()) {
                  memorypos--;
                  if (memorypos > EE_PRESETS_CNT - 1) {
                    memorypos = EE_PRESETS_CNT - 1;
                    break;
                  }
                }
                memoryposprevious = oldmemorypos;
              }
            }
            if (!memorystore) {
              DoMemoryPosTune();
            } else {
              if (!IsStationEmpty()) memoryposstatus = MEM_EXIST; else memoryposstatus = MEM_DARK;
            }
            ShowMemoryPos();
            cuePosition(memorypos, EE_PRESETS_CNT);
            EEPROM.writeByte(EE_BYTE_MEMORYPOS, memorypos);
            EEPROM.commit();
            break;
          case TUNE_MI_BAND:
            if (showSWMIBand) {
              if (displayflip) {
                ToggleSWMIBand(REVERSE);
              } else {
                ToggleSWMIBand(true);
              }
            }
            break;
        }
        if (XDRGTKUSB || XDRGTKTCP) {
          if (band == BAND_FM) DataPrint("M0\nT" + String(frequency * 10) + "\n"); else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10) + "\n"); else DataPrint("M1\nT" + String(frequency_AM) + "\n");
        }
        if (!memorystore) {
          if (!memtune) radio.clearRDS(fullsearchrds);
          memtune = false;
          ShowFreq(0);
          store = true;
        }
      } else {
        MenuUpDown(false);
      }
    }
  }
}

bool IsStationEmpty() {
  if (presets[memorypos].band == BAND_FM && presets[memorypos].frequency == EE_PRESETS_FREQUENCY) {
    return true;
  }
  return false;
}

bool IsFrequencyUsed(unsigned int freq) {
  bool result = false;
  for (byte x = scanstart; x <= scanstop; x++) {
    if ((presets[x].band == BAND_FM || presets[x].band == BAND_OIRT) && presets[x].frequency == freq) {
      result = true;
      break;
    }
  }
  return result;
}

void ShowMemoryPos() {
  if (tunemode == TUNE_MEM) {
    int memposcolor = 0;
    int memposcolorsmooth = 0;

    if (!memorystore) {
      if (IsStationEmpty()) memoryposstatus = MEM_DARK; else memoryposstatus = MEM_NORMAL;
    }

    switch (memoryposstatus) {
      case MEM_DARK:
        memposcolor = InsignificantColor;
        memposcolorsmooth = InsignificantColorSmooth;
        break;

      case MEM_NORMAL:
        memposcolor = PrimaryColor;
        memposcolorsmooth = PrimaryColorSmooth;
        break;

      case MEM_EXIST:
        memposcolor = SignificantColor;
        memposcolorsmooth = SignificantColorSmooth;
        break;
    }
    if (advancedRDS) {
      tftReplace(ALEFT, String(memoryposold + 1), String(memorypos + 1), 215, 36, SecondaryColor, SecondaryColorSmooth, BackgroundColor, 16);
    } else {
      tftReplace(ALEFT, String(memoryposold + 1), String(memorypos + 1), 50, 32, memposcolor, memposcolorsmooth, BackgroundColor, 16);
    }
    memoryposold = memorypos;
  } else {
    if (advancedRDS) {
      tftPrint(ALEFT, String(memorypos + 1), 215, 36, BackgroundColor, BackgroundColor, 16);
    } else {
      tftPrint(ALEFT, String(memorypos + 1), 50, 32, BackgroundColor, BackgroundColor, 16);
    }
  }
}

void DoMemoryPosTune() {
#ifdef DYNAMIC_SPI_SPEED
  if (spispeed == 7) tft.setSPISpeed(50);
#endif
  radio.clearRDS(fullsearchrds);

  // Process empty stations
  if (IsStationEmpty()) {
    memoryposstatus = MEM_DARK;
    return;
  } else {
    memoryposstatus = MEM_NORMAL;
  }

  if (band != presets[memorypos].band) {
    band = presets[memorypos].band;
    SelectBand();
  } else {
    band = presets[memorypos].band;
  }

  switch (band) {
    case BAND_FM:
      frequency = presets[memorypos].frequency;
      radio.SetFreq(frequency);
      break;
    case BAND_OIRT:
      frequency_OIRT = presets[memorypos].frequency;
      radio.SetFreq(frequency_OIRT);
      break;
    case BAND_LW:
      frequency_LW = presets[memorypos].frequency;
      radio.SetFreqAM(frequency_LW);
      break;
    case BAND_MW:
      frequency_MW = presets[memorypos].frequency;
      radio.SetFreqAM(frequency_MW);
      break;
    case BAND_SW:
      frequency_SW = presets[memorypos].frequency;
      radio.SetFreqAM(frequency_SW);
      break;
#ifdef HAS_AIR_BAND
    case BAND_AIR:
      frequency_AIR = presets[memorypos].frequency;
      // radio.SetFreq(frequency_AIR); // todo
      radio.SetFreqAM(10700); // todo
      break;
#endif
  }

  if (band == BAND_FM || band == BAND_OIRT) {
    StereoToggle = presets[memorypos].ms;
    if (!StereoToggle) {
      Stereostatusold = false;
      tft.drawBitmap(32, 5, Stereo, 32, 22, BackgroundColor);
      tft.drawBitmap(38, 5, Mono, 22, 22, SecondaryColor);
    } else {
      Stereostatusold = false;
      tft.drawBitmap(38, 5, Mono, 22, 22, BackgroundColor);
      tft.drawBitmap(32, 5, Stereo, 32, 22, GreyoutColor);
    }
  }

  if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
  if (RDSSPYTCP) RemoteClient.print("G:\r\nRESET-------\r\n\r\n");
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10) + "\n");

  String stationText = "";
  if (presets[memorypos].RDSPS[0] != '\0') {
    for (byte i = 0; i < 9; i++) stationText += presets[memorypos].RDSPS[i];
  }

  if (presets[memorypos].RDSPI[0] != '\0') {
    for (byte i = 0; i < 4; i++) {
      radio.rds.picode[i] = presets[memorypos].RDSPI[i];
    }
    radio.rds.picode[4] = ' ';
    radio.rds.picode[5] = ' ';
    radio.rds.picode[6] = '\0';
    radio.rds.correctPI = (uint16_t)strtol(radio.rds.picode, NULL, 16);
  } else {
    for (byte i = 0; i < 6; i++) {
      radio.rds.picode[i] = '\0';
    }
  }

  radio.rds.stationName = stationText;

  BWset = presets[memorypos].bw;
  doBW();
  memtune = true;
  memreset = true;
  rdsflagreset = false;
  findMemoryAF = true;
  ShowFreq(0);
}

void ShowFreq(int mode) {
  if (!setupmode) {
    if (band != BAND_FM && band != BAND_OIRT) {
      if (freqold < 2000 && frequency_AM >= 2000 && stepsize == 0) if (frequency_AM != 27000 && freqold != 144) radio.SetFreqAM(2000);
      if (freqold >= 2000 && frequency_AM < 2000 && stepsize == 0) if (frequency_AM != 144 && freqold != 27000) radio.SetFreqAM(1998);
    }
  }

  if (band > BAND_GAP) {
    switch (band) {
      case BAND_LW: frequency_AM = frequency_LW; break;
      case BAND_MW: frequency_AM = frequency_MW; break;
      case BAND_SW: frequency_AM = frequency_SW; break;
#ifdef HAS_AIR_BAND
      case BAND_AIR: frequency_AM = frequency_AIR; break; // todo air
#endif
    }

    if (!screenmute) {
      FrequencySprite.fillSprite(BackgroundColor);

      switch (freqfont) {
        case 1: FrequencySprite.loadFont(FREQFONT1); break;
        case 2: FrequencySprite.loadFont(FREQFONT2); break;
        case 3: FrequencySprite.loadFont(FREQFONT3); break;
        case 4: FrequencySprite.loadFont(FREQFONT4); break;
        default: FrequencySprite.loadFont(FREQFONT0); break;
      }

      FrequencySprite.setTextDatum(TR_DATUM);
      FrequencySprite.setTextColor(FreqColor, FreqColorSmooth, false);
      if (band == BAND_AIR) {
        FrequencySprite.drawString(String(frequency_AM / 1000) + "." + String(frequency_AM % 1000) + " ", 218, -6);
      } else {
        FrequencySprite.drawString(String(frequency_AM) + " ", 218, -6);
      }
      FrequencySprite.unloadFont();
      FrequencySprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
      FrequencySprite.setTextDatum(TL_DATUM);
      FrequencySprite.loadFont(FONT16);

      if (band == BAND_SW && showSWMIBand) {
        DivdeSWMIBand();
        updateSWMIBand();
      }

      FrequencySprite.unloadFont();
      FrequencySprite.pushSprite(46, 46);
    }

    freqold = frequency_AM;
  } else {
    unsigned int freq = 0;
    if (band == BAND_FM) freq = frequency + ConverterSet * 100;
    if (band == BAND_OIRT) freq = frequency_OIRT;

    if (!screenmute) {
      if (advancedRDS) {
        for (int i = 0; i < 33; i++) tft.fillCircle((6 * i) + 10, 133, 2, GreyoutColor);
        tftReplace(ARIGHT, String(freqold / 100) + "." + (freqold % 100 < 10 ? "0" : "") + String(freqold % 100), String(freq / 100) + "." + (freq % 100 < 10 ? "0" : "") + String(freq % 100), 273, 35, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
        freqold = freq;
      } else if (afscreen) {
        tftReplace(ARIGHT, String(freqold / 100) + "." + (freqold % 100 < 10 ? "0" : "") + String(freqold % 100) + " MHz", String(freq / 100) + "." + (freq % 100 < 10 ? "0" : "") + String(freq % 100), 290, 201, BWAutoColor, BWAutoColorSmooth, BackgroundColor, 16);
        freqold = freq;
      } else {
        switch (freqfont) {
          case 1: FrequencySprite.loadFont(FREQFONT1); break;
          case 2: FrequencySprite.loadFont(FREQFONT2); break;
          case 3: FrequencySprite.loadFont(FREQFONT3); break;
          case 4: FrequencySprite.loadFont(FREQFONT4); break;
          default: FrequencySprite.loadFont(FREQFONT0); break;
        }

        FrequencySprite.fillSprite(BackgroundColor);

        if (mode == 0) {
          FrequencySprite.setTextDatum(TR_DATUM);
          FrequencySprite.setTextColor(FreqColor, FreqColorSmooth, false);
        } else {
          FrequencySprite.unloadFont();
          FrequencySprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
          FrequencySprite.setTextDatum(TC_DATUM);
          if (language == LANGUAGE_CHS) FrequencySprite.loadFont(FONT16_CHS); else FrequencySprite.loadFont(FONT16);
        }

        switch (mode) {
          case 0:
            FrequencySprite.drawString(String(freq / 100) + "." + (freq % 100 < 10 ? "0" : "") + String(freq % 100) + " ", 218, -6);
            freqold = freq;
            break;

          case 1: Infoboxprint(textUI(34)); break;
          case 2: Infoboxprint(textUI(290)); break;
          case 3: Infoboxprint(textUI(291)); break;
          case 4: Infoboxprint(textUI(295)); break;
          case 5: Infoboxprint(textUI(284)); break;
        }

        FrequencySprite.pushSprite(46, 46);
        FrequencySprite.unloadFont();
        if (mode == 5) delay(1000);
      }
    }
  }

  if (spispeed == 7) setAutoSpeedSPI();
  rdsreset = true;
  licold = 254;
  ECCold = 253;
  afmethodBold = false;
  aid_counterold = 0;
  dropout = false;

  if (wifi && remoteip != IPAddress(0, 0, 0, 0)) {
    Udp.beginPacket(remoteip, 9030);
    if (band == BAND_FM) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";freq=" + String(frequency) + "0000");
    } else if (band == BAND_OIRT) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";freq=" + String(frequency_OIRT) + "0000");
    } else {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";freq=" + String(frequency_AM) + "000");
    }
    Udp.endPacket();
  }
  tuningtimer = millis();

  if (!rdsflagreset && !screenmute && !afscreen && !rdsstatscreen) {
    ShowRDSLogo(false);
    if (!advancedRDS) {
      FullLineSprite.fillSprite(BackgroundColor);
      FullLineSprite.drawLine(283, 0, 283, 19, FrameColor);
      FullLineSprite.pushSprite(36, 220);
      tft.fillCircle(314, 223, 2, GreyoutColor);
      tft.fillCircle(314, 234, 2, GreyoutColor);
    } else {
      RDSSprite.fillSprite(BackgroundColor);
      RDSSprite.pushSprite(36, 220);
      tft.fillCircle(203, 223, 2, GreyoutColor);
      tft.fillCircle(203, 234, 2, GreyoutColor);
    }
    rdsflagreset = true;
  }
}

void ShowSignalLevel() {
  SAvg = (((SAvg * 9) + 5) / 10) + SStatus;
  SAvg2 = (((SAvg2 * 9) + 5) / 10) + CN;
  SAvg4 = (((SAvg4 * 9) + 5) / 10) + WAM;
  SAvg5 = (((SAvg5 * 9) + 5) / 10) + USN;

  float sval = 0;
  int16_t smeter = 0;

  if (SStatus > 0) {
    if (SStatus < 1000) {
      sval = 51 * ((pow(10, (((float)SStatus) / 1000))) - 1);
      smeter = int16_t(sval);
    } else {
      smeter = 511;
    }
  }

  SStatus = SAvg / 10;
  CN = SAvg2 / 10;
  MP = SAvg4 / 10;
  US = SAvg5 / 10;

  if (!screenmute) {
    if (millis() >= SNRupdatetimer + TIMER_SNR_TIMER) {
      SNRupdatetimer = millis();
      if (!advancedRDS) {
        if (CN > (CNold + 1) || CN < (CNold - 1)) {
          if (CNold == 0) tftPrint(ARIGHT, "--", 234, 165, BackgroundColor, BackgroundColor, 16); else tftPrint(ARIGHT, String(CNold), 234, 165, BackgroundColor, BackgroundColor, 16);
          if (tuned) {
            if (CN == 0) tftPrint(ARIGHT, "--", 234, 165, PrimaryColor, PrimaryColorSmooth, 16); else tftPrint(ARIGHT, String(CN), 234, 165, PrimaryColor, PrimaryColorSmooth, 16);
            CNold = CN;
          } else {
            tftPrint(ARIGHT, "--", 234, 165, PrimaryColor, PrimaryColorSmooth, 16);
            CNold = 0;
          }
        }
        byte MPprint;
        MPprint = constrain(map(MP, 0, 1000, 0, 99), 0, 99);

        if (MPprint != MPold) {
          tftReplace(ARIGHT, String(MPold), (band < BAND_GAP ? String(MPprint) : "--"), 299, 165, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
          MPold = MPprint;
        }

        byte USprint;
        USprint = constrain(map(US, 0, 1000, 0, 99), 0, 99);

        if (USprint != USold) {
          tftReplace(ARIGHT, String(USold), (band < BAND_GAP ? String(USprint) : "--"), 299, 147, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
          USold = USprint;
        }
      }
    }

    if (!menu) analogWrite(SMETERPIN, smeter);

    int SStatusprint = 0;
    if (unit == 0) SStatusprint = SStatus;
    if (unit == 1) SStatusprint = ((SStatus * 100) + 10875) / 100;
    if (unit == 2) SStatusprint = round((float(SStatus) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0);

    static int DisplayedSignalSegments = 0;

    if (SStatusprint > (SStatusold + 3) || SStatusprint < (SStatusold - 3)) {
      if (advancedRDS) {
        tftReplace(ARIGHT, String(SStatusold / 10) + "." + String(abs(SStatusold % 10)),
                   String(SStatusprint / 10) + "." + String(abs(SStatusprint % 10)),
                   273, 51, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
      } else {
        if (SStatusold / 10 != SStatusprint / 10) {
          tftReplace(ARIGHT, String(SStatusold / 10), String(SStatusprint / 10),
                     280, 104, FreqColor, FreqColorSmooth, BackgroundColor, 48);
        }
        tftReplace(ALEFT, "." + String(abs(SStatusold % 10)),
                   "." + String(abs(SStatusprint % 10)),
                   285, 102, FreqColor, FreqColorSmooth, BackgroundColor, 28);

        // Calculate segments for signal meter
        if (band < BAND_GAP) {
          DisplayedSignalSegments = constrain(map(SStatus / 10, 0, 70, 0, 100), 0, 87);
        } else {
          DisplayedSignalSegments = constrain((SStatus + 200) / 10, 0, 87);
        }

        // Convert colors from RGB565 to HSV
        HSV hsv1 = RGB565toHSV(BarInsignificantColor);
        HSV hsv2 = RGB565toHSV(BarSignificantColor);

        int gradientStart = (87 * 25) / 100;  // Adjusted for 87 segments
        int gradientEnd = (87 * 60) / 100;    // Adjusted for 87 segments

        // Draw solid color for first 25%
        for (int i = 0; i < min(DisplayedSignalSegments, gradientStart); i++) {
          tft.fillRect(16 + 2 * i, 105, 2, 6, BarInsignificantColor);
        }

        // Apply gradient from 25% to 60%
        if (DisplayedSignalSegments > gradientStart) {
          for (int i = gradientStart; i < min(DisplayedSignalSegments, gradientEnd); i++) {
            // Interpolate HSV values
            float h = map(i, gradientStart, gradientEnd, hsv1.h, hsv2.h);
            float s = map(i, gradientStart, gradientEnd, hsv1.s * 100, hsv2.s * 100) / 100.0;
            float v = map(i, gradientStart, gradientEnd, hsv1.v * 100, hsv2.v * 100) / 100.0;

            // Convert interpolated HSV back to RGB565
            uint16_t gradientColor = HSVtoRGB565(h, s, v);

            tft.fillRect(16 + 2 * i, 105, 2, 6, gradientColor);
          }
        }

        // Draw solid end color for segments beyond 60%
        if (DisplayedSignalSegments > gradientEnd) {
          for (int i = gradientEnd; i < DisplayedSignalSegments; i++) {
            tft.fillRect(16 + 2 * i, 105, 2, 6, BarSignificantColor);
          }
        }

        // Grey out unused segments
        int greyStart = 16 + 2 * DisplayedSignalSegments;
        int greyWidth = 2 * (87 - DisplayedSignalSegments);  // Adjusted for 87 total segments
        tft.fillRect(greyStart, 105, greyWidth, 6, GreyoutColor);
      }

      SStatusold = SStatusprint;
    }
  }

  if (!seek) {
    if (tuned && CN > 15 && SStatus > 300) {
      if (!setextendbw) {
        setextendbw = true;
        radio.extendBW(true);
      }
    } else {
      if (setextendbw) {
        setextendbw = false;
        radio.extendBW(false);
      }
    }
  }

  if (wifi && remoteip != IPAddress(0, 0, 0, 0) && millis() >= udptimer + 2000) {
    udptimer = millis();
    Udp.beginPacket(remoteip, 9030);
    Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";RcvLevel=" + String(SStatus / 10));
    Udp.endPacket();
  }
}

void ShowRDSLogo(bool RDSstatus) {
  if (!screenmute) {
    if (RDSstatus != RDSstatusold) {
      if (RDSstatus) {
        tft.drawBitmap(68, 5, RDSLogo, 35, 22, RDSColor);
      } else {
        tft.drawBitmap(68, 5, RDSLogo, 35, 22, GreyoutColor);
      }
    }
    RDSstatusold = RDSstatus;
  }
}

void ShowStereoStatus() {
  if (StereoToggle) {
    if (band < BAND_GAP) Stereostatus = radio.getStereoStatus(); else Stereostatus = false;
    if (Stereostatus != Stereostatusold) {
      if (Stereostatus && !screenmute) {
        tft.drawBitmap(32, 5, Stereo, 32, 22, StereoColor);
      } else {
        if (!screenmute) {
          tft.drawBitmap(32, 5, Stereo, 32, 22, GreyoutColor);
        }
      }
      Stereostatusold = Stereostatus;
    }
  }
}

void ShowOffset() {
  if (OStatus != OStatusold) {
    if (millis() >= offsetupdatetimer + TIMER_OFFSET_TIMER) {
      offsetupdatetimer = millis();
    } else {
      return;
    }

    int baseX = 13; // Left boundary
    int baseY = 2; // Top boundary
    int width = 4; // Max width
    int height = 26; // Max height

    int centerX = baseX + width / 2;    // Center dot X
    int centerY = baseY + height / 2;   // Center dot Y

    // **Move arrows 3px further from the dot**
    int arrowGap = 3; // Space between dot and arrows
    int arrowWidth = 9; // Arrow stretch size
    int leftArrowBaseX = centerX - arrowWidth - arrowGap;  // Shift left arrow further left
    int rightArrowBaseX = centerX + arrowWidth + arrowGap; // Shift right arrow further right

    int arrowBaseYTop = baseY + 1; // Adjusted top Y position
    int arrowBaseYBottom = baseY + height - 1;

    if (band < BAND_GAP) {
      if (OStatus < -250) {
        // Left arrow active (▶)
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        // Center dot
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        // Right arrow dimmed (◀)
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else if (USN < 250 && WAM < 250 && OStatus > -250 && OStatus < 250 && !SQ) {
        // Both arrows dimmed
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        // Center dot active
        tft.fillCircle(centerX, centerY, 3, InsignificantColor);
        tuned = true;
      } else if (OStatus > 250) {
        // Right arrow active (◀)
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        // Center dot dimmed
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        // Left arrow dimmed (▶)
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else {
        // Everything dimmed
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        tuned = false;
      }
    } else {
      if (OStatus < -2) {
        // Left arrow active (▶)
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        // Right arrow dimmed (◀)
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else if (OStatus >= -2 && OStatus <= 2 && !SQ) {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, InsignificantColor);
        tuned = true;
      } else if (OStatus > 2) {
        // Right arrow active (◀)
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        // Left arrow dimmed (▶)
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        tuned = false;
      }
    }
    OStatusold = OStatus;
  }
}

void ShowBW() {
  if (!BWtune && !freqkeypadtune && !freqBandPicker && millis() >= bwupdatetimer + TIMER_BW_TIMER) {
    bwupdatetimer = millis();
  } else {
    if (!BWtune && !freqkeypadtune && !freqBandPicker) return;
  }

  if (BW != BWOld || BWreset) {
    if (BWset == 0) tftReplace(ARIGHT, String (BWOld, DEC), String (BW, DEC), 203, 4, BWAutoColor, BWAutoColorSmooth, BackgroundColor, 28); else tftReplace(ARIGHT, String (BWOld, DEC), String (BW, DEC), 203, 4, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 28);
    BWOld = BW;
    BWreset = false;
    if (wifi && remoteip != IPAddress(0, 0, 0, 0)) {
      Udp.beginPacket(remoteip, 9030);
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";bandwidth=" + String(BW * 1000));
      Udp.endPacket();
    }
  }
}

void ShowModLevel() {
  if (showmodulation) {
    int segments;
    MStatus = (MStatus > 120) ? 120 : MStatus;

    if (seek || SQ) {
      MStatus = 0;
      MStatusold = 1;
    }

    segments = constrain(map(MStatus, 0, 120, 0, 86), 0, 86);

    if (segments < DisplayedSegments && (millis() - ModulationpreviousMillis >= 20)) {
      DisplayedSegments = max(DisplayedSegments - 3, segments);
      ModulationpreviousMillis = millis();
    } else if (segments > DisplayedSegments) {
      DisplayedSegments = segments;
    }

    DisplayedSegments = constrain(DisplayedSegments, 0, 86);

    if (DisplayedSegments > peakholdold) {
      peakholdold = DisplayedSegments;
      peakholdmillis = millis();
    }

    if (millis() - peakholdmillis >= 1000) {
      if (millis() - ModulationpeakPreviousMillis >= 20) {
        peakholdold = max(peakholdold - 3, DisplayedSegments);
        ModulationpeakPreviousMillis = millis();
      }
    }

    peakholdold = constrain(peakholdold, 0, 86);

    // Skip redraw when nothing changed
    static int prevDisplayedSegments = -1;
    static int prevPeakhold = -1;
    if (!modLevelForceRedraw && DisplayedSegments == prevDisplayedSegments && peakholdold == prevPeakhold) {
      return;
    }
    modLevelForceRedraw = false;

    // Pre-computed gradient color lookup table (cached, recomputed only on theme change)
    static uint16_t modGradient[87];
    static uint16_t cachedInsigColor = 0;
    static uint16_t cachedSigColor = 0;
    static bool gradientReady = false;

    if (!gradientReady || cachedInsigColor != ModBarInsignificantColor || cachedSigColor != ModBarSignificantColor) {
      HSV hsv1 = RGB565toHSV(ModBarInsignificantColor);
      HSV hsv2 = RGB565toHSV(ModBarSignificantColor);
      int gStart = (86 * 25) / 100;
      int gEnd = (86 * 60) / 100;
      for (int i = 0; i < 87; i++) {
        if (i < gStart) {
          modGradient[i] = ModBarInsignificantColor;
        } else if (i < gEnd) {
          float h = map(i, gStart, gEnd, hsv1.h, hsv2.h);
          float s = map(i, gStart, gEnd, hsv1.s * 100, hsv2.s * 100) / 100.0;
          float v = map(i, gStart, gEnd, hsv1.v * 100, hsv2.v * 100) / 100.0;
          modGradient[i] = HSVtoRGB565(h, s, v);
        } else {
          modGradient[i] = ModBarSignificantColor;
        }
      }
      cachedInsigColor = ModBarInsignificantColor;
      cachedSigColor = ModBarSignificantColor;
      gradientReady = true;
    }

    // Draw bar segments using cached gradient colors
    for (int i = 0; i < DisplayedSegments; i++) {
      tft.fillRect(16 + 2 * i, 133, 2, 6, modGradient[i]);
    }

    // Grey out from end of bar to end of scale (87 segments = x 16..189)
    int greyStart = 16 + 2 * DisplayedSegments;
    int greyWidth = (16 + 2 * 87) - greyStart;
    tft.fillRect(greyStart, 133, greyWidth, 6, GreyoutColor);

    // Draw peak hold marker
    int peakHoldPosition = constrain(16 + 2 * peakholdold, 16, 16 + 2 * 86);
    tft.fillRect(peakHoldPosition, 133, 2, 6, (MStatus > 80) ? ModBarSignificantColor : PrimaryColor);

    if (millis() - peakholdmillis >= 1000) {
      if (peakholdold <= DisplayedSegments || peakholdold >= 86) {
        tft.fillRect(peakHoldPosition, 133, 2, 6, GreyoutColor);
      }
    }

    prevDisplayedSegments = DisplayedSegments;
    prevPeakhold = peakholdold;
  }
}

void showAutoSquelch(bool mode) {
  if (mode) {
    tft.drawBitmap(223, 145, AutoSQ, 18, 18, PrimaryColor);
  } else {
    tft.drawBitmap(223, 145, AutoSQ, 18, 18, BackgroundColor);
  }
}

void doSquelch() {
  if (!XDRGTKUSB && !XDRGTKTCP && usesquelch && !autosquelch) Squelch = map(analogRead(PIN_POT), 0, 4095, -100, 920);
  if (Squelch < - 800) Squelch = -100;
  if (Squelch > 900) Squelch = 920;

  if (unit == 0) SquelchShow = Squelch / 10;
  if (unit == 1) SquelchShow = ((Squelch * 100) + 10875) / 1000;
  if (unit == 2) SquelchShow = round((float(Squelch) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0) / 10;
  if (Squelch > 920) Squelch = 920;

  if (autosquelch) {
    if (band < BAND_GAP) {
      if ((USN < fmscansens * 30) && (WAM < 230) && (OStatus < 100 && OStatus > -100) && (!scandxmode || (scandxmode && !scanmute))) {
        if (SQ || BWreset) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          autosquelchtimer = millis();
          SQ = false;
        }
      } else {
        if ((!SQ || BWreset) && (millis() >= autosquelchtimer + 1000)) {
          radio.setMute();
          if (!screenmute && !seek) {
            tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          autosquelchtimer = millis();
          SQ = true;
        }
      }
    } else {
      if ((USN < amscansens * 30) && (OStatus < 20 && OStatus > -20) && (!scandxmode || (scandxmode && !scanmute))) {
        if (!seek) radio.setUnMute();
        if (!screenmute && !seek) {
          tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
        }
        SQ = false;
      } else {
        radio.setMute();
        if (!screenmute && !seek) {
          tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
        }
        SQ = true;
      }
    }
  } else {
    if (language == LANGUAGE_CHS) SquelchSprite.loadFont(FONT16_CHS); else SquelchSprite.loadFont(FONT16);

    if (!XDRGTKUSB && !XDRGTKTCP && usesquelch && (!scandxmode || (scandxmode && !scanmute))) {
      if (!screenmute && usesquelch && !advancedRDS && !afscreen && !rdsstatscreen) {
        if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && (Squelch > Squelchold + 2 || Squelch < Squelchold - 2)) {
          SquelchSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
          SquelchSprite.fillSprite(BackgroundColor);
          if (Squelch == -100) {
            SquelchSprite.drawString("--", 0, 0);
          } else if (Squelch == 920) {
            SquelchSprite.drawString("ST", 0, 0);
          } else {
            SquelchSprite.drawString(String(SquelchShow), 0, 0);
          }
          SquelchSprite.pushSprite(223, 147);
          Squelchold = Squelch;
        }
      }
    }

    if ((XDRGTKUSB || XDRGTKTCP) && (!scandxmode || (scandxmode && !scanmute))) {
      if (!XDRMute) {
        if (Squelch != -1) {
          if (Squelch < SStatus || Squelch == -100 || Squelch == 0) {
            if (!seek) radio.setUnMute();
            if (!screenmute && !seek) {
              tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
            }
            SQ = false;
          } else {
            radio.setMute();
            if (!screenmute && !seek) {
              tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
            }
            SQ = true;
          }
        } else {
          if (Stereostatus) {
            radio.setUnMute();
            if (!screenmute && !seek) {
              tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
            }
            SQ = false;
          } else {
            radio.setMute();
            if (!screenmute && !seek) {
              tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
            }
            SQ = true;
          }
        }
        if (!screenmute && usesquelch && !advancedRDS && !afscreen && !rdsstatscreen) {
          if (Squelch != Squelchold) {
            SquelchSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
            SquelchSprite.fillSprite(BackgroundColor);

            if (Squelch == -1) {
              SquelchSprite.drawString("ST", 0, 0);
            } else if (Squelch == 0) {
              SquelchSprite.drawString("--", 0, 0);
            } else {
              SquelchSprite.drawString(String(SquelchShow), 0, 0);
            }
            if (Squelch != Squelchold) {
              SquelchSprite.pushSprite(223, 147);
            }
            Squelchold = Squelch;
          }
        }
      }
    } else if (usesquelch && (!scandxmode || (scandxmode && !scanmute))) {
      if (Squelch != 920) {
        if (Squelch < SStatus || Squelch == -100 || Squelch == 0) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          SQ = false;
        } else {
          radio.setMute();
          if (!screenmute && !seek) {
            tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          SQ = true;
        }
      } else {
        if (Stereostatus) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          SQ = false;
        } else {
          radio.setMute();
          if (!screenmute && !seek) {
            tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          SQ = true;
        }
      }
    }
  }
  SquelchSprite.unloadFont();
}

void updateBW() {//todo air
  if (BWset == 0) {
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !screenmute && !advancedRDS && !afscreen && !rdsstatscreen) {
      tft.fillRoundRect(248, 36, 69, 18, 2, SecondaryColor);
      tftPrint(ACENTER, "AUTO BW", 282, 38, BackgroundColor, SecondaryColor, 16);
    }
    radio.setFMABandw();
  } else {
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !screenmute && !advancedRDS && !afscreen && !rdsstatscreen) {
      tft.fillRoundRect(248, 36, 69, 18, 2, GreyoutColor);
      tftPrint(ACENTER, "AUTO BW", 282, 38, BackgroundColor, GreyoutColor, 16);
    }
  }
}

void updateiMS() {
  if (band < BAND_GAP) {
    if (iMSset == 0) {
      if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
        tft.fillRoundRect(249, 57, 30, 18, 2, SecondaryColor);
        tftPrint(ACENTER, "iMS", 265, 59, BackgroundColor, SecondaryColor, 16);
      }
      radio.setiMS(1);
    } else {
      if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
        tft.fillRoundRect(249, 57, 30, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "iMS", 265, 59, BackgroundColor, GreyoutColor, 16);
      }
      radio.setiMS(0);
    }
  }
}

void updateEQ() {
  if (band < BAND_GAP) {
    if (EQset == 0) {
      if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
        tft.fillRoundRect(287, 57, 30, 18, 2, SecondaryColor);
        tftPrint(ACENTER, "EQ", 301, 59, BackgroundColor, SecondaryColor, 16);
      }
      radio.setEQ(1);
    } else {
      if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
        tft.fillRoundRect(287, 57, 30, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "EQ", 301, 59, BackgroundColor, GreyoutColor, 16);
      }
      radio.setEQ(0);
    }
  }
}

void updateCodetect() {
  if (
    band > BAND_GAP && band != BAND_AIR) {
    if (WAM) {
      tftPrint(ALEFT, "CO", 50, 61, PrimaryColor, PrimaryColorSmooth, 16);
    } else {
      tftPrint(ALEFT, "CO", 50, 61, BackgroundColor, BackgroundColor, 16);
    }
  }
}

void updateSWMIBand() {
  switch (SWMIBandPos) {
    case SW_MI_BAND_11M:
    case SW_MI_BAND_13M:
    case SW_MI_BAND_15M:
    case SW_MI_BAND_16M:
    case SW_MI_BAND_19M:
    case SW_MI_BAND_22M:
    case SW_MI_BAND_25M:
    case SW_MI_BAND_31M:
    case SW_MI_BAND_41M:
    case SW_MI_BAND_49M:
    case SW_MI_BAND_60M:
    case SW_MI_BAND_75M:
    case SW_MI_BAND_90M:
    case SW_MI_BAND_120M:
    case SW_MI_BAND_160M:
      FrequencySprite.drawString(SWMIBandstring + " ", 0, 0);
      beepresetstart = true;
      if (audiofeedback && beepresetstop) {
        EdgeBeeper();
        beepresetstop = false;
      }
      break;

    case SW_MI_BAND_GAP:
      beepresetstop = true;
      if (audiofeedback && beepresetstart) {
        EdgeBeeper();
        beepresetstart = false;
      }
      break;
  }
}

void doBW() {
  if (band < BAND_GAP) {
    if (BWset > 16) BWset = 0;

    switch (BWset) {
      case 1: radio.setFMBandw(56); break;
      case 2: radio.setFMBandw(64); break;
      case 3: radio.setFMBandw(72); break;
      case 4: radio.setFMBandw(84); break;
      case 5: radio.setFMBandw(97); break;
      case 6: radio.setFMBandw(114); break;
      case 7: radio.setFMBandw(133); break;
      case 8: radio.setFMBandw(151); break;
      case 9: radio.setFMBandw(168); break;
      case 10: radio.setFMBandw(184); break;
      case 11: radio.setFMBandw(200); break;
      case 12: radio.setFMBandw(217); break;
      case 13: radio.setFMBandw(236); break;
      case 14: radio.setFMBandw(254); break;
      case 15: radio.setFMBandw(287); break;
      case 16: radio.setFMBandw(311); break;
    }
    BWsetFM = BWset;
    if (!BWtune) EEPROM.writeByte(EE_BYTE_BWSET_FM, BWsetFM);

    if ((XDRGTKUSB || XDRGTKTCP) && !XDRScan) {
      switch (BWset) {
        case 0: DataPrint("W0\n"); break;
        case 1: DataPrint("W56000\n"); break;
        case 2: DataPrint("W64000\n"); break;
        case 3: DataPrint("W72000\n"); break;
        case 4: DataPrint("W84000\n"); break;
        case 5: DataPrint("W97000\n"); break;
        case 6: DataPrint("W114000\n"); break;
        case 7: DataPrint("W133000\n"); break;
        case 8: DataPrint("W151000\n"); break;
        case 9: DataPrint("W168000\n"); break;
        case 10: DataPrint("W184000\n"); break;
        case 11: DataPrint("W200000\n"); break;
        case 12: DataPrint("W217000\n"); break;
        case 13: DataPrint("W236000\n"); break;
        case 14: DataPrint("W254000\n"); break;
        case 15: DataPrint("W287000\n"); break;
        case 16: DataPrint("W311000\n"); break;
      }
    }
  } else {
    if (BWset > 4) BWset = 1;

    switch (BWset) {
      case 1: radio.setAMBandw(3); break;
      case 2: radio.setAMBandw(4); break;
      case 3: radio.setAMBandw(6); break;
      case 4: radio.setAMBandw(amWide ? 16 : 8); break;   // wide: ask past the documented 8 kHz (the chip may round it)
    }
    BWsetAM = BWset;
    if (!BWtune) EEPROM.writeByte(EE_BYTE_BWSET_AM, BWsetAM);
  }
  updateBW();
  BWreset = true;
  if (!BWtune) EEPROM.commit();
}

// Bandwidth selector. Cursor positions: FM 1 - 16 filters, 17 auto, 18 iMS, 19 EQ, 20 OK;
// AM 1 - 4 filters, 20 OK. The filter under the cursor and an iMS or EQ toggle are applied
// straight away, so the result can be heard. A push on a filter or on OK confirms: only
// then is anything written to the EEPROM. MODE closes the selector and restores the
// settings it was opened with. The underline marks the saved filter meanwhile.
void BWSelectorOpen() {
  ssbOpen = ssbMode;
  SpeechCapture speechBW(true);       // "Select Bandwidth", then the current filter
  BWsetOpen = BWset;
  iMSsetOpen = iMSset;
  EQsetOpen = EQset;
  BuildBWSelector();
  freq_in = 0;
  BWtune = true;
  cueOpen();
  {
    if (band > BAND_GAP) {                // AM bands: the width and the mode
      byte w = BWset >= 1 && BWset <= 4 ? BWset : 1;
      speechCaptureAdd(String(BWButtonLabelsAM[w - 1]) + ", " + (ssbMode == 1 ? "LSB" : ssbMode == 2 ? "USB" : "AM") + (amWide ? ", wide" : ""));
    } else {
      const char *cur = BWsettemp == 20 ? "OK" : BWButtonLabelsFM[BWsettemp - 1];
      speechCaptureAdd(String(cur) + ", on");
    }
  }
}

// One button of the selector; the underline marks the saved filter and the iMS / EQ state
void drawBWButton(byte sel, bool selected) {
  const char *label = sel == 20 ? "OK" : (band < BAND_GAP ? BWButtonLabelsFM : BWButtonLabelsAM)[sel - 1];
  bool active = BWsetOpen == sel || (band < BAND_GAP && ((sel == 17 && BWsetOpen == 0) || (sel == 18 && !iMSset) || (sel == 19 && !EQset)));
  if (band > BAND_GAP && sel >= 5 && sel <= AM_BW_BUTTONS) active = sel == 8 ? amWide : sel == 7 ? ssbMode == 0 : ssbMode == sel - 4;
  drawButton(label, sel - 1, active, selected);
}

static void ssbFine(int dir) {            // SSB: the knob moves 50 Hz; the TEF follows in whole kHz
  ssbFineHz += dir * 50;
  int carry = ssbFineHz >= 500 ? 1 : ssbFineHz < -500 ? -1 : 0;
  if (carry) {
    ssbFineHz -= carry * 1000;
    frequency_AM += carry;
    switch (band) {
      case BAND_LW: frequency_LW = frequency_AM; break;
      case BAND_MW: frequency_MW = frequency_AM; break;
      case BAND_SW: frequency_SW = frequency_AM; break;
    }
    radio.SetFreqAM(frequency_AM);
    ShowFreq(0);
  }
  bfoStart((uint32_t)frequency_AM * 1000UL + ssbFineHz);
}

// SSB: the TEF is tuned beside the carrier so that the carrier (BFO) and the sideband both fall inside the
// filter: 3 and 4 kHz -> 1 kHz, 6 kHz -> 2 kHz, 8 kHz -> 3 kHz beside.
static int8_t ssbOffsetKHz() {
  const int8_t byWidth[5] = {1, 1, 1, 2, 3};      // index = BWset (1..4); 0 = auto, treated as narrow
  return byWidth[BWset <= 4 ? BWset : 1];
}
// SSB audio: the TEF's AM weak-signal handling (softmute, dynamic treble cut) takes the BFO-carried SSB for a weak
// station and turns it down and dulls it. In SSB it is off, the audio is limited to the SSB speech band (150 Hz -
// 3 kHz) and lifted. Only the audio after the detector changes; RF, filter and AGC stay as they are.
static void applySSBAudio() {
  devTEF_Set_Cmd(TEF_AM, 45, 7, 0, 250);        // Set_Softmute_Max: off
  devTEF_Set_Cmd(TEF_AM, 55, 7, 0, 7000);       // Set_Highcut_Max: dynamic treble cut off
  devTEF_Set_Cmd(TEF_AM, 56, 7, 1, 3000);       // Set_Highcut_Min: fixed 3 kHz (the SSB speech band, less hiss)
  devTEF_Set_Cmd(TEF_AM, 57, 7, 0, 30);         // Set_Lowcut_Max: dynamic bass cut off
  devTEF_Set_Cmd(TEF_AM, 58, 7, 1, 150);        // Set_Lowcut_Min: fixed 150 Hz
  devTEF_Set_Cmd(TEF_AM, 80, 5, 60);            // Set_Scaler: +6 dB
}
static int8_t ssbVolume() { return VolSet + 12 > 24 ? 24 : VolSet + 12; }

static void ssbApply(byte mode) {
  if (mode != ssbMode) ssbFineHz = 0;
  const bool was = ssbMode != 0;
  ssbMode = mode;
  radio.setVolume(mode ? ssbVolume() : VolSet);   // the detector gives little audio in SSB
  if (mode && !was) applySSBAudio();
  if (!mode && was) applyAMAudio();               // back to the AM profile (normal or wide)
  amTuneOffset = mode == 1 ? -ssbOffsetKHz() : mode == 2 ? ssbOffsetKHz() : 0;
  if (!mode || band < BAND_GAP) bfoStop();
  if (band > BAND_GAP) radio.SetFreqAM(frequency_AM);
}

void BWSelectorPreview() {
  if (band > BAND_GAP && BWsettemp == 8) return;                           // Wide: toggled with the knob button
  if (band > BAND_GAP && BWsettemp >= 5 && BWsettemp <= 7) {               // LSB / USB / AM: the mode only
    ssbApply(BWsettemp == 7 ? 0 : BWsettemp - 4);
    return;
  }
  if (band < BAND_GAP ? BWsettemp > 17 : BWsettemp > 4) return;  // iMS, EQ or OK
  BWset = BWsettemp == 17 ? 0 : BWsettemp;
  doBW();
  if (band > BAND_GAP && ssbMode) ssbApply(ssbMode);   // keep SSB; the offset follows the new width
}

static void BWSelectorApplyiMSEQ() {
  if (!iMSset && !EQset) iMSEQ = 0;
  else if (iMSset && EQset) iMSEQ = 2;
  else if (!iMSset && EQset) iMSEQ = 3;
  else iMSEQ = 4;
  updateiMS();
  updateEQ();
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("G" + String(!EQset) + String(!iMSset) + "\n");
}

void BWSelectorToggle(bool ims) {
  if (ims) iMSset = !iMSset; else EQset = !EQset;
  BWSelectorApplyiMSEQ();
  cueOnOff(ims ? iMSset : EQset);
}

void BWSelectorClose(bool save) {
  if (save) {
    EEPROM.writeByte(EE_BYTE_IMSSET, iMSset);
    EEPROM.writeByte(EE_BYTE_EQSET, EQset);
    cueConfirm();
  } else {
    BWset = BWsetOpen;
    doBW();  // the selector is still open, so this only brings the tuner back
    if (ssbMode != ssbOpen) ssbApply(ssbOpen);
    if (iMSset != iMSsetOpen || EQset != EQsetOpen) {
      iMSset = iMSsetOpen;
      EQset = EQsetOpen;
      BWSelectorApplyiMSEQ();
    }
    cueBack();
  }
  BWtune = false;
  freq_in = 0;
  if (advancedRDS) {
    BuildAdvancedRDS();
    doBW();
  } else if (afscreen) {
    BuildAFScreen();
    doBW();
  } else {
    BuildDisplay();
    SelectBand();  // applies and saves the bandwidth, and shows iMS and EQ again
  }
}

void doBWtuneDown() {
  rotary = 0;
  byte old = BWsettemp;
  BWsettemp--;
  if (band < BAND_GAP) {
    if (BWsettemp > 20 || BWsettemp == 0) BWsettemp = 20;
  } else {
    if (BWsettemp > AM_BW_BUTTONS && BWsettemp < 20) BWsettemp = AM_BW_BUTTONS; else if (BWsettemp == 0) BWsettemp = 20;
  }
  BWSelectorPreview();
  drawBWButton(old, false);
  drawBWButton(BWsettemp, true);
  cuePosition(BWsettemp == 20 ? (band < BAND_GAP ? 19 : AM_BW_BUTTONS) : BWsettemp - 1, band < BAND_GAP ? 20 : AM_BW_BUTTONS + 1);
}

void doBWtuneUp() {
  rotary = 0;
  byte old = BWsettemp;
  BWsettemp++;
  if (band < BAND_GAP) {
    if (BWsettemp > 20) BWsettemp = 1;
  } else {
    if (BWsettemp > AM_BW_BUTTONS && BWsettemp < 20) BWsettemp = 20; else if (BWsettemp > 20) BWsettemp = 1;
  }
  BWSelectorPreview();
  drawBWButton(old, false);
  drawBWButton(BWsettemp, true);
  cuePosition(BWsettemp == 20 ? (band < BAND_GAP ? 19 : AM_BW_BUTTONS) : BWsettemp - 1, band < BAND_GAP ? 20 : AM_BW_BUTTONS + 1);
}

void doTuneMode() {
  switch (tunemode) {
    case TUNE_MAN:
      if (band == BAND_SW) {
        if (showSWMIBand && nowToggleSWMIBand) {
          tunemode = TUNE_MI_BAND;
        } else {
          tunemode = TUNE_AUTO;
        }
      } else {
        tunemode = TUNE_AUTO;
      }
      break;

    case TUNE_MI_BAND:
    case TUNE_AUTO:
      tunemode = TUNE_MEM;
      break;

    case TUNE_MEM:
      if (!bandforbidden) tunemode = TUNE_MAN;
      break;
  }
  ShowTuneMode();
  ShowMemoryPos();
  cuePosition(tunemode == TUNE_MAN ? 0 : tunemode == TUNE_MEM ? 2 : 1, 3);
  EEPROM.writeByte(EE_BYTE_TUNEMODE, tunemode);
  EEPROM.commit();
}

void ShowTuneMode() {
  if (!screenmute) {
    switch (tunemode) {
      case TUNE_MAN:
        if (band == BAND_SW && nowToggleSWMIBand) {
          tftPrint(ACENTER, "AUTO", 22, 60, GreyoutColor, GreyoutColor, 16);
          tft.fillRoundRect(2, 58, 40, 18, 2, GreyoutColor);
          tftPrint(ACENTER, "BAND", 22, 60, BackgroundColor, GreyoutColor, 16);
        } else {
          tftPrint(ACENTER, "BAND", 22, 60, GreyoutColor, GreyoutColor, 16);
          tft.fillRoundRect(2, 58, 40, 18, 2, GreyoutColor);
          tftPrint(ACENTER, "AUTO", 22, 60, BackgroundColor, GreyoutColor, 16);
        }

        tft.fillRoundRect(2, 36, 40, 18, 2, SecondaryColor);
        tftPrint(ACENTER, "MAN", 22, 38, BackgroundColor, SecondaryColor, 16);

        tft.fillRoundRect(2, 80, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, GreyoutColor, 16);
        break;

      case TUNE_AUTO:
        tft.fillRoundRect(2, 58, 40, 18, 2, SecondaryColor);
        tftPrint(ACENTER, "AUTO", 22, 60, BackgroundColor, SecondaryColor, 16);

        tft.fillRoundRect(2, 36, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MAN", 22, 38, BackgroundColor, GreyoutColor, 16);

        tft.fillRoundRect(2, 80, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, GreyoutColor, 16);
        break;

      case TUNE_MEM:
        if (band == BAND_SW && nowToggleSWMIBand) {
          tftPrint(ACENTER, "AUTO", 22, 60, GreyoutColor, GreyoutColor, 16);

          tft.fillRoundRect(2, 58, 40, 18, 2, GreyoutColor);
          tftPrint(ACENTER, "BAND", 22, 60, BackgroundColor, GreyoutColor, 16);
        } else {
          tftPrint(ACENTER, "BAND", 22, 60, BackgroundColor, GreyoutColor, 16);

          tft.fillRoundRect(2, 58, 40, 18, 2, GreyoutColor);
          tftPrint(ACENTER, "AUTO", 22, 60, BackgroundColor, GreyoutColor, 16);
        }

        tft.fillRoundRect(2, 36, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MAN", 22, 38, BackgroundColor, GreyoutColor, 16);

        if (memorystore) {
          tft.fillRoundRect(2, 80, 40, 18, 2, SignificantColor);
          tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, SignificantColor, 16);
        } else {
          tft.fillRoundRect(2, 80, 40, 18, 2, SecondaryColor);
          tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, SecondaryColor, 16);
        }
        break;

      case TUNE_MI_BAND:
        tft.fillRoundRect(2, 58, 40, 18, 2, SecondaryColor);
        tftPrint(ACENTER, "BAND", 22, 60, BackgroundColor, SecondaryColor, 16);

        tft.fillRoundRect(2, 36, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MAN", 22, 38, BackgroundColor, GreyoutColor, 16);

        tft.fillRoundRect(2, 80, 40, 18, 2, GreyoutColor);
        tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, GreyoutColor, 16);
        break;
    }
  }
}

void ShowRSSI() {
  if (wifi) rssi = WiFi.RSSI(); else rssi = 0;
  if (rssiold != rssi) {
    if (rssiold == 0) tft.drawBitmap(282, 3, WiFiX, 30, 25, BackgroundColor);
    rssiold = rssi;
    if (!wifi && batterydetect) {
      tft.drawBitmap(282, 3, WiFi4, 30, 25, BackgroundColor);
    } else if (rssi == 0) {
      tft.drawBitmap(282, 3, WiFi4, 30, 25, GreyoutColor);
      tft.drawBitmap(282, 3, WiFiX, 30, 25, BarSignificantColor);
    } else if (rssi > -50 && rssi < 0) {
      tft.drawBitmap(282, 3, WiFi4, 30, 25, WifiColorHigh);
    } else if (rssi > -60) {
      tft.drawBitmap(282, 3, WiFi4, 30, 25, GreyoutColor);
      tft.drawBitmap(282, 3, WiFi3, 30, 25, WifiColorHigh);
    } else if (rssi > -70) {
      tft.drawBitmap(282, 3, WiFi4, 30, 25, GreyoutColor);
      tft.drawBitmap(282, 3, WiFi2, 30, 25, WifiColorLow);
    } else {
      tft.drawBitmap(282, 3, WiFi4, 30, 25, GreyoutColor);
      tft.drawBitmap(282, 3, WiFi1, 30, 25, WifiColorLow);
    }
  }
}

void CycleBatteryDisplay() {
  screensavertimer = millis();
  tottimer = millis();
  batteryoptions = (batteryoptions + 1) % RADIO_BATTERY_CNT;
  EEPROM.writeByte(EE_BYTE_BATTERY_OPTIONS, batteryoptions);
  EEPROM.commit();
  // Erase the previous representation and invalidate all cached values.
  tft.fillRect(277, 3, 41, 25, BackgroundColor);
  batteryold = 255;
  batteryVold = -100;
  vPerold = -100;
  batupdatetimer = millis() - TIMER_BAT_TIMER;
  ShowBattery();
}

void ShowBattery() {
  if (millis() - batupdatetimer >= TIMER_BAT_TIMER) {  // overflow safe
    batupdatetimer = millis();
  } else {
    return;
  }

  float v = analogReadMilliVolts(BATTERY_PIN) * 0.002; // assume a half divider
  battery = map(constrain(v, BAT_LEVEL_EMPTY, BAT_LEVEL_FULL), BAT_LEVEL_EMPTY, BAT_LEVEL_FULL, 0, BAT_LEVEL_STAGE);
  byte batteryprobe = map(constrain(v, BAT_LEVEL_EMPTY, BAT_LEVEL_FULL), BAT_LEVEL_EMPTY, BAT_LEVEL_FULL, 0, 20);

  if (batteryold != batteryprobe) {
    if (batterydetect) {
      if (battery == 0) {
        tft.drawRoundRect(277, 6, 37, 20, 2, BarSignificantColor);
        tft.fillRoundRect(313, 13, 4, 6, 2, BarSignificantColor);
      } else {
        tft.drawRoundRect(277, 6, 37, 20, 2, ActiveColor);
        tft.fillRoundRect(313, 13, 4, 6, 2, ActiveColor);
      }
      if (batteryoptions != BATTERY_VALUE && batteryoptions != BATTERY_PERCENT && battery != 0) {
        tft.fillRoundRect(279, 8, (battery * 8) , 16, 2, BarInsignificantColor);
      } else {
        tft.fillRoundRect(279, 8, 33, 16, 2, BackgroundColor);
      }
    }
    batteryold = batteryprobe;

    if (batterydetect) {
      float vPer = constrain((v - BATTERY_LOW_VALUE) / (BATTERY_FULL_VALUE - BATTERY_LOW_VALUE), 0.0, 1.0) * 100;

      if (fabs(v - batteryVold) > 0.05 && batteryoptions == BATTERY_VALUE) {
        tftPrint(ALEFT, String(v, 2) + "V", 279, 9, BatteryValueColor, BatteryValueColorSmooth, 16);
        batteryVold = v;
      } else if (int(vPer) != int(vPerold) && batteryoptions == BATTERY_PERCENT && abs(vPer - vPerold) > 0.5) {
        tftPrint(ALEFT, String(vPer, 0) + "%", 279, 9, BatteryValueColor, BatteryValueColorSmooth, 16);
        vPerold = vPer;
      }
    }
  }
  batteryVold = 0;
  vPerold = 0;
}

void CheckBatteryWarning() {
  if (!batterydetect || wifi || screenmute || batteryWarningActive) return;
  if (menu || BWtune || freqkeypadtune || freqBandPicker || afscreen || rdsstatscreen || scandxmode) return;
  if (batteryWarningTimer != 0 && millis() - batteryWarningTimer < TIMER_BATTERY_WARNING_REPEAT) return;

  float v = analogReadMilliVolts(BATTERY_PIN) * 0.002; // assume a half divider
  if (v > BAT_LEVEL_WARN) return;

  batteryWarningActive = true;
  batteryWarningTimer = millis();

  tft.drawRoundRect(10, 30, 300, 170, 5, ActiveColor);
  tft.fillRoundRect(12, 32, 296, 166, 5, BackgroundColor);
  tftPrint(ACENTER, textUI(328), 160, 90, ActiveColor, ActiveColorSmooth, 28);
  tftPrint(ACENTER, textUI(329), 160, 140, ActiveColor, ActiveColorSmooth, 16);

  radio.tone(200, -5, 2000);
  speak("Battery almost empty");
}

void DataPrint(String string) {
  if (XDRGTKUSB) Serial.print(string);
  if (XDRGTKTCP) RemoteClient.print(string);
}

void TuneUp() {
  aftest = true;
  aftimer = millis();
  unsigned int temp = 0;
  if (stepsize == 0) {
    if (band > BAND_GAP) {
      if (frequency_AM <= MWHighEdgeSet && frequency_AM >= MWLowEdgeSet) {
        if (!mwstepsize) {
          temp = FREQ_MW_STEP_9K;
          frequency_AM = (frequency_AM / FREQ_MW_STEP_9K) * FREQ_MW_STEP_9K;
        } else if (mwstepsize) {
          temp = FREQ_MW_STEP_10K;
          frequency_AM = (frequency_AM / FREQ_MW_STEP_10K) * FREQ_MW_STEP_10K;
        }
      } else if (frequency_AM < MWLowEdgeSet) {
        temp = FREQ_MW_STEP_9K;
        frequency_AM = (frequency_AM / FREQ_MW_STEP_9K) * FREQ_MW_STEP_9K;
      } else if (frequency_AM <= SWHighEdgeSet && frequency_AM >= SWLowEdgeSet) {
        temp = FREQ_SW_STEP_5K;
        frequency_AM = (frequency_AM / FREQ_SW_STEP_5K) * FREQ_SW_STEP_5K;
      }
#ifdef HAS_AIR_BAND
      else if (frequency_AM < AIRHighEdgeSet && frequency_AM > AIRLowEdgeSet) {

        if (airstepsize == 0) temp = FREQ_AIR_STEP_25K;
        else temp = FREQ_AIR_STEP_8K33;
      }
#endif
    } else {
      if (band == BAND_OIRT) {
        temp = FREQ_OIRT_STEP_30K;
      } else {
        switch (fmdefaultstepsize) {
          case 0: temp = FREQ_FM_STEP_50K; break;
          case 1: temp = FREQ_FM_STEP_100K; break;
          case 2: temp = FREQ_FM_STEP_200K; break;
        }
      }
    }
  }
  if (stepsize == 1) temp = 1;
  else if (stepsize == 2) temp = 10;
  else if (stepsize == 3) temp = 100;
  else if (stepsize == 4) temp = 1000;
  if (rotaryaccelerate && rotarycounter > 2) temp *= 2;

  if (band == BAND_FM) {
    frequency += temp;
    if (scandxmode) {
      while (IsFrequencyUsed(frequency) || presets[memorypos].band != BAND_FM) {
        frequency += temp;
      }
    }

    if (fmdefaultstepsize == 2 && stepsize == 0 && frequency == 8795) frequency = 8790;
    if (frequency >= (HighEdgeSet * 10) + 1) {
      if (scandxmode) rabbitearssend();
      frequency = LowEdgeSet * 10;
      if (fmdefaultstepsize == 2 && stepsize == 0 && frequency == 8750) frequency = 8775;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreq(frequency);
  } else if (band == BAND_OIRT) {
    frequency_OIRT += temp;
    if (scandxmode) {
      while (IsFrequencyUsed(frequency_OIRT) || presets[memorypos].band != BAND_OIRT) {
        frequency_OIRT += temp;
      }
    }
    if (frequency_OIRT > HighEdgeOIRTSet) {
      frequency_OIRT = LowEdgeOIRTSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreq(frequency_OIRT);
  } else if (band == BAND_LW) {
    frequency_AM += temp;
    if (frequency_AM > LWHighEdgeSet) {
      frequency_AM = LWLowEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_LW = frequency_AM;
  } else if (band == BAND_MW) {
    frequency_AM += temp;
    if (frequency_AM > MWHighEdgeSet) {
      frequency_AM = MWLowEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_MW = frequency_AM;
  } else if (band == BAND_SW) {
    if (rotaryaccelerate && rotarycounter > 2) temp *= 2;
    frequency_AM += temp;
    if (frequency_AM > SWHighEdgeSet) {
      frequency_AM = SWLowEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_SW = frequency_AM;
  }
#ifdef HAS_AIR_BAND
  else if (band == BAND_AIR) {
    frequency_AM += temp;
    if (frequency_AIR > AIRHighEdgeSet) {
      frequency_AM = AIRLowEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_AIR = frequency_AM;
  }
#endif
  radio.clearRDS(fullsearchrds);
  if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
  if (RDSSPYTCP) RemoteClient.print("G:\r\nRESET-------\r\n\r\n");
}

void TuneDown() {
  aftest = true;
  aftimer = millis();
  unsigned int temp = 0;
  if (stepsize == 0) {
    if (band > BAND_GAP) {
      if (frequency_AM < MWHighEdgeSet && frequency_AM > MWLowEdgeSet) {
        if (!mwstepsize) {
          temp = FREQ_MW_STEP_9K;
          frequency_AM = (frequency_AM / FREQ_MW_STEP_9K) * FREQ_MW_STEP_9K;
        } else if (mwstepsize) {
          temp = FREQ_MW_STEP_10K;
          frequency_AM = (frequency_AM / FREQ_MW_STEP_10K) * FREQ_MW_STEP_10K;
        }
      } else if (frequency_AM < MWLowEdgeSet) {
        temp = FREQ_MW_STEP_9K;
        frequency_AM = (frequency_AM / FREQ_MW_STEP_9K) * FREQ_MW_STEP_9K;
      } else {
        temp = FREQ_SW_STEP_5K;
        frequency_AM = (frequency_AM / FREQ_SW_STEP_5K) * FREQ_SW_STEP_5K;
      }
    } else {
      if (band == BAND_OIRT) {
        temp = FREQ_OIRT_STEP_30K;
      } else {
        switch (fmdefaultstepsize) {
          case 0: temp = FREQ_FM_STEP_50K; break;
          case 1: temp = FREQ_FM_STEP_100K; break;
          case 2: temp = FREQ_FM_STEP_200K; break;
        }
      }
    }
  }
  if (stepsize == 1) temp = 1;
  else if (stepsize == 2) temp = 10;
  else if (stepsize == 3) temp = 100;
  else if (stepsize == 4) temp = 1000;
  if (rotaryaccelerate && rotarycounter > 2) temp *= 2;

  if (band == BAND_FM) {
    frequency -= temp;
    if (fmdefaultstepsize == 2 && stepsize == 0 && frequency == 8770) frequency = 8775;
    if (fmdefaultstepsize == 2 && stepsize == 0 && frequency == 8755) frequency = 10790;

    if (frequency < LowEdgeSet * 10) {
      frequency = HighEdgeSet * 10;
      if (fmdefaultstepsize == 2 && stepsize == 0 && frequency == 10800) frequency = 10790;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreq(frequency);
  } else if (band == BAND_OIRT) {
    frequency_OIRT -= temp;
    if (frequency_OIRT < LowEdgeOIRTSet) {
      frequency_OIRT = HighEdgeOIRTSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreq(frequency_OIRT);
  } else if (band == BAND_LW) {
    frequency_AM -= temp;
    if (frequency_AM < LWLowEdgeSet) {
      frequency_AM = LWHighEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_LW = frequency_AM;
  } else if (band == BAND_MW) {
    frequency_AM -= temp;
    if (frequency_AM < MWLowEdgeSet) {
      frequency_AM = MWHighEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_MW = frequency_AM;
  } else if (band == BAND_SW) {
    if (rotaryaccelerate && rotarycounter > 2) temp *= 2;
    frequency_AM -= temp;
    if (frequency_AM < SWLowEdgeSet) {
      frequency_AM = SWHighEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_SW = frequency_AM;
  }
  radio.clearRDS(fullsearchrds);
  if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
  if (RDSSPYTCP) RemoteClient.print("G:\r\nRESET-------\r\n\r\n");
}

void EdgeBeeper() {
  radio.tone(50, -5, 2000);
  if (radio.mute) {
    radio.setMute();
    if (!screenmute) {
      tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
    }
  } else {
    radio.setUnMute();
    if (!screenmute) {
      tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
    }
  }
}

void Seek(bool mode) {
  radio.setMute();
  if (seekinit) {
    if (stepsize != 0) {
      stepsize = 0;
      RoundStep();
      ShowStepSize();
    }
    seekinit = false;
  }

  if (!screenmute) {
    tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
  }
  if (!mode) TuneDown(); else TuneUp();
  delay(50);

  ShowFreq(0);
  if (XDRGTKUSB || XDRGTKTCP) {
    if (band == BAND_FM) DataPrint("M0\nT" + String(frequency * 10) + "\n"); else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10) + "\n"); else DataPrint("M1\nT" + String(frequency_AM) + "\n");
  }

  if (band < BAND_GAP) {
    radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
    if ((USN < fmscansens * 30) && (WAM < 230) && (OStatus < 80 && OStatus > -80) && (!usesquelch || (Squelch < SStatus || Squelch == 920))) {
      seek = false;
      radio.setUnMute();
      if (!screenmute) {
        tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
      }
      store = true;
    } else {
      seek = true;
      if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
      if (RDSSPYTCP) RemoteClient.print("G:\r\nRESET-------\r\n\r\n");
    }
  } else {
    radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
    if ((USN < amscansens * 30) && (OStatus < 20 && OStatus > -20) && (!usesquelch || (Squelch < SStatus || Squelch == 920))) {
      seek = false;
      radio.setUnMute();
      if (!screenmute) {
        tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);
      }
      store = true;
    } else {
      seek = true;
    }
  }
}

void SetTunerPatch() {
  if (TEF != 102 && TEF != 205) {
    radio.init(102);
    uint16_t device;
    uint16_t hw;
    uint16_t sw;
    radio.getIdentification(device, hw, sw);
    TEF = highByte(hw) * 100 + highByte(sw);
    tft.fillScreen(BackgroundColor);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));

    if (TEF != 102 && TEF != 205) {
      tftPrint(ACENTER, textUI(35), 150, 78, ActiveColor, ActiveColorSmooth, 28);
      for (;;);
    }
    EEPROM.writeByte(EE_BYTE_TEF, TEF);
    EEPROM.commit();
    Tuner_Reset();
    ESP.restart();
  }
}

void read_encoder() {
  if (!digitalRead(ROTARY_PIN_A) || !digitalRead(ROTARY_PIN_B)) {
    unsigned long rotaryElapsed = millis() - rotarytimer;
    if (rotaryElapsed >= 45) {
      rotarycounteraccelerator = 6;  // Quick flicks
      rotarycounter = 0;
    } else if (rotaryElapsed >= 30) {
      rotarycounteraccelerator = 4;
      rotarycounter = 0;
    } else if (rotaryElapsed >= 15) {
      rotarycounteraccelerator = 2;  // Steady fast
      rotarycounter = 0;
    }
  }

  static uint8_t old_AB = 3;
  static int8_t encval = 0;
  static const int8_t enc_states[] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

  old_AB <<= 2;

  if (digitalRead(ROTARY_PIN_A)) old_AB |= 0x02;
  if (digitalRead(ROTARY_PIN_B)) old_AB |= 0x01;
  encval += enc_states[( old_AB & 0x0f )];
  if (!(255 - old_AB)) encval = 0; // Unstick -2 or 2

  if (optenc) {
    if (encval > 4) {
      if (rotarymode) rotary = -1; else rotary = 1;
      encval = 0;
    } else if (encval < -4) {
      if (rotarymode) rotary = 1; else rotary = -1;
      encval = 0;
    }
  } else {
    if (encval > 3) {
      if (rotarymode) rotary = -1; else rotary = 1;
      rotarycounter++;
      rotarytimer = millis();
      encval = 0;
    } else if (encval < -3) {
      if (rotarymode) rotary = 1; else rotary = -1;
      rotarycounter++;
      rotarytimer = millis();
      encval = 0;
    }
  }

  if ((old_AB & 0x03) == 0x03) encval = 0; // Discard stale partial count at rest
}

void MuteScreen(bool setting) {
  if (!setting && screenmute) {
    screenmute = false;
    setupmode = true;
    leave = true;
    tft.writecommand(0x11);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    if (band < BAND_GAP) {
      if (afscreen) {
        BuildAFScreen();
        freq_in = 0;
      } else if (advancedRDS) {
        BuildAdvancedRDS();
        freq_in = 0;
      } else if (rdsstatscreen) {
        BuildRDSStatScreen();
        freq_in = 0;
      } else {
        BuildDisplay();
        freq_in = 0;
        SelectBand();
      }
    } else {
      BuildDisplay();
      freq_in = 0;
      SelectBand();
    }
    setupmode = false;
  } else if (setting && !screenmute) {
    screenmute = true;
    analogWrite(CONTRASTPIN, 0);
    tft.writecommand(0x10);
  }
}

void DefaultSettings() {
  EEPROM.writeByte(EE_BYTE_FREQ_KEYPAD, 1);
  EEPROM.writeByte(EE_BYTE_ARS_DISPLAY, 0);
  for (byte i = 0; i < 30; i++) {  // empty halls of fame
    EEPROM.writeByte(EE_SNAKE_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_TETRIS_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_TEFMAN_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_INVADERS_SCORES + i, 0xFF);
  }
  EEPROM.writeByte(EE_BYTE_CHECKBYTE, EE_CHECKBYTE_VALUE);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_FM, 10000);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_OIRT, FREQ_FM_OIRT_START);
  EEPROM.writeByte(EE_BYTE_VOLSET, 0);
  EEPROM.writeUInt(EE_UINT16_CONVERTERSET, 0);
  EEPROM.writeUInt(EE_UINT16_FMLOWEDGESET, 875);
  EEPROM.writeUInt(EE_UINT16_FMHIGHEDGESET, 1080);
  EEPROM.writeByte(EE_BYTE_CONTRASTSET, 50);
  EEPROM.writeByte(EE_BYTE_STEREOLEVEL, 0);
  EEPROM.writeByte(EE_BYTE_BANDFM, FM_BAND_ALL);
  EEPROM.writeByte(EE_BYTE_BANDAM, AM_BAND_ALL);
  EEPROM.writeByte(EE_BYTE_HIGHCUTLEVEL, 70);
  EEPROM.writeByte(EE_BYTE_HIGHCUTOFFSET, 0);
  EEPROM.writeByte(EE_BYTE_LEVELOFFSET, 0);
  EEPROM.writeByte(EE_BYTE_RTBUFFER, 1);
  EEPROM.writeByte(EE_BYTE_EDGEBEEP, 0);
  EEPROM.writeByte(EE_BYTE_SOFTMUTEAM, 1);
  EEPROM.writeByte(EE_BYTE_SOFTMUTEFM, 0);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_AM, 828);
  EEPROM.writeByte(EE_BYTE_LANGUAGE, 0);
  EEPROM.writeByte(EE_BYTE_SHOWRDSERRORS, 1);
  EEPROM.writeByte(EE_BYTE_TEF, 0);
  EEPROM.writeByte(EE_BYTE_STEPSIZE, 0);
  EEPROM.writeByte(EE_BYTE_TUNEMODE, 0);
  EEPROM.writeByte(EE_BYTE_OPTENC, 0);
  EEPROM.writeByte(EE_BYTE_IMSSET, 1);
  EEPROM.writeByte(EE_BYTE_EQSET, 1);
  EEPROM.writeByte(EE_BYTE_BAND, BAND_FM);
  EEPROM.writeByte(EE_BYTE_LOWLEVELSET, -15);
  EEPROM.writeByte(EE_BYTE_MEMORYPOS, 0);
  EEPROM.writeByte(EE_BYTE_REGION, 0);
  EEPROM.writeByte(EE_BYTE_RDS_UNDERSCORE, 0);
  EEPROM.writeByte(EE_BYTE_USBMODE, 0);
  EEPROM.writeByte(EE_BYTE_WIFI, 0);
  EEPROM.writeByte(EE_BYTE_SUBNETCLIENT, 1);
  EEPROM.writeByte(EE_BYTE_WIFI_STATICIP, 0);
  EEPROM.writeUInt(EE_UINT16_WIFI_IP, 0);
  EEPROM.writeUInt(EE_UINT16_WIFI_GATEWAY, 0);
  EEPROM.writeUInt(EE_UINT16_WIFI_SUBNET, 0);
  EEPROM.writeByte(EE_BYTE_SHOWSWMIBAND, 1);
  EEPROM.writeByte(EE_BYTE_RDS_FILTER, 1);
  EEPROM.writeByte(EE_BYTE_RDS_PIERRORS, 0);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_LW, 180);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_MW, 540);
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_SW, 1800);
  EEPROM.writeString(EE_STRING_XDRGTK_KEY, "password");
  EEPROM.writeString(EE_STRING_RABBITEARSUSER, "");
  EEPROM.writeString(EE_STRING_RABBITEARSPASSWORD, "");
  EEPROM.writeByte(EE_BYTE_USESQUELCH, 1);
  EEPROM.writeByte(EE_BYTE_SHOWMODULATION, 1);
  EEPROM.writeByte(EE_BYTE_AM_NB, 0);
  EEPROM.writeByte(EE_BYTE_FM_NB, 0);
  EEPROM.writeByte(EE_BYTE_AUDIOMODE, 0);
  EEPROM.writeByte(EE_BYTE_TOUCH_ROTATING, 0);
  EEPROM.writeUInt(EE_UINT16_LOWEDGEOIRTSET, 0);
  EEPROM.writeUInt(EE_UINT16_HIGHEDGEOIRTSET, 0);
  EEPROM.writeByte(EE_BYTE_POWEROPTIONS, 1);
  EEPROM.writeByte(EE_BYTE_CURRENTTHEME, 0);
  EEPROM.writeByte(EE_BYTE_FMDEFAULTSTEPSIZE, 1);
  EEPROM.writeByte(EE_BYTE_SCREENSAVERSET, 0);
  EEPROM.writeInt(EE_INT16_AMLEVELOFFSET, 0);
  EEPROM.writeByte(EE_BYTE_UNIT, 0);
  EEPROM.writeByte(EE_BYTE_AF, 0);
  EEPROM.writeByte(EE_BYTE_STEREO, 1);
  EEPROM.writeByte(EE_BYTE_BATTERY_OPTIONS, BATTERY_VALUE);
  EEPROM.writeByte(EE_BYTE_AM_CO_DECT, 100);
  EEPROM.writeByte(EE_BYTE_AM_CO_DECT_COUNT, 3);
  EEPROM.writeByte(EE_BYTE_AM_RF_GAIN, 0);
  EEPROM.writeByte(EE_BYTE_SORTAF, 1);
  EEPROM.writeByte(EE_BYTE_STATIONLISTID, 1);
  EEPROM.writeByte(EE_BYTE_FM_DEEMPHASIS, DEEMPHASIS_50);
  EEPROM.writeByte(EE_BYTE_BWSET_FM, 0);
  EEPROM.writeByte(EE_BYTE_BWSET_AM, 2);
  EEPROM.writeByte(EE_BYTE_BANDAUTOSW, 0);
  EEPROM.writeByte(EE_BYTE_FASTPS, 1);
  EEPROM.writeByte(EE_BYTE_TOT, 0);
  EEPROM.writeByte(EE_BYTE_MWREGION, 0);
  EEPROM.writeByte(EE_BYTE_AMSCANSENS, 4);
  EEPROM.writeByte(EE_BYTE_FMSCANSENS, 4);
  EEPROM.writeByte(EE_BYTE_FREQFONT, 3);
  EEPROM.writeByte(EE_BYTE_SKIN, 0);
  EEPROM.writeByte(EE_BYTE_XDRGTKMUTE, 0);
  EEPROM.writeByte(EE_BYTE_FMAGC, 92);
  EEPROM.writeByte(EE_BYTE_AMAGC, 100);
  EEPROM.writeByte(EE_BYTE_FMSI, 1);
  EEPROM.writeByte(EE_BYTE_SCANSTART, 0);
  EEPROM.writeByte(EE_BYTE_SCANSTOP, 9);
  EEPROM.writeByte(EE_BYTE_SCANHOLD, 5);
  EEPROM.writeByte(EE_BYTE_SCANMEM, 1);
  EEPROM.writeByte(EE_BYTE_SCANCANCEL, 0);
  EEPROM.writeByte(EE_BYTE_SCANMUTE, 0);
  EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, 0);
  EEPROM.writeByte(EE_BYTE_LONGBANDPRESS, 0);
  EEPROM.writeByte(EE_BYTE_SHOWCLOCK, 1);
  EEPROM.writeByte(EE_BYTE_SHOWLONGPS, 1);
  EEPROM.writeUInt(EE_UINT16_MEMSTARTFREQ, 875);
  EEPROM.writeUInt(EE_UINT16_MEMSTOPFREQ, 1080);
  EEPROM.writeByte(EE_BYTE_MEMSTARTPOS, 1);
  EEPROM.writeByte(EE_BYTE_MEMSTOPPOS, 10);
  EEPROM.writeByte(EE_BYTE_MEMPIONLY, 1);
  EEPROM.writeByte(EE_BYTE_MEMDOUBLEPI, 0);
  EEPROM.writeByte(EE_BYTE_WAITONLYONSIGNAL, 1);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH1, 300);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH2, 3450);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH3, 300);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH4, 3450);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH5, 3);
  EEPROM.writeByte(EE_BYTE_NTPOFFSET, 1);
  EEPROM.writeByte(EE_BYTE_NTPOFFSET_MIN, 0);
  EEPROM.writeByte(EE_BYTE_AUTOLOG, 1);
  EEPROM.writeByte(EE_BYTE_AUTODST, 1);
  EEPROM.writeByte(EE_BYTE_CLOCKAMPM, 0);
  EEPROM.writeUInt(EE_UINT16_PICTLOCK, 0);

#ifdef HAS_AIR_BAND
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_AIR, 135350);
  EEPROM.writeByte(EE_BYTE_AIRSTEPSIZE, 0);
#endif

#ifdef DYNAMIC_SPI_SPEED
  EEPROM.writeByte(EE_BYTE_SPISPEED, 7);
#else
  EEPROM.writeByte(EE_BYTE_SPISPEED, 0);
#endif

#ifdef DEEPELEC_DP_66X
  EEPROM.writeByte(EE_BYTE_ROTARYMODE, 1);
  EEPROM.writeByte(EE_BYTE_INVERTDISPLAY, 0);
  EEPROM.writeByte(EE_BYTE_DISPLAYFLIP, 1);
  EEPROM.writeByte(EE_BYTE_HARDWARE_MODEL, PORTABLE_TOUCH_ILI9341);
#else
  EEPROM.writeByte(EE_BYTE_ROTARYMODE, 0);
  EEPROM.writeByte(EE_BYTE_INVERTDISPLAY, 1);
  EEPROM.writeByte(EE_BYTE_DISPLAYFLIP, 0);
  EEPROM.writeByte(EE_BYTE_HARDWARE_MODEL, BASE_ILI9341);
#endif

  for (int i = 0; i < EE_PRESETS_CNT; i++) {
    EEPROM.writeByte(i + EE_PRESETS_BAND_START, BAND_FM);
    EEPROM.writeUInt((i * 4) + EE_PRESETS_FREQUENCY_START, EE_PRESETS_FREQUENCY);
    EEPROM.writeByte(i + EE_PRESET_BW_START, 0);
    EEPROM.writeByte(i + EE_PRESET_MS_START, 1);

    for (int y = 0; y < 9; y++) {
      EEPROM.writeByte((i * 9) + y + EE_PRESETS_RDSPS_START, '\0');
    }

    for (int y = 0; y < 5; y++) {
      EEPROM.writeByte((i * 5) + y + EE_PRESETS_RDSPI_START, '\0');
    }
  }

  EEPROM.commit();

  handleCreateNewLogbook();
}

void tftReplace(int8_t offset, const String & textold, const String & text, int16_t x, int16_t y, int color, int smoothcolor, int background, uint8_t fontsize) {
  speechCaptureAdd(text);
  const uint8_t *selectedFont = nullptr;
  if (language == LANGUAGE_CHS) {
    if (fontsize == 16) selectedFont = FONT16_CHS;
    if (fontsize == 28) selectedFont = FONT28_CHS;
  } else {
    if (fontsize == 16) selectedFont = FONT16;
    if (fontsize == 28) selectedFont = FONT28;
  }
  if (fontsize == 48) selectedFont = FONT48;

  tft.loadFont(selectedFont);
  tft.setTextColor(background, background, false);

  switch (offset) {
    case -1: tft.setTextDatum(TL_DATUM); break;
    case 0: tft.setTextDatum(TC_DATUM); break;
    case 1: tft.setTextDatum(TR_DATUM); break;
  }

  tft.drawString(textold, x, y);
  tft.setTextColor(color, smoothcolor, false);

  switch (offset) {
    case -1: tft.setTextDatum(TL_DATUM); break;
    case 0: tft.setTextDatum(TC_DATUM); break;
    case 1: tft.setTextDatum(TR_DATUM); break;
  }

  String modifiedText = text;
  modifiedText.replace("\n", " ");

  tft.drawString(modifiedText, x, y);
  tft.unloadFont();
}

void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize) {
  speechCaptureAdd(text);
  const uint8_t *selectedFont = nullptr;
  if (language == LANGUAGE_CHS) {
    if (fontsize == 16) selectedFont = FONT16_CHS;
    if (fontsize == 28) selectedFont = FONT28_CHS;
  } else {
    if (fontsize == 16) selectedFont = FONT16;
    if (fontsize == 28) selectedFont = FONT28;
  }

  if (fontsize == 48) selectedFont = FONT48;

  tft.loadFont(selectedFont);

  tft.setTextColor(color, smoothcolor, (fontsize == 52 ? true : false));

  switch (offset) {
    case -1: tft.setTextDatum(TL_DATUM); break;
    case 0: tft.setTextDatum(TC_DATUM); break;
    case 1: tft.setTextDatum(TR_DATUM); break;
  }

  String modifiedText = text;
  modifiedText.replace("\n", " ");

  tft.drawString(modifiedText, x, y, 1);
  tft.unloadFont();
}

// Width in pixels of a text in one of the smooth fonts used by tftPrint()
uint16_t tftTextWidth(const String & text, uint8_t fontsize) {
  const uint8_t *selectedFont = FONT16;
  if (language == LANGUAGE_CHS) {
    if (fontsize == 16) selectedFont = FONT16_CHS;
    if (fontsize == 28) selectedFont = FONT28_CHS;
  } else {
    if (fontsize == 28) selectedFont = FONT28;
  }
  if (fontsize == 48) selectedFont = FONT48;
  tft.loadFont(selectedFont);
  uint16_t width = tft.textWidth(text);
  tft.unloadFont();
  return width;
}

void deepSleep() {
  analogWrite(SMETERPIN, 0);
  pinMode (STANDBYLED, OUTPUT);
  digitalWrite(STANDBYLED, LOW);
  MuteScreen(1);
  StoreFrequency();
  radio.power(1);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_34, LOW);
  esp_deep_sleep_start();
}

void UpdateFonts(byte mode) {
  switch (mode) {
    case 0:                                 // Use in radio mode
      RDSSprite.unloadFont();
      PSSprite.unloadFont();
      FullLineSprite.unloadFont();
      OneBigLineSprite.unloadFont();

      if (language == LANGUAGE_CHS) {
        RDSSprite.loadFont(FONT16_CHS);
        if (menu) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT28_CHS);
        FullLineSprite.loadFont(FONT16_CHS);
        OneBigLineSprite.loadFont(FONT28_CHS);
      } else {
        RDSSprite.loadFont(FONT16);
        if (menu) PSSprite.loadFont(FONT16); else PSSprite.loadFont(FONT28);
        FullLineSprite.loadFont(FONT16);
        OneBigLineSprite.loadFont(FONT28);
      }
      break;

    case 1:                                 // Unload all
      FullLineSprite.unloadFont();
      OneBigLineSprite.unloadFont();
      RDSSprite.unloadFont();
      PSSprite.unloadFont();
      break;
  }
}

void cancelDXScan() {
  speak("D X scan stopped");
  tunemode = scanmodeold;
  memorypos = memoryposold;
  scandxmode = false;
  if (scanmute) {
    radio.setUnMute();
    tft.drawBitmap(249, 4, Speaker, 28, 24, GreyoutColor);

    if (!flashing) {
      tft.fillRoundRect(2, 80, 40, 18, 2, SecondaryColor);
      tftPrint(ACENTER, "MEM", 22, 82, BackgroundColor, SecondaryColor, 16);
    }

    SQ = false;
    Squelchold = -2;
  }

  ShowTuneMode();
  ShowMemoryPos();
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("J0\n");
}

void endMenu() {
  CancelSetupMenu();
  EEPROM.writeByte(EE_BYTE_FREQ_KEYPAD, freqKeypadEnabled);
  radio.clearRDS(fullsearchrds);
  menu = false;
  menuopen = false;
  LowLevelInit = true;
  submenu = false;
  menuoption = ITEM1;
  menupage = INDEX;
  menuitem = 0;
  EEPROM.writeByte(EE_BYTE_VOLSET, VolSet);
  EEPROM.writeUInt(EE_UINT16_CONVERTERSET, ConverterSet);
  EEPROM.writeUInt(EE_UINT16_FMLOWEDGESET, LowEdgeSet);
  EEPROM.writeUInt(EE_UINT16_FMHIGHEDGESET, HighEdgeSet);
  EEPROM.writeByte(EE_BYTE_CONTRASTSET, ContrastSet);
  EEPROM.writeByte(EE_BYTE_STEREOLEVEL, StereoLevel);
  EEPROM.writeByte(EE_BYTE_BANDFM, bandFM);
  EEPROM.writeByte(EE_BYTE_BANDAM, bandAM);
  EEPROM.writeByte(EE_BYTE_HIGHCUTLEVEL, HighCutLevel);
  EEPROM.writeByte(EE_BYTE_HIGHCUTOFFSET, HighCutOffset);
  EEPROM.writeByte(EE_BYTE_LEVELOFFSET, LevelOffset);
  EEPROM.writeByte(EE_BYTE_RTBUFFER, radio.rds.rtbuffer);
  EEPROM.writeByte(EE_BYTE_EDGEBEEP, audiofeedback);
  EEPROM.writeByte(EE_BYTE_SOFTMUTEAM, softmuteam);
  EEPROM.writeByte(EE_BYTE_SOFTMUTEFM, softmutefm);
  EEPROM.writeByte(EE_BYTE_LANGUAGE, language);
  EEPROM.writeByte(EE_BYTE_SHOWRDSERRORS, showrdserrors);
  EEPROM.writeByte(EE_BYTE_LOWLEVELSET, LowLevelSet);
  EEPROM.writeByte(EE_BYTE_REGION, radio.rds.region);
  EEPROM.writeByte(EE_BYTE_RDS_UNDERSCORE, radio.underscore);
  EEPROM.writeByte(EE_BYTE_USBMODE, USBmode);
  EEPROM.writeByte(EE_BYTE_WIFI, wifi);
  EEPROM.writeByte(EE_BYTE_SUBNETCLIENT, subnetclient);
  EEPROM.writeByte(EE_BYTE_SHOWSWMIBAND, showSWMIBand);
  EEPROM.writeByte(EE_BYTE_RDS_FILTER, radio.rds.filter);
  EEPROM.writeByte(EE_BYTE_RDS_PIERRORS, radio.rds.pierrors);
  EEPROM.writeByte(EE_BYTE_USESQUELCH, usesquelch);
  EEPROM.writeByte(EE_BYTE_SHOWMODULATION, showmodulation);
  EEPROM.writeByte(EE_BYTE_AM_NB, amnb);
  EEPROM.writeByte(EE_BYTE_FM_NB, fmnb);
  EEPROM.writeByte(EE_BYTE_AUDIOMODE, audiomode);
  EEPROM.writeByte(EE_BYTE_TOUCH_ROTATING, touchrotating);
  EEPROM.writeUInt(EE_UINT16_LOWEDGEOIRTSET, LowEdgeOIRTSet);
  EEPROM.writeUInt(EE_UINT16_HIGHEDGEOIRTSET, HighEdgeOIRTSet);
  EEPROM.writeByte(EE_BYTE_HARDWARE_MODEL, hardwaremodel);
  EEPROM.writeByte(EE_BYTE_POWEROPTIONS, poweroptions);
  EEPROM.writeByte(EE_BYTE_CURRENTTHEME, CurrentTheme);
  EEPROM.writeByte(EE_BYTE_FMDEFAULTSTEPSIZE, fmdefaultstepsize);
  EEPROM.writeByte(EE_BYTE_SCREENSAVERSET, screensaverset);
  EEPROM.writeInt(EE_INT16_AMLEVELOFFSET, AMLevelOffset);
  EEPROM.writeByte(EE_BYTE_UNIT, unit);
  EEPROM.writeByte(EE_BYTE_AF, af);
  EEPROM.writeByte(EE_BYTE_STEREO, StereoToggle);
  EEPROM.writeByte(EE_BYTE_BATTERY_OPTIONS, batteryoptions);
  EEPROM.writeByte(EE_BYTE_AM_CO_DECT, amcodect);
  EEPROM.writeByte(EE_BYTE_AM_CO_DECT_COUNT, amcodectcount);
  EEPROM.writeByte(EE_BYTE_AM_RF_GAIN, amgain);
  EEPROM.writeByte(EE_BYTE_SORTAF, radio.rds.sortaf);
  EEPROM.writeByte(EE_BYTE_STATIONLISTID, stationlistid);
  EEPROM.writeByte(EE_BYTE_FM_DEEMPHASIS, fmdeemphasis);
  EEPROM.writeByte(EE_BYTE_FASTPS, radio.rds.fastps);
  EEPROM.writeByte(EE_BYTE_TOT, tot);
  EEPROM.writeByte(EE_BYTE_MWREGION, mwstepsize);
#ifdef HAS_AIR_BAND
  EEPROM.writeByte(EE_BYTE_AIRSTEPSIZE, airstepsize);
#endif
  EEPROM.writeByte(EE_BYTE_SPISPEED, spispeed);
  EEPROM.writeByte(EE_BYTE_AMSCANSENS, amscansens);
  EEPROM.writeByte(EE_BYTE_FMSCANSENS, fmscansens);
  EEPROM.writeByte(EE_BYTE_FREQFONT, freqfont);
  EEPROM.writeByte(EE_BYTE_SKIN, CurrentSkin);
  EEPROM.writeByte(EE_BYTE_XDRGTKMUTE, XDRGTKMuteScreen);
  EEPROM.writeByte(EE_BYTE_FMAGC, fmagc);
  EEPROM.writeByte(EE_BYTE_AMAGC, amagc);
  EEPROM.writeByte(EE_BYTE_FMSI, fmsi);
  EEPROM.writeByte(EE_BYTE_SCANSTART, scanstart);
  EEPROM.writeByte(EE_BYTE_SCANSTOP, scanstop);
  EEPROM.writeByte(EE_BYTE_SCANHOLD, scanhold);
  EEPROM.writeByte(EE_BYTE_SCANMEM, scanmem);
  EEPROM.writeByte(EE_BYTE_SCANCANCEL, scancancel);
  EEPROM.writeByte(EE_BYTE_SCANMUTE, scanmute);
  EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, autosquelch);
  EEPROM.writeByte(EE_BYTE_LONGBANDPRESS, longbandpress);
  EEPROM.writeByte(EE_BYTE_SHOWCLOCK, showclock);
  EEPROM.writeByte(EE_BYTE_SHOWLONGPS, showlongps);
  EEPROM.writeUInt(EE_UINT16_MEMSTARTFREQ, memstartfreq);
  EEPROM.writeUInt(EE_UINT16_MEMSTOPFREQ, memstopfreq);
  EEPROM.writeByte(EE_BYTE_MEMSTARTPOS, memstartpos);
  EEPROM.writeByte(EE_BYTE_MEMSTOPPOS, memstoppos);
  EEPROM.writeByte(EE_BYTE_MEMPIONLY, mempionly);
  EEPROM.writeByte(EE_BYTE_MEMDOUBLEPI, memdoublepi);
  EEPROM.writeByte(EE_BYTE_WAITONLYONSIGNAL, scanholdonsignal);
  EEPROM.writeByte(EE_BYTE_NTPOFFSET, NTPoffset);
  EEPROM.writeByte(EE_BYTE_NTPOFFSET_MIN, NTPoffsetmin);
  EEPROM.writeByte(EE_BYTE_AUTOLOG, autolog);
  EEPROM.writeByte(EE_BYTE_AUTODST, autoDST);
  EEPROM.writeByte(EE_BYTE_CLOCKAMPM, clockampm);
  EEPROM.writeUInt(EE_UINT16_PICTLOCK, radio.rds.PICTlock);
  EEPROM.commit();
  if (af == 2) radio.rds.afreg = true; else radio.rds.afreg = false;
  Serial.end();
  if (wifi) remoteip = IPAddress (WiFi.localIP()[0], WiFi.localIP()[1], WiFi.localIP()[2], subnetclient);
  if (USBmode) Serial.begin(19200); else Serial.begin(115200);

  leave = true;
  PSSprite.unloadFont();
  if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT28_CHS); else PSSprite.loadFont(FONT28);
  PSSprite.setTextDatum(TL_DATUM);
  BuildDisplay();
  SelectBand();
}

void startFMDXScan() {
  speak("Starting D X scan");
  screensavertimer = millis();
  initdxscan = true;
  scanholdflag = false;
  autologged = false;
  for (byte i = 0; i < 100; i++) {
    rabbitearspi[i] = 0;
    rabbitearstime[i][0] = 0;
  }

  if (menu) endMenu();
  if (afscreen || advancedRDS || rdsstatscreen) {
    BuildDisplay();
    freq_in = 0;
  }

  memoryposold = memorypos;
  if (memorypos > scanstop || memorypos < scanstart) memorypos = scanstart;
  scanmodeold = tunemode;

  if (scanmem) {
    tunemode = TUNE_MEM;
    if (band != presets[memorypos].band) {
      band = presets[memorypos].band;
      SelectBand();
    }
    DoMemoryPosTune();
  } else {
    tunemode = TUNE_MAN;
    if (band != presets[memorypos].band) {
      band = presets[memorypos].band;
      SelectBand();
    }
    TuneUp();
    ShowFreq(0);
  }
  if (scanmute) {
    radio.setMute();
    tft.drawBitmap(249, 4, Speaker, 28, 24, PrimaryColor);
    SQ = true;
    Squelchold = -2;
  }
  scantimer = millis();
  scandxmode = true;
  ShowTuneMode();
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("J1\n");
}

void rabbitearssend () {
  byte i = 0;
  bool hasreport = false;
  for (i = 0; i < 100; i++) {
    if (rabbitearspi[i]) {
      hasreport = true;
      break;
    }
  }
  if (!hasreport) return;
  if (WiFi.status() != WL_CONNECTED) return;
  WiFiClient RabbitearsClient;

  String json = String("{\"tuner_key\":\"");
  json += RabbitearsUser;
  json += String("\",\"password\":\"");
  json += RabbitearsPassword;
  json += String("\",");
  json += String("\"signal\":{");
  for (i = 0; i < 100; i++) {
    if (rabbitearspi[i]) {
      json += String("\"");
      json += String((i * 2 + 881) * 100000);
      json += String("\":{\"time\":\"");
      json += String(rabbitearstime[i]);
      json += String("\",\"pi_code\":");
      json += String(rabbitearspi[i]);
      json += String("},");
      rabbitearspi[i] = 0;
    }
  }
  json.remove(json.length() - 1); // remove trailing comma
  json += String("}}");
  if (RabbitearsClient.connect("rabbitears.info", 80)) {
    String payload = RabbitearsHeader + json.length() + "\r\n\r\n" + json;
    RabbitearsClient.print(payload);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    RabbitearsClient.clear();
#else
    RabbitearsClient.flush();  // core 2.x: flush() clears the receive buffer
#endif
    RabbitearsClient.stop();
  }
}

// SPI speed for the display as set in the menu: default, fixed or automatic per frequency.
void ApplySPISpeed() {
#ifdef DYNAMIC_SPI_SPEED
  if (spispeed == SPI_SPEED_DEFAULT) {
    tft.setSPISpeed(SPI_FREQUENCY / 1000000);
  } else if (spispeed == 7) {
    setAutoSpeedSPI();
  } else {
    tft.setSPISpeed(spispeed * 10);
  }
#endif
}

void setAutoSpeedSPI() {
#ifdef DYNAMIC_SPI_SPEED
  switch (frequency / 10) {
    case 875 ... 877: tft.setSPISpeed(28); break;
    case 878 ... 881: tft.setSPISpeed(24); break;
    case 882 ... 892: tft.setSPISpeed(42); break;
    case 893 ... 899: tft.setSPISpeed(31); break;
    case 900 ... 904: tft.setSPISpeed(12); break;
    case 905 ... 906: tft.setSPISpeed(16); break;
    case 907 ... 910: tft.setSPISpeed(11); break;
    case 911 ... 916: tft.setSPISpeed(15); break;
    case 917 ... 921: tft.setSPISpeed(24); break;
    case 922 ... 928: tft.setSPISpeed(13); break;
    case 929: tft.setSPISpeed(11); break;
    case 930 ... 932: tft.setSPISpeed(13); break;
    case 933 ... 939: tft.setSPISpeed(18); break;
    case 940 ... 941: tft.setSPISpeed(12); break;
    case 942: tft.setSPISpeed(17); break;
    case 943 ... 949: tft.setSPISpeed(15); break;
    case 950: tft.setSPISpeed(19); break;
    case 951: tft.setSPISpeed(15); break;
    case 952 ... 960: tft.setSPISpeed(22); break;
    case 961 ... 965: tft.setSPISpeed(15); break;
    case 966 ... 973: tft.setSPISpeed(22); break;
    case 974 ... 979: tft.setSPISpeed(17); break;
    case 980 ... 982: tft.setSPISpeed(20); break;
    case 983 ... 987: tft.setSPISpeed(18); break;
    case 988 ... 993: tft.setSPISpeed(11); break;
    case 994 ... 996: tft.setSPISpeed(18); break;
    case 997 ... 1005: tft.setSPISpeed(11); break;
    case 1006: tft.setSPISpeed(13); break;
    case 1007 ... 1011: tft.setSPISpeed(11); break;
    case 1012 ... 1016: tft.setSPISpeed(18); break;
    case 1017 ... 1026: tft.setSPISpeed(13); break;
    case 1027 ... 1035: tft.setSPISpeed(23); break;
    case 1036 ... 1038: tft.setSPISpeed(15); break;
    case 1039 ... 1042: tft.setSPISpeed(12); break;
    case 1043 ... 1047: tft.setSPISpeed(23); break;
    case 1048 ... 1050: tft.setSPISpeed(28); break;
    case 1051 ... 1062: tft.setSPISpeed(15); break;
    case 1063 ... 1068: tft.setSPISpeed(18); break;
    case 1069 ... 1074: tft.setSPISpeed(14); break;
    case 1075: tft.setSPISpeed(17); break;
    case 1076 ... 1080: tft.setSPISpeed(15); break;
    default: tft.setSPISpeed(30); break;
  }
#endif
}

uint8_t doAutoMemory(uint16_t startfreq, uint16_t stopfreq, uint8_t startmem, uint8_t stopmem, bool rdsonly, uint8_t doublepi) {
  uint8_t error = 0;
  uint8_t counter = 0;
  uint8_t rangestart = startmem;
  uint16_t _current = frequency;
  uint16_t totalIterations = (stopfreq - startfreq) + 1;
  uint16_t currentIteration = 0;
  uint8_t percent = 0;
  uint8_t percentold = 0;
  bool stopScanning = false;
  bool dostore = false;

  radio.setMute();
  radio.power(0);
  band = BAND_FM;
  tunemode = TUNE_MAN;

  tft.drawRect(59, 109, 202, 8, FrameColor);
  tft.fillRect(60, 110, 200, 6, GreyoutColor);
  tftPrint(ARIGHT, textUI(272), 120, 155, ActiveColor, ActiveColorSmooth, 16);

  for (frequency = startfreq * 10; frequency <= stopfreq * 10; frequency += 10) {
    if (stopScanning) {
      break;
    }

    currentIteration++;
    percent = (currentIteration * 100) / totalIterations;

    radio.SetFreq(frequency);
    radio.clearRDS(fullsearchrds);
    delay(50);
    radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
    if ((USN < fmscansens * 30) && (WAM < 230) && (OStatus < 80 && OStatus > -80)) {
      for (byte y = 0; y < 20; y++) {
        delay(50);
        radio.readRDS(showrdserrors);
      }

      dostore = true;
      if (doublepi != 0) {
        for (byte x = (doublepi == 1 ? rangestart : 0); x <= (doublepi == 1 ? stopmem : EE_PRESETS_CNT - 1); x++) {
          if (presets[x].RDSPI[0] != '\0') {
            bool allMatch = true;

            for (byte i = 0; i < 4; i++) {
              if (presets[x].RDSPI[i] != radio.rds.picode[i]) {
                allMatch = false;
                break;
              }
            }

            if (allMatch) {
              dostore = false;
              break;
            }
          }
        }
      }

      if (((rdsonly && radio.rds.hasRDS) || !rdsonly) && dostore) {
        StoreMemoryPos(startmem);
        counter ++;
        startmem++;
        if (startmem > stopmem) {
          error = 1;
          stopScanning = true;
          break;
        }
        dostore = false;
      }
    }

    if (percent != percentold) {
      switch (CurrentTheme) {
        case 7:
          SignalSprite.pushImage(-107, -95, 292, 170, popupbackground_wo);
          SquelchSprite.pushImage(-177, -135, 292, 170, popupbackground_wo);
          break;

        default:
          SignalSprite.pushImage(-107, -95, 292, 170, popupbackground);
          SquelchSprite.pushImage(-177, -135, 292, 170, popupbackground);
          break;
      }

      SignalSprite.setTextColor(SecondaryColor, SecondaryColorSmooth, false);
      SignalSprite.setTextDatum(TC_DATUM);
      SignalSprite.loadFont(FONT28);
      SignalSprite.drawString(String(percent) + "%", 40, 0);
      SignalSprite.unloadFont();
      SignalSprite.pushSprite(120, 125);

      if (language == LANGUAGE_CHS) SquelchSprite.loadFont(FONT16_CHS); else SquelchSprite.loadFont(FONT16);
      SquelchSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
      SquelchSprite.drawString(String(counter), 0, 0);
      SquelchSprite.pushSprite(200, 155);

      tft.fillRect(60, 110, 2 * percent, 6, BarInsignificantColor);

      percentold = percent;
    }
    if (digitalRead(MODEBUTTON) == LOW) {
      while (digitalRead(MODEBUTTON)) delay(50);
      error = 2;
      stopScanning = true;
      break;
    }
  }

  frequency = _current;
  radio.SetFreq(frequency);
  radio.clearRDS(fullsearchrds);
  radio.setUnMute();
  SQ = false;

  return error;
}

// Morse mode: the frequency in morse. FM and OIRT as digits without the point (985 is
// 98.5), with the full 10 kHz value when it does not end on a zero; AM in kHz. Memory
// tuning puts the preset number first, a band change the band letter.
void MorseFrequency(bool withBand) {
  if (audiofeedback != AUDIO_MORSE) return;
  String text;
  if (withBand) {
    static const char letters[] = "OF LMSA";  // in the order of the band enum
    text = String(letters[band]) + " ";
  }
  if (tunemode == TUNE_MEM && !memorystore) text += String(memorypos + 1) + " ";
  if (band == BAND_FM) text += frequency % 10 ? String(frequency) : String(frequency / 10);
  else if (band == BAND_OIRT) text += frequency_OIRT % 10 ? String(frequency_OIRT) : String(frequency_OIRT / 10);
  else text += String(frequency_AM);
  morseSend(text);
}

void doBandToggle() {
  if (tunemode != TUNE_MEM) {
    ToggleBand(band);
    radio.clearRDS(fullsearchrds);
    StoreFrequency();
    SelectBand();
#ifdef SPEECH_AIR_EXPERIMENT
    if (airMode) airApply(); else if (band == BAND_FM && StereoToggle) radio.setMono(false);
#endif
    cuePosition(band < BAND_GAP ? band : band - 1, 6);  // OIRT, FM, LW, MW, SW, AIR
    MorseFrequency(true);
    if (XDRGTKUSB || XDRGTKTCP) {
      if (band == BAND_FM) DataPrint("M0\nT" + String(frequency * 10) + "\n");
      else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10) + "\n");
      else DataPrint("M1\nT" + String(frequency_AM) + "\n");
    }
  } else {
    scanmodeold = tunemode;
    startFMDXScan();
    return;
  }
  screensavertimer = millis();
}

void StoreMemoryPos(uint8_t _pos) {
  EEPROM.writeByte(_pos + EE_PRESETS_BAND_START, band);
  EEPROM.writeByte(_pos + EE_PRESET_BW_START, BWset);
  EEPROM.writeByte(_pos + EE_PRESET_MS_START, StereoToggle);
  if (band == BAND_FM) {//todo air
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency);
  } else if (band == BAND_OIRT) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_OIRT);
  } else if (band == BAND_LW) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_LW);
  } else if (band == BAND_MW) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_MW);
  } else {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_SW);
  }

  presets[_pos].band = band;
  presets[_pos].bw = BWset;
  presets[_pos].ms = StereoToggle;

  String stationName = radio.rds.stationName;
  char stationNameCharArray[10];
  char picodeArray[7];
  stationName.toCharArray(stationNameCharArray, sizeof(stationNameCharArray));
  memcpy(picodeArray, radio.rds.picode, sizeof(picodeArray));

  for (int y = 0; y < 9; y++) {
    presets[_pos].RDSPS[y] = (y < strlen(stationNameCharArray)) ? stationNameCharArray[y] : '\0';
    EEPROM.writeByte((_pos * 9) + y + EE_PRESETS_RDSPS_START, presets[_pos].RDSPS[y]);
  }

  for (int y = 0; y < 5; y++) {
    presets[_pos].RDSPI[y] = (y < sizeof(picodeArray)) ? picodeArray[y] : '\0';
    EEPROM.writeByte((_pos * 5) + y + EE_PRESETS_RDSPI_START, presets[_pos].RDSPI[y]);
  }

  EEPROM.commit();

  if (band == BAND_FM) {//todo air
    presets[_pos].frequency = frequency;
  } else if (band == BAND_OIRT) {
    presets[_pos].frequency = frequency_OIRT;
  } else if (band == BAND_LW) {
    presets[_pos].frequency = frequency_LW;
  } else if (band == BAND_MW) {
    presets[_pos].frequency = frequency_MW;
  } else {
    presets[_pos].frequency = frequency_SW;
  }
}

void ClearMemoryRange(uint8_t start, uint8_t stop) {
  for (uint8_t pos = start; pos <= stop; pos++) {
    EEPROM.writeByte(pos + EE_PRESETS_BAND_START, BAND_FM);
    EEPROM.writeUInt((pos * 4) + EE_PRESETS_FREQUENCY_START, EE_PRESETS_FREQUENCY);
    EEPROM.writeByte(pos + EE_PRESET_BW_START, 0);
    EEPROM.writeByte(pos + EE_PRESET_MS_START, 1);

    for (int y = 0; y < 9; y++) {
      EEPROM.writeByte((pos * 9) + y + EE_PRESETS_RDSPS_START, '\0');
      presets[pos].RDSPS[y] = '\0';
    }

    for (int y = 0; y < 5; y++) {
      EEPROM.writeByte((pos * 5) + y + EE_PRESETS_RDSPI_START, '\0');
      presets[pos].RDSPI[y] = '\0';
    }

    EEPROM.commit();
    presets[pos].band = BAND_FM;
    presets[pos].frequency = EE_PRESETS_FREQUENCY;
  }
}

void Touch_IRQ_Handler() {
  touch_detect = true;
}

byte numval[16] = {
  2, 3, 127, 5, 6, 0, 9, 13, 8, 7, 4, 1, 0, 0, 0, 0
};

int GetNum(void) {
  // DP-666 keypad on a PCA9555: 12 keys on P0..P11, active low. P2 is skipped (it
  // opened the menu spontaneously), P12..P15 are not connected and never count.
  const uint16_t usable = 0x0FFB;
  static int heldNum = -1;
  static bool firstRead = true;
  static uint16_t stuckMask = 0;          // pins ignored until seen high again
  static uint16_t lastLow = 0;            // previous sample, for confirmation
  static unsigned long lowSince[16];      // when each pin went low, 0 = high

  Wire.beginTransmission(0x20);
  Wire.write(0x00);
  Wire.endTransmission();
  Wire.requestFrom(0x20, 2);
  if (Wire.available() != 2) {
    while (Wire.available()) Wire.read();
    return -1;
  }
  uint16_t raw = Wire.read() & 0xFF;
  raw |= (Wire.read() & 0xFF) << 8;
  uint16_t low = (~raw) & usable;         // pressed pins
#ifdef SPEECH_ENGLISH_ONLY
  {
    // Speech build: DX (P2) reads the screen. It was left out because it opened the menu by itself, so it
    // counts here only after three steady low samples (75 ms).
    // DX: a short press (75 ms - 0.6 s, given on release) = 127, a long press (0.6 s) = 126 "where am I".
    static byte dxLow = 0;
    static bool dxLong = false;
    if (!(raw & 0x0004)) {
      if (dxLow < 255) dxLow++;
      if (dxLow == 24 && !dxLong) { dxLong = true; keypadtimer = millis(); return 126; }
    } else {
      byte held = dxLow;
      bool wasLong = dxLong;
      dxLow = 0; dxLong = false;
      if (held >= 3 && held < 24 && !wasLong) { keypadtimer = millis(); return 127; }
    }
  }
#endif

  if (firstRead) {
    // A pin that is already low at boot is not a key press; ignore it until it releases.
    firstRead = false;
    stuckMask = low;
    lastLow = low;
    return -1;
  }

  unsigned long now = millis();
  if (now == 0) now = 1;
  for (byte b = 0; b < 16; b++) {
    uint16_t bit = 1 << b;
    if (!(usable & bit)) continue;
    if (low & bit) {
      if (lowSince[b] == 0) lowSince[b] = now;
      else if (now - lowSince[b] > 2000) stuckMask |= bit;   // held or stuck: stop counting it
    } else {
      lowSince[b] = 0;
      stuckMask &= ~bit;                                      // released: usable again
    }
  }

  uint16_t pressed = low & ~stuckMask;

  // Accept a state only when two consecutive samples agree (glitch filter, 25 ms poll).
  if (pressed != lastLow) {
    lastLow = pressed;
    return -1;
  }

  byte cnt = 0;
  byte key = 0;
  for (byte b = 0; b < 12; b++) {
    if (pressed & (1 << b)) {
      cnt++;
      key = b;
    }
  }

#ifdef SPEECH_ENGLISH_ONLY
  // Speech build: a short press is given on release, a long press (0.6 s) as 200 + the key value, once.
  static unsigned long heldSince = 0;
  static bool longSent = false;
  if (cnt == 1) {
    if (heldNum == -1) { heldNum = numval[key]; heldSince = now; longSent = false; }
    else if (!longSent && now - heldSince >= 600) { longSent = true; keypadtimer = millis(); return 200 + heldNum; }
  } else if (cnt == 0 && heldNum != -1) {
    int k = heldNum;
    heldNum = -1;
    if (!longSent) { keypadtimer = millis(); return k; }
  }
  return -1;
#else
  if (cnt == 1) {
    if (heldNum == -1) {
      heldNum = numval[key];
      keypadtimer = millis();
      return heldNum;
    }
  } else if (cnt == 0) {
    heldNum = -1;
  }

  return -1;
#endif
}

void ShowNum(int val, int color, int colorSmooth) {
  switch (freqfont) {
    case 1: FrequencySprite.loadFont(FREQFONT1); break;
    case 2: FrequencySprite.loadFont(FREQFONT2); break;
    case 3: FrequencySprite.loadFont(FREQFONT3); break;
    case 4: FrequencySprite.loadFont(FREQFONT4); break;
    default: FrequencySprite.loadFont(FREQFONT0); break;
  }

  FrequencySprite.setTextDatum(TR_DATUM);

  FrequencySprite.fillSprite(BackgroundColor);
  FrequencySprite.setTextColor((color == -1 ? SecondaryColor : color), (colorSmooth == -1 ? SecondaryColorSmooth : colorSmooth), false);
  FrequencySprite.drawString(String(val) + " ", 218, -6);
  FrequencySprite.pushSprite(46, 46);

  FrequencySprite.unloadFont();
}

byte FindBandMatches(int temp, byte* outBands, int* outFreqs) {
  if (temp <= 0 || temp > 99999) return 0;  // nothing sensible beyond five digits
  byte candidates[5] = { BAND_FM, BAND_OIRT, BAND_LW, BAND_MW, BAND_SW };
  byte count = 0;

  for (byte i = 0; i < 5; i++) {
    byte b = candidates[i];
    int t = temp;
    unsigned int lo, hi;
    switch (b) {
      case BAND_FM:   lo = LowEdgeSet * 10;  hi = HighEdgeSet * 10;  break;
      case BAND_OIRT: lo = LowEdgeOIRTSet;   hi = HighEdgeOIRTSet;   break;
      case BAND_LW:   lo = LWLowEdgeSet;     hi = LWHighEdgeSet;     break;
      case BAND_MW:   lo = MWLowEdgeSet;     hi = MWHighEdgeSet;     break;
      default:        lo = SWLowEdgeSet;     hi = SWHighEdgeSet;     break;
    }
    while (t < lo) t = t * 10;
    if (t <= hi) {
      outBands[count] = b;
      outFreqs[count] = t;
      count++;
    }
  }
  return count;
}

void ApplyBandMatch(byte b, int freq) {
  if (band != b) {
    band = b;
    SelectBand();
  }
  switch (b) {
    case BAND_FM:
      frequency = freq;
      radio.SetFreq(frequency);
      break;
    case BAND_OIRT:
      frequency_OIRT = freq;
      radio.SetFreq(frequency_OIRT);
      break;
    case BAND_LW:
      frequency_AM = freq;
      frequency_LW = freq;
      radio.SetFreqAM(frequency_AM);
      break;
    case BAND_MW:
      frequency_AM = freq;
      frequency_MW = freq;
      radio.SetFreqAM(frequency_AM);
      break;
    case BAND_SW:
      frequency_AM = freq;
      frequency_SW = freq;
      radio.SetFreqAM(frequency_AM);
      break;
  }
  radio.clearRDS(fullsearchrds);
  if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
  if (RDSSPYTCP) RemoteClient.print("G:\r\nRESET-------\r\n\r\n");
}

// Returns 0 = rejected, 1 = applied, 2 = band picker popup opened for an ambiguous entry.
// ---- speech for frequency entry ----------------------------------------------------------------------------------
static String speechBandMatchText(byte b, int f) {     // a FindBandMatches result, as the voice says it
  if (b == BAND_FM || b == BAND_OIRT) {
    String dec = String(f % 100 + 100).substring(1);
    if (dec.endsWith("0")) dec.remove(1);
    return String(speechBandName(b)) + ", " + String(f / 100) + (dec == "0" ? "" : "." + dec) + " megahertz";
  }
  return String(speechBandName(b)) + ", " + String(f) + " kilohertz";
}
static String speechDigits(int v) { return v ? speechSpell(String(v).c_str()) : String("empty"); }
// Keypad screen: the digits, and what they would tune in the chosen band.
static String speechFreqInputText() {
  String t = speechDigits(freq_in);
  if (!freq_in) return t;
  byte bands[5]; int freqs[5];
  byte n = FindBandMatches(freq_in, bands, freqs);
  for (byte i = 0; i < n; i++) if (bands[i] == freqInputBand) return t + ", " + speechBandMatchText(bands[i], freqs[i]);
  return t + ", not valid in " + speechBandName(freqInputBand);
}
static String speechFreqInputControl(byte focus) {
  if (focus < 5) return String(speechBandName(freqInputBands[focus])) + (freqInputBands[focus] == freqInputBand ? ", selected" : "");
  const char *k = freqInputKeys[focus - 5];
  if (!strcmp(k, "X")) return "Close";
  if (!strcmp(k, "C")) return "Clear";
  if (!strcmp(k, "<-")) return "Delete";
  return k;
}

int TuneFreq(int temp) {
  aftest = true;
  aftimer = millis();

  byte matchBands[5];
  int matchFreqs[5];
  byte count = FindBandMatches(temp, matchBands, matchFreqs);

  if (count == 0) {
    if (audiofeedback) EdgeBeeper();
    radio.clearRDS(fullsearchrds);
    if (RDSSPYUSB) Serial.print("G:\r\nRESET-------\r\n\r\n");
    if (RDSSPYTCP) RemoteClient.print("G:\r\nRESET-------\r\n\r\n");
    return 0;
  }

  if (count == 1) {
    ApplyBandMatch(matchBands[0], matchFreqs[0]);
    return 1;
  }

  // Valid in more than one band: popup with the concrete choices, e.g. FM 96.80 MHz
  // or SW 9680 kHz. The touch entry screen has its own band buttons instead.
  freqPickerCount = count;
  for (byte i = 0; i < count; i++) {
    freqPickerBands[i] = matchBands[i];
    freqPickerFreqs[i] = matchFreqs[i];
  }
  freqPickerSel = 0;
  freqBandPicker = true;
  BuildFreqBandPicker();
  speak("Choose band, " + speechBandMatchText(freqPickerBands[0], freqPickerFreqs[0]) + ", 1 of " + String(count));
  return 2;
}

void OpenFreqInput(int value) {
  cueOpen();
  tottimer = millis();
  screensavertimer = millis();
  freq_in = value;
  freqInputBand = band;
#ifdef HAS_AIR_BAND
  if (band == BAND_AIR) freqInputBand = BAND_SW;
#endif
  freqKeyFocus = 20;  // OK
  rotary = 0;
  rotarycounter = 0;
  touchrepeat = false;
  freqkeypadtune = true;
  BuildFreqKeypad();
  speak("Frequency entry, " + String(speechBandName(freqInputBand)) + ", " + speechFreqInputText() + ", on OK");
}

// Leaves direct frequency entry and goes back to the normal screen. Used by MODE,
// the X key and a confirmed entry, so every path clears the same state.
void CancelFreqEntry() {
  freqBandPicker = false;
  freqkeypadtune = false;
  freq_in = 0;
  rotary = 0;
  rotarycounter = 0;
  touchrepeat = false;
  screensavertimer = millis();
  tottimer = millis();
  BuildDisplay();
  SelectBand();
}

// Moves the highlight on the frequency band picker. Sets without a touch
// screen have no other way to pick a row. The dir flag means the same thing
// as in MenuUpDown, so the knob turns the same way on both screens.
void FreqPickerMove(bool dir) {
  rotary = 0;
  if (freqPickerCount == 0) return;

  bool forward = (hardwaremodel == BASE_ILI9341) ? dir : !dir;
  if (forward) {
    freqPickerSel++;
    if (freqPickerSel >= freqPickerCount) freqPickerSel = 0;
  } else {
    if (freqPickerSel == 0) freqPickerSel = freqPickerCount - 1; else freqPickerSel--;
  }

  // Only the rows change, so redraw them and leave the background image alone.
  // Same as doBWtuneUp using showBWSelector instead of BuildBWSelector.
  showFreqBandPicker();
  cuePosition(freqPickerSel, freqPickerCount);
  speak(speechBandMatchText(freqPickerBands[freqPickerSel], freqPickerFreqs[freqPickerSel]));
}

// Tunes the highlighted row and leaves the picker. Touch uses this too, after
// setting freqPickerSel to the row that was tapped.
void FreqPickerConfirm() {
  if (freqPickerSel >= freqPickerCount) freqPickerSel = 0;
  cueConfirm();
  ApplyBandMatch(freqPickerBands[freqPickerSel], freqPickerFreqs[freqPickerSel]);
  freqBandPicker = false;
  freqkeypadtune = false;
  freq_in = 0;
  BuildDisplay();
  SelectBand();
}

void FreqKeypadConfirm() {
  byte bands[5];
  int freqs[5];
  byte count = FindBandMatches(freq_in, bands, freqs);
  for (byte i = 0; i < count; i++) {
    if (bands[i] != freqInputBand) continue;
    aftest = true;
    aftimer = millis();
    cueConfirm();
    ApplyBandMatch(bands[i], freqs[i]);
    memtune = false;
    CancelFreqEntry();
    store = true;
    if (XDRGTKUSB || XDRGTKTCP) {
      if (band == BAND_FM) DataPrint("M0\nT" + String(frequency * 10) + "\n");
      else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10) + "\n");
      else DataPrint("M1\nT" + String(frequency_AM) + "\n");
    }
    return;
  }
  // Invalid or empty input stays editable, without changing the tuner.
  showFreqInputStatus();
  tft.drawRect(4, 30, 312, 34, SignificantColor);
  cueError();
  speak("Not valid, " + speechFreqInputText());
}

// DP-666 key while the entry screen is open.
void FreqInputNumber(int num) {
  tottimer = millis();
  screensavertimer = millis();
  if (num >= 0 && num <= 9) {
    if (freq_in < 10000) freq_in = freq_in * 10 + num;
    showFreqInputStatus();
    cueDigit(num);
    speak(speechFreqInputText());
  } else if (num == 13) {
    FreqKeypadConfirm();
  }
}

void FreqInputBackspace() {
  freq_in /= 10;
  showFreqInputStatus();
  cueBack();
  speak("Deleted, " + speechFreqInputText());
}

// Activates a control: 0..4 band buttons, 5..20 keypad cells (7 and 11 are empty).
void FreqInputAction(byte focus) {
  tottimer = millis();
  screensavertimer = millis();
  if (focus < 5) {
    freqInputBand = freqInputBands[focus];
    showFreqInputStatus();
    cuePosition(focus, 5);
    speak(String(speechBandName(freqInputBand)) + ", " + speechFreqInputText());
    return;
  }
  switch (focus - 5) {
    case 0: case 1: case 2: FreqInputNumber(focus - 4); break;
    case 4: case 5: case 6: FreqInputNumber(focus - 5); break;
    case 8: case 9: case 10: FreqInputNumber(focus - 6); break;
    case 3: cueBack(); CancelFreqEntry(); break;
    case 12: freq_in = 0; showFreqInputStatus(); cueBack(); speak("Cleared"); break;
    case 13: FreqInputNumber(0); break;
    case 14: FreqInputBackspace(); break;
    case 15: FreqKeypadConfirm(); break;
  }
}

// Rotary encoder moves the focus; same direction rule as MenuUpDown.
void FreqInputMove(bool dir) {
  rotary = 0;
  bool forward = (hardwaremodel == BASE_ILI9341) ? dir : !dir;
  int step = forward ? 1 : 20;
  byte previous = freqKeyFocus;
  do {
    freqKeyFocus = (freqKeyFocus + step) % 21;
  } while (!FreqInputControlVisible(freqKeyFocus));
  // Only the two affected controls change, so leave the rest of the screen alone.
  drawFreqInputControl(previous);
  drawFreqInputControl(freqKeyFocus);
  cuePosition(freqKeyFocus, 21);
  speak(speechFreqInputControl(freqKeyFocus));
}

// BAND button steps through the band buttons.
void FreqInputCycleBand() {
  cueValue(true);
  byte i = 0;
  while (i < 5 && freqInputBands[i] != freqInputBand) i++;
  freqInputBand = freqInputBands[(i + 1) % 5];
  showFreqInputStatus();
  speak(String(speechBandName(freqInputBand)) + ", " + speechFreqInputText());
}

void NumpadProcess(int num) {
  if (scandxmode) {
    if (num == 127) {
      ShowFreq(5);
      ShowFreq(0);
    }
  } else if (tunemode == TUNE_MEM) {
    if (num == 127) {
      freq_in = 0;
      menuoption = ITEM1;
      menupage = DXMODE;
      menuitem = 0;
#ifdef DYNAMIC_SPI_SPEED
      if (spispeed == 7) tft.setSPISpeed(40);
#endif
      submenu = true;
      menu = true;
      PSSprite.unloadFont();
      if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT16);
      BuildMenu();
      cueOpen();
    } else if (num == 13) {
      if (freq_in > 0 && freq_in <= EE_PRESETS_CNT) {
        byte oldmemorypos = memorypos;
        memorypos = freq_in - 1;
        if (memorystore) {
          memorystore = false;
          StoreMemoryPos(memorypos);
          cueConfirm();
          ShowTuneMode();
          if (memoryposstatus == MEM_DARK || memoryposstatus == MEM_EXIST) memoryposstatus = MEM_NORMAL;
          ShowFreq(0);
          ShowMemoryPos();
        } else if (IsStationEmpty()) {
          // Flash red and revert
          switch (freqfont) {
            case 1: FrequencySprite.loadFont(FREQFONT1); break;
            case 2: FrequencySprite.loadFont(FREQFONT2); break;
            case 3: FrequencySprite.loadFont(FREQFONT3); break;
            case 4: FrequencySprite.loadFont(FREQFONT4); break;
            default: FrequencySprite.loadFont(FREQFONT0); break;
          }
          FrequencySprite.setTextDatum(TR_DATUM);
          FrequencySprite.fillSprite(BackgroundColor);
          FrequencySprite.setTextColor(SignificantColor, SignificantColorSmooth, false);
          FrequencySprite.drawString(String(freq_in) + " ", 218, -6);
          FrequencySprite.pushSprite(46, 46);
          FrequencySprite.unloadFont();
          speak("Memory " + String(freq_in) + ", empty");
          cueError();
          delay(500);
          memorypos = oldmemorypos;
          ShowFreq(0);
          ShowMemoryPos();
        } else {
          memoryposprevious = oldmemorypos;
          DoMemoryPosTune();
          ShowMemoryPos();
          cueConfirm();
          store = true;
        }
      } else {
        ShowFreq(0);
      }
      freq_in = 0;
    } else if (num == 0 && freq_in == 0 && !memorystore) {
      byte oldmemorypos = memorypos;
      memorypos = memoryposprevious;
      if (!IsStationEmpty()) {
        memoryposprevious = oldmemorypos;
        DoMemoryPosTune();
        ShowMemoryPos();
        cueConfirm();
        store = true;
      } else {
        memorypos = oldmemorypos;
      }
    } else {
      if (freq_in / 100 == 0) {
        int temp = freq_in * 10 + num;
        if (temp <= EE_PRESETS_CNT) freq_in = temp;
      }
      ShowNum(freq_in);
      cueDigit(num);
      speak("Memory " + String(freq_in));
    }
  } else {
    if (num == 127) {
      freq_in = 0;
      menuoption = ITEM1;
      menupage = DXMODE;
      menuitem = 0;
#ifdef DYNAMIC_SPI_SPEED
      if (spispeed == 7) tft.setSPISpeed(40);
#endif
      submenu = true;
      menu = true;
      PSSprite.unloadFont();
      if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT16);
      BuildMenu();
      cueOpen();
    } else if (num == 13) {
      if (freq_in != 0) {
        int result = TuneFreq(freq_in);
        if (result == 1) {
          if (XDRGTKUSB || XDRGTKTCP) {
            if (band == BAND_FM) DataPrint("M0\nT" + String(frequency * 10) + "\n"); else if (band == BAND_OIRT) DataPrint("M0\nT" + String(frequency_OIRT * 10) + "\n"); else DataPrint("M1\nT" + String(frequency_AM) + "\n");
          }
          if (!memorystore) {
            if (!memtune) radio.clearRDS(fullsearchrds);
            memtune = false;
            ShowFreq(0);
            store = true;
          }
        } else if (result == 0) {
          speak("Not valid, " + speechDigits(freq_in));
          ShowNum(freq_in);
          FrequencySprite.loadFont(freqfont == 1 ? FREQFONT1 : freqfont == 2 ? FREQFONT2 : freqfont == 3 ? FREQFONT3 : freqfont == 4 ? FREQFONT4 : FREQFONT0);
          FrequencySprite.setTextDatum(TR_DATUM);
          FrequencySprite.fillSprite(BackgroundColor);
          FrequencySprite.setTextColor(SignificantColor, SignificantColorSmooth, false);
          FrequencySprite.drawString(String(freq_in) + " ", 218, -6);
          FrequencySprite.pushSprite(46, 46);
          FrequencySprite.unloadFont();
          cueError();
          delay(1000);
          ShowFreq(0);
        }
      } else {
        ShowFreq(0);
      }
      if (!freqkeypadtune && !freqBandPicker) freq_in = 0;
    } else {
      if (freq_in / 10000 == 0) {
        freq_in = freq_in * 10 + num;
      }
      ShowNum(freq_in);
      cueDigit(num);
      speak(speechDigits(freq_in));
    }
  }
}

void toggleiMSEQ() {
  if (band < BAND_GAP) {
    if (iMSEQ == 0) iMSEQ = 1;

    if (iMSEQ == 4) {
      iMSset = 0;
      EQset = 0;
      updateiMS();
      updateEQ();
      iMSEQ = 0;
    }
    if (iMSEQ == 3) {
      iMSset = 1;
      EQset = 0;
      updateiMS();
      updateEQ();
      iMSEQ = 4;
    }
    if (iMSEQ == 2) {
      iMSset = 0;
      EQset = 1;
      updateiMS();
      updateEQ();
      iMSEQ = 3;
    }
    if (iMSEQ == 1) {
      iMSset = 1;
      EQset = 1;
      updateiMS();
      updateEQ();
      iMSEQ = 2;
    }
    EEPROM.writeByte(EE_BYTE_IMSSET, iMSset);
    EEPROM.writeByte(EE_BYTE_EQSET, EQset);
    EEPROM.commit();
    cueValue(true);
    if (XDRGTKUSB || XDRGTKTCP) DataPrint("G" + String(!EQset) + String(!iMSset) + "\n");
  }
}

void doLog() {
  if (!autologged && RDSstatus && radio.rds.correctPI != 0) {
    if (autolog) {
      switch (addRowToCSV()) {
        case 0: ShowFreq(2); break;
        case 1: ShowFreq(3); break;
        case 2: ShowFreq(4); break;
      }

      delay(200);
      ShowFreq(0);
    }
    autologged = true;
  }
}

HSV RGB565toHSV(uint16_t color) {
  uint8_t r = ((color >> 11) & 0x1F) * 8;  // Convert 5-bit to 8-bit
  uint8_t g = ((color >> 5) & 0x3F) * 4;   // Convert 6-bit to 8-bit
  uint8_t b = (color & 0x1F) * 8;          // Convert 5-bit to 8-bit

  float rf = r / 255.0, gf = g / 255.0, bf = b / 255.0;
  float maxVal = max(rf, max(gf, bf));
  float minVal = min(rf, min(gf, bf));
  float delta = maxVal - minVal;

  HSV hsv;
  hsv.v = maxVal;

  if (delta < 0.0001) {
    hsv.h = 0;
    hsv.s = 0;
  } else {
    hsv.s = delta / maxVal;

    if (maxVal == rf)
      hsv.h = fmod(((gf - bf) / delta), 6.0);
    else if (maxVal == gf)
      hsv.h = ((bf - rf) / delta) + 2.0;
    else
      hsv.h = ((rf - gf) / delta) + 4.0;

    hsv.h *= 60.0;
    if (hsv.h < 0)
      hsv.h += 360.0;
  }
  return hsv;
}

uint16_t HSVtoRGB565(float h, float s, float v) {
  float c = v * s;
  float x = c * (1 - fabs(fmod(h / 60.0, 2) - 1));
  float m = v - c;

  float rf, gf, bf;
  if (h < 60) {
    rf = c, gf = x, bf = 0;
  } else if (h < 120) {
    rf = x, gf = c, bf = 0;
  } else if (h < 180) {
    rf = 0, gf = c, bf = x;
  } else if (h < 240) {
    rf = 0, gf = x, bf = c;
  } else if (h < 300) {
    rf = x, gf = 0, bf = c;
  } else {
    rf = c, gf = 0, bf = x;
  }

  uint8_t r = (rf + m) * 255;
  uint8_t g = (gf + m) * 255;
  uint8_t b = (bf + m) * 255;

  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

const char* textUI(uint16_t number) {
  if (number >= language_entrynumber) {
    return "Overflow";
  } else {
    return (const char*)pgm_read_ptr(&(myLanguage[language][number]));
  }
}

void WaitSetupControlsReleased() {
  while (digitalRead(ROTARY_BUTTON) == LOW || digitalRead(BWBUTTON) == LOW ||
         digitalRead(MODEBUTTON) == LOW || digitalRead(BANDBUTTON) == LOW) delay(10);
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    while (tft.getTouchRawZ() > 100) delay(10);
  }
  rotary = 0;
  rotarycounter = 0;
}

void RunTouchCalibration() {
  if (hardwaremodel != PORTABLE_TOUCH_ILI9341) return;
  SetupPrompt(348);
  WaitSetupControlsReleased();
  DrawTouchCalibrationScreen();
  tft.calibrateTouch(TouchCalData, PrimaryColor, BackgroundColor, 30);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH1, TouchCalData[0]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH2, TouchCalData[1]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH3, TouchCalData[2]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH4, TouchCalData[3]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH5, TouchCalData[4]);
  EEPROM.commit();
  tft.setTouch(TouchCalData);
  WaitSetupControlsReleased();
  screensavertimer = millis();
  tottimer = millis();
}

// Rotation and colour order of the panel. Standard panels are BGR and landscape at
// rotation 3 / 1; the ARS panel is RGB and landscape at rotation 0 / 2. The colour
// order is written explicitly, so the build-time TFT_RGB_ORDER no longer matters.
void SetDisplayRotation() {
  byte r = arsdisplay ? (displayflip ? 2 : 0) : (displayflip ? 1 : 3);
  tft.setRotation(r);
  static const uint8_t madctl[4] = {TFT_MAD_MX, TFT_MAD_MV, TFT_MAD_MY, TFT_MAD_MX | TFT_MAD_MY | TFT_MAD_MV};
  tft.writecommand(TFT_MADCTL);
  tft.writedata(madctl[r] | (arsdisplay ? TFT_MAD_RGB : TFT_MAD_BGR));
}

void ApplyArsDisplay(bool ars) {
  arsdisplay = ars;
  EEPROM.writeByte(EE_BYTE_ARS_DISPLAY, arsdisplay);
  EEPROM.commit();
  tft.setPanelSize(arsdisplay ? 320 : 240, arsdisplay ? 240 : 320);
  SetDisplayRotation();
}

void ApplyScreenFlip(byte flipped) {
  if (displayflip == flipped) return;
  displayflip = flipped;
  SetDisplayRotation();
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    // A 180 degree turn reverses both touch axes; the measured raw ranges stay valid.
    TouchCalData[4] ^= 0x06;
    tft.setTouch(TouchCalData);
    EEPROM.writeUInt(EE_UINT16_CALTOUCH5, TouchCalData[4]);
  }
  EEPROM.writeByte(EE_BYTE_DISPLAYFLIP, displayflip);
  EEPROM.commit();
}
