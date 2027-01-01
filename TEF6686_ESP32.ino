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
#include "src/FONT16.h"
#include "src/FONT16_CHS.h"
#include "src/FONT28.h"
#include "src/FONT28_CHS.h"
#include "src/FONT48DEC.h"
#include "src/FREQFONT.h"
#include "src/config.h"
#include "src/TEF668X.h"
#include "src/constants.h"
#include "src/language.h"
#include "src/gui.h"
#include "src/comms.h"
#include "src/rds.h"
#include "src/touch.h"
#include "src/logbook.h"
#include "src/eibi.h"
#include "src/cw.h"
#include "src/rtc_rx8010.h"
#include "src/splash.h"
#include "src/audiocues.h"
#include "src/games.h"
#include "src/spectrum.h"
#include "src/slideshow.h"
#include "src/theme_editor.h"

#include "src/pins.h"

TFTPanel tft = TFTPanel(240, 320);  // switched to 320 x 240 at boot for an ARS panel

#ifdef DYNAMIC_SPI_SPEED
bool dynamicspi = true;
#else
bool dynamicspi = false;
#endif

bool advancedRDS;
bool afmethodBold;
bool afpage;
byte afcursor;                                                                                  // Selected entry on the AF/EON screen (discussion #425)
int afhome;                                                                                     // Frequency before the first jump on the AF/EON screen, 0 = none
bool afhomeclear;                                                                               // An EON jump was made, so RDS must be cleared on the way back
bool afscreen;
bool aftest;
bool artheadold;
bool autoDST;
bool autolog;
bool autologged;
bool autosquelch = true;
bool batterydetect = true;
const char* resetReasonText = "unknown";                                                      // Diagnostics (issue #988): why the ESP32 last started
unsigned int wifiDisconnects;                                                                   // Wi-Fi links lost after a successful connection
static bool wifiWasConnected;
bool batteryWarningActive;
bool beepresetstart;
bool beepresetstop;
bool BWreset;
bool BWtune;
bool freqkeypadtune;
bool freqBandPicker;
byte freqPickerCount;
byte freqPickerSel;
byte freqPickerBands[FREQ_INPUT_BANDS];
int freqPickerFreqs[FREQ_INPUT_BANDS];
bool arsdisplay;
byte freqInputBand;
byte freqKeyFocus;
const byte freqInputBands[FREQ_INPUT_BANDS] = {
  BAND_FM, BAND_OIRT, BAND_LW, BAND_MW, BAND_SW,
#ifdef HAS_AIR_BAND
  BAND_AIR
#endif
};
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
bool hasFMSI;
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
bool keylock;                                                                                   // Front panel locked (discussion #353)
bool memreset;
bool memtune;
bool menu;
bool menuopen;
bool lwmwstepsize;
#ifdef HAS_AIR_BAND
bool airstepsize;
#endif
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
byte showlongps;
bool usesquelch;
bool pisquelch;
bool fixedsquelch;                                                                              // Squelch at a fixed level instead of the potmeter (discussion #437)
byte squelchlevel;                                                                              // That level plus 10: 0..99 = -10..89 dBuV, 100 = stereo only
bool pisquelchblock;
bool eontaswitch;                                                                               // EON TA switching enabled (discussion #411)
bool eontaactive;                                                                               // Tuned away for an announcement on another network
int eontahome;                                                                                  // Frequency to return to
int eontatarget;                                                                                // Frequency of the announcing network
uint16_t eontapi;                                                                               // PI expected on the other network
unsigned long eontastart;                                                                       // When we switched
unsigned long eontardstimer;                                                                    // Last moment RDS was seen on the other network
unsigned long eontacooldown;                                                                    // Start of the 30 s cooldown after a return (also covers the first 30 s after boot)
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
byte BWsets[BW_PLACES][BW_KINDS];  // The filter per band and per kind of mode, see BWsetOfBand()
bool rttyReverse;                 // Mark and space swapped
bool agcFast;
byte rttyMode;                    // 45.45 Bd / 170 Hz, 50 Bd / 450 Hz, 75 Bd / 170 Hz
static const int rttyShifts[] = {170, 450, 170};
static int pitchOpen;
static bool cwReverseOpen, rttyReverseOpen, agcFastOpen, nrOpen, finestepOpen;
static byte samSideOpen, rttyModeOpen;
byte BWsetFM;
byte BWsetOpen, iMSsetOpen, EQsetOpen;  // settings the bandwidth selector was opened with
byte BWsetsOpen[BW_PLACES][BW_KINDS], demodOpen;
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
byte HighCutLevel;
byte HighCutOffset;
byte items[11] = {10, 10, 8, 10, 10, 10, 10, 10, 10, 9, 7};  // the Device page count is set by BuildMenu()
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
bool finestep;                         // When stepsize is 0: 10 Hz in place of 100 Hz for SSB, 1 kHz in place of the default step for FM
byte StereoLevel;
byte subnetclient;
byte TEF;
byte tot;
byte tunemode;
byte unit;
byte spispeed;
char buff[17];                      // 16 command characters plus the terminating NUL
char eonpicodeold[20][6];
char programTypePrevious[18];
uint32_t rabbitearstime[100];                                                                  // Seconds; as text it took 2 kB
float vPerold;
int ActiveColor;
int ActiveColorSmooth;
int AGC;
int AMLevelOffset;
int BackgroundColor;
int BarSignificantColor;
int RDSBarSignificantColor;                                                                     // RDS quality bar, poor part
int RDSBarInsignificantColor;                                                                   // RDS quality bar, good part
int BarInsignificantColor;
int BatteryValueColor;
int BatteryValueColorSmooth;
unsigned long batupdatetimer;
int berPercentold;
int BWAutoColor;
int BWAutoColorSmooth;
int BWOld;
unsigned long bwupdatetimer;
int DeEmphasis;
int DisplayedSegments;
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
bool modLevelForceRedraw = true;
unsigned long offsetupdatetimer;
int OStatusold;
int peakholdold;
int PrimaryColor;
int PrimaryColorSmooth;
int RDSColor;
int RDSColorSmooth;
int RDSDropoutColor;
int RDSDropoutColorSmooth;
int SignificantColor;
int SignificantColorSmooth;
int StereoColor;
int WifiColorHigh;
int WifiColorLow;
int SquelchShow;
volatile int rotary;                        // Written by the encoder interrupt handler
volatile int rotaryclicks;                   // Clicks since rotary was last handled, below 0 is the same way as rotary -1
volatile int rotarycounter;
int rssi;
int rssiold = 200;
int SecondaryColor;
int SecondaryColorSmooth;
unsigned long SNRupdatetimer;
int Squelch;
int Squelchold;
int SStatusold;
int Stereostatus;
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
String stationIDold;
String stationStateold;
String SWMIBandstring = String();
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
unsigned int ConverterSet;
unsigned int frequency;
unsigned int frequency_OIRT;
unsigned int frequency_AM;
unsigned int frequency_LW;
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
volatile unsigned long rotarytimer;
unsigned long scantimer;
unsigned long screensavertimer;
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

FontSprite FrequencySprite = FontSprite(&tft);
FontSprite RDSSprite = FontSprite(&tft);
FontSprite SquelchSprite = FontSprite(&tft);
FontSprite FullLineSprite = FontSprite(&tft);
FontSprite OneBigLineSprite = FontSprite(&tft);
FontSprite SignalSprite = FontSprite(&tft);
FontSprite PSSprite = FontSprite(&tft);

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

static void IRAM_ATTR RotaryClick(int direction);
static bool RotaryTunes();
void IRAM_ATTR read_encoder();                                                                // The attribute goes on the prototype only; a second IRAM_ATTR on the definition would be ignored

static bool tunerInfoShown = false;

static bool TunerBootReady() {
  return tunerBoot.done;
}

// The type of the tuner and its patch on the start screen, and what follows from the type
static void ShowTunerInfo() {
  tunerInfoShown = true;
  tft.fillRect(136, 230, 16, 6, PrimaryColor);

  uint16_t device = tunerBoot.device;
  uint16_t hw = tunerBoot.hw;
  uint16_t sw = tunerBoot.sw;
  if (TEF != (highByte(hw) * 100 + highByte(sw))) SetTunerPatch();

  // The type after switching on FMSI, the name is that of the chip itself
  hasFMSI = lowByte(device) == 1 || lowByte(device) == 3;
  if (!hasFMSI) fmsi = false;
  fullsearchrds = hasFMSI && TEF == 205;                                                       // The V102 does not have this RDS decoder

  const char *chip = nullptr;
  uint16_t model = tunerModel ? tunerModel : device;
  switch (model) {
    case 0x090E: chipmodel = 0; chip = "TEF6686 Lithio"; break;
    case 0x0901: chipmodel = 1; chip = "TEF6687 Lithio"; break;
    case 0x0909: chipmodel = 2; chip = "TEF6688 Lithio"; break;
    case 0x0903: chipmodel = 3; chip = "TEF6689 Lithio"; break;
    default: if (highByte(model) == 7) { chipmodel = 4; chip = "TEA685x Tiger-2"; } break;
  }
  if (chip) {
    tft.fillRect(168, 230, 16, 6, PrimaryColor);
    tftPrint(ACENTER, String(chip) + (hasFMSI ? " FMSI" : "") + (lowByte(device) == 3 || lowByte(device) == 9 ? " DR" : ""), 160, 172, ActiveColor, ActiveColorSmooth, 28);
  } else {
    tftPrint(ACENTER, textUI(9), 160, 172, SignificantColor, SignificantColorSmooth, 28);
    tft.fillRect(168, 230, 16, 6, SignificantColor);
    for (;;);
  }
  tftPrint(ACENTER, "Patch: v" + String(TEF), 160, 202, ActiveColor, ActiveColorSmooth, 28);
}

void setup() {
  FontSprite::ArenaInit(56320);                                                                 // The main screen sprites live in this one block, first of all while the heap is whole
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
#ifndef ATTAKY                                                                                  // Drive strength of the SPI lines on the reference board
  gpio_set_drive_capability((gpio_num_t) 5, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 16, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 17, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 18, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 19, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 21, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 22, GPIO_DRIVE_CAP_0);
  gpio_set_drive_capability((gpio_num_t) 23, GPIO_DRIVE_CAP_0);
#endif

  setupmode = true;
  EEPROM.begin(EE_TOTAL_CNT);
  if (EEPROM.readByte(EE_BYTE_CHECKBYTE) != EE_CHECKBYTE_VALUE) DefaultSettings();

  // An erased or new byte reads 0xFF and means enabled; existing settings are kept.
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
  if (frequency_AIR < FREQ_AIR_LOW_EDGE_MIN || frequency_AIR > FREQ_AIR_HIGH_EDGE_MAX) frequency_AIR = FREQ_AIR_DEFAULT;   // Never stored yet
#endif
  XDRGTK_key = EEPROM.readString(EE_STRING_XDRGTK_KEY);
  RabbitearsUser = EEPROM.readString(EE_STRING_RABBITEARSUSER);
  RabbitearsPassword = EEPROM.readString(EE_STRING_RABBITEARSPASSWORD);
  usesquelch = EEPROM.readByte(EE_BYTE_USESQUELCH);
  pisquelch = EEPROM.readByte(EE_BYTE_PISQUELCH) == 1;
  fixedsquelch = EEPROM.readByte(EE_BYTE_FIXEDSQUELCH) == 1;
  squelchlevel = EEPROM.readByte(EE_BYTE_SQUELCHLEVEL);
  if (squelchlevel > 100) squelchlevel = 30;                                                    // Fresh EEPROM byte: 20 dBuV
  eontaswitch = EEPROM.readByte(EE_BYTE_EONTA) == 1;
  showmodulation = EEPROM.readByte(EE_BYTE_SHOWMODULATION);
  amnb = EEPROM.readByte(EE_BYTE_AM_NB);
  fmnb = EEPROM.readByte(EE_BYTE_FM_NB);
  audiomode = EEPROM.readByte(EE_BYTE_AUDIOMODE);
  touchrotating = EEPROM.readByte(EE_BYTE_TOUCH_ROTATING);
  hardwaremodel = EEPROM.readByte(EE_BYTE_HARDWARE_MODEL);
#ifdef ATTAKY
  hardwaremodel = PORTABLE_TOUCH_ILI9341;                                                       // Always the touch model on this hardware
#endif
  poweroptions = EEPROM.readByte(EE_BYTE_POWEROPTIONS);
  CurrentTheme = EEPROM.readByte(EE_BYTE_CURRENTTHEME);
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
  radio.rds.afreg = (af == 2);
  StereoToggle = EEPROM.readByte(EE_BYTE_STEREO);
  batteryoptions = EEPROM.readByte(EE_BYTE_BATTERY_OPTIONS);
  amcodect = EEPROM.readByte(EE_BYTE_AM_CO_DECT);
  amcodectcount = EEPROM.readByte(EE_BYTE_AM_CO_DECT_COUNT);
  amgain = EEPROM.readByte(EE_BYTE_AM_RF_GAIN);
  radio.rds.sortaf = EEPROM.readByte(EE_BYTE_SORTAF);
  stationlistid = EEPROM.readByte(EE_BYTE_STATIONLISTID);
  fmdeemphasis = EEPROM.readByte(EE_BYTE_FM_DEEMPHASIS);
  BWsetFM = EEPROM.readByte(EE_BYTE_BWSET_FM);
  BWLoad();
  byte pitch = EEPROM.readByte(EE_BYTE_CWPITCH);
  radio.cwPitch = pitch >= 40 && pitch <= 100 ? pitch * 10 : 700;
  radio.cwReverse = EEPROM.readByte(EE_BYTE_CWREVERSE) == 1;
  rttyReverse = EEPROM.readByte(EE_BYTE_RTTYREVERSE) == 1;
  agcFast = EEPROM.readByte(EE_BYTE_AGC_FAST) == 1;
  radio.setSSBAGC(agcFast);
  radio.samSide = EEPROM.readByte(EE_BYTE_SAM_SIDE);
  if (radio.samSide > 2) radio.samSide = 0;
  radio.nr = EEPROM.readByte(EE_BYTE_NR) == 1;
  rttyMode = EEPROM.readByte(EE_BYTE_RTTY_MODE);
  if (rttyMode > 2) rttyMode = 0;
  radio.rttyShift = rttyShifts[rttyMode];
  radio.demod = EEPROM.readByte(EE_BYTE_AMDEMOD);
  if (radio.demod > DEMOD_PSK || radio.demod == DEMOD_WFM) radio.demod = DEMOD_AM;                                          // Never stored yet
  radio.demodAIR = EEPROM.readByte(EE_BYTE_AIRDEMOD);
  radio.demodLM = EEPROM.readByte(EE_BYTE_LMDEMOD) == DEMOD_SAM ? DEMOD_SAM : DEMOD_AM;
  if (radio.demodAIR > DEMOD_WFM) radio.demodAIR = DEMOD_AM;                                   // No PSK31 on VHF
  nowToggleSWMIBand = EEPROM.readByte(EE_BYTE_BANDAUTOSW);
  radio.rds.fastps = EEPROM.readByte(EE_BYTE_FASTPS);
  tot = EEPROM.readByte(EE_BYTE_TOT);
  lwmwstepsize = EEPROM.readByte(EE_BYTE_MWREGION);
#ifdef HAS_AIR_BAND
  airstepsize = EEPROM.readByte(EE_BYTE_AIRSTEPSIZE) == 1;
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
  MWLowEdgeSet = lwmwstepsize == false ? FREQ_MW_LOW_EDGE_MIN_9K : FREQ_MW_LOW_EDGE_MIN_10K;
  MWHighEdgeSet = lwmwstepsize == false ? FREQ_MW_HIGH_EDGE_MAX_9K : FREQ_MW_HIGH_EDGE_MAX_10K;
  SWLowEdgeSet = FREQ_SW_LOW_EDGE_MIN;
  SWHighEdgeSet = FREQ_SW_HIGH_EDGE_MAX;
#ifdef HAS_AIR_BAND
  AIRLowEdgeSet = FREQ_AIR_LOW_EDGE_MIN;
  AIRHighEdgeSet = FREQ_AIR_HIGH_EDGE_MAX;
#endif
  LowEdgeOIRTSet = FREQ_FM_OIRT_START;
  HighEdgeOIRTSet = FREQ_FM_OIRT_END;

  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].band = EEPROM.readByte(i + EE_PRESETS_BAND_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].frequency = EEPROM.readUInt((i * 4) + EE_PRESETS_FREQUENCY_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].bw = EEPROM.readByte(i + EE_PRESET_BW_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].ms = EEPROM.readByte(i + EE_PRESET_MS_START);
  for (int i = 0; i < EE_PRESETS_CNT; i++) {                                                     // Stored as the mode + 1, so 0 from before is no mode
    byte stored = EEPROM.readByte(i + EE_PRESET_DEMOD_START);
    presets[i].demod = stored >= 1 && stored <= DEMOD_PSK + 1 ? stored - 1 : 255;
  }
  for (int i = 0; i < EE_PRESETS_CNT; i++) presets[i].fine = EEPROM.readByte(i + EE_PRESET_FINE_START);

  for (int i = 0; i < EE_PRESETS_CNT; i++) {
    for (int y = 0; y < 9; y++) {
      presets[i].RDSPS[y] = EEPROM.readByte((i * 9) + y + EE_PRESETS_RDSPS_START);
    }
    for (int y = 0; y < 5; y++) {
      presets[i].RDSPI[y] = EEPROM.readByte((i * 5) + y + EE_PRESETS_RDSPI_START);
    }
  }

  if (USBmode) Serial.begin(19200); else Serial.begin(115200);
  Serial.setTimeout(100);                                                                       // readStringUntil() waits at most 100 ms for a line end

  switch (esp_reset_reason()) {                                                                 // Diagnostics (issue #988)
    case ESP_RST_POWERON: resetReasonText = "power-on"; break;
    case ESP_RST_SW: resetReasonText = "software restart"; break;
    case ESP_RST_PANIC: resetReasonText = "panic (crash)"; break;
    case ESP_RST_INT_WDT: resetReasonText = "interrupt watchdog"; break;
    case ESP_RST_TASK_WDT: resetReasonText = "task watchdog"; break;
    case ESP_RST_WDT: resetReasonText = "other watchdog"; break;
    case ESP_RST_DEEPSLEEP: resetReasonText = "wake from deep sleep"; break;
    case ESP_RST_BROWNOUT: resetReasonText = "brownout"; break;
    case ESP_RST_EXT: resetReasonText = "external reset"; break;
    default: resetReasonText = "unknown"; break;
  }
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
      if (frequency_OIRT % FREQ_OIRT_STEP_30K != 2) {
        Round30K(frequency_OIRT);
      }
      break;
  }

  if (arsdisplay) tft.setPanelSize(320, 240);

#ifndef DYNAMIC_SPI_SPEED
  tft.setSPISpeed(SPI_FREQUENCY / 1000000);                                                   // The library starts at 0 MHz until told otherwise
#endif
  tft.init();
  tft.initDMA();

  ThemeLoad();
  doTheme();

  SetDisplayRotation();

  tft.invertDisplay(!invertdisplay);

#ifdef ATTAKY
  AttakyInit();                                                                                 // Main bus, key matrix and touch controller
#else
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
#endif

  tft.setSwapBytes(true);
  tft.fillScreen(BackgroundColor);

  SPIFFS.begin(true);

  RestoreMainSprites();

  OneBigLineSprite.createSprite(270, 30);
  OneBigLineSprite.setSwapBytes(true);
  OneBigLineSprite.setTextWrap(false);

  UpdateFonts(0);

  if (ReadButton(BWBUTTON) == LOW && ReadButton(ROTARY_BUTTON) == HIGH && ReadButton(MODEBUTTON) == HIGH && ReadButton(BANDBUTTON) == HIGH) {
    if (rotarymode == 0) rotarymode = 1; else rotarymode = 0;
    EEPROM.writeByte(EE_BYTE_ROTARYMODE, rotarymode);
    EEPROM.commit();
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(1));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (ReadButton(BWBUTTON) == LOW) delay(50);
  }

  if (ReadButton(BWBUTTON) == HIGH && ReadButton(ROTARY_BUTTON) == HIGH && ReadButton(MODEBUTTON) == LOW && ReadButton(BANDBUTTON) == HIGH) {
    ApplyScreenFlip(!displayflip);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(3));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (ReadButton(MODEBUTTON) == LOW) delay(50);
  }

  // MODE + encoder button at boot: toggle the panel type. Needed when the stored
  // setting does not match the panel and the menu is unreadable.
  if (ReadButton(BWBUTTON) == HIGH && ReadButton(ROTARY_BUTTON) == LOW && ReadButton(MODEBUTTON) == LOW && ReadButton(BANDBUTTON) == HIGH) {
    ApplyArsDisplay(!arsdisplay);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint((String(textUI(350)) + ": " + textUI(arsdisplay ? 31 : 30)).c_str());
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (ReadButton(MODEBUTTON) == LOW || ReadButton(ROTARY_BUTTON) == LOW) delay(50);
  }

  if (ReadButton(BWBUTTON) == HIGH && ReadButton(ROTARY_BUTTON) == HIGH && ReadButton(MODEBUTTON) == HIGH && ReadButton(BANDBUTTON) == LOW) {
    analogWrite(SMETERPIN, 511);
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(4));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (ReadButton(BANDBUTTON) == LOW) delay(50);
    analogWrite(SMETERPIN, 0);
  }

  if (ReadButton(BWBUTTON) == HIGH && ReadButton(ROTARY_BUTTON) == LOW && ReadButton(MODEBUTTON) == HIGH && ReadButton(BANDBUTTON) == HIGH) {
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
    while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
  }

  if (ReadButton(BWBUTTON) == LOW && ReadButton(ROTARY_BUTTON) == LOW && ReadButton(MODEBUTTON) == HIGH && ReadButton(BANDBUTTON) == HIGH) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    DefaultSettings();
    Infoboxprint(textUI(66));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    while (ReadButton(ROTARY_BUTTON) == LOW && ReadButton(BWBUTTON) == LOW) delay(50);
    ESP.restart();
  }

  if (ReadButton(BWBUTTON) == LOW && ReadButton(ROTARY_BUTTON) == HIGH && ReadButton(MODEBUTTON) == LOW && ReadButton(BANDBUTTON) == HIGH) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    RunTouchCalibration();
  }

  if (ReadButton(BWBUTTON) == LOW && ReadButton(ROTARY_BUTTON) == HIGH && ReadButton(MODEBUTTON) == HIGH && ReadButton(BANDBUTTON) == LOW) {
    analogWrite(CONTRASTPIN, map(ContrastSet, 0, 100, 15, 255));
    Infoboxprint(textUI(69));
    tftPrint(ACENTER, textUI(2), 155, 130, ActiveColor, ActiveColorSmooth, 28);
    invertdisplay = !invertdisplay;
    tft.invertDisplay(!invertdisplay);
    while (ReadButton(BWBUTTON) == LOW && ReadButton(BANDBUTTON) == LOW) delay(50);
    EEPROM.writeByte(EE_BYTE_INVERTDISPLAY, invertdisplay);
    EEPROM.commit();
  }

#ifndef ATTAKY
  tft.setTouch(TouchCalData);
#endif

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
  SplashIntro();
  for (int x = 0; x <= ContrastSet; x++) {
    analogWrite(CONTRASTPIN, map(x, 0, 100, 15, 255));
    delay(5);
  }
  SplashPlay(TunerBootReady, ShowTunerInfo);                                                    // The type and the patch appear as soon as the tuner runs
  ApplySPISpeed();
  while (!tunerBoot.done) delay(1);
  if (!tunerInfoShown) ShowTunerInfo();
#ifdef TUNE_PROBE
  extern void TuneProbe(byte version);                                                          // Test builds only, see tuneprobe.ini
  TuneProbe(TEF);
#endif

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

  if (rx8010_init()) {
    struct tm t;
    if (rx8010_getTime(&t)) {
      rtc.setTime(mktime(&t));
      rtcset = true;
    }
  }

  batterydetect = BatteryPresent();                                                            // Before Wi-Fi starts; detected again whenever Wi-Fi goes off
  if (!SPIFFS.exists("/logbook.csv")) handleCreateNewLogbook();

  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {                                   // Count links lost after a good connection, not the retries while connecting
    if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) wifiWasConnected = true;
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED && wifiWasConnected) {
      wifiWasConnected = false;
      wifiDisconnects++;
    }
  });
  tryWiFi();

  radio.clearRDS(fullsearchrds);
  radio.setMute();
  ApplyTunerSettings();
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
}

#ifdef ATTAKY
// Keys without a counterpart on the reference hardware: LEFT / RIGHT act as the encoder,
// UP / DOWN change the volume (saved 5 s after the last step), POWER is screen standby.
static unsigned long attakyVolumeShown;
static unsigned long attakyVolumeChanged;
static bool attakyVolumeDirty;

static bool AttakyVolumeHidden() {
  return screenmute || advancedRDS || afscreen || rdsstatscreen || menu || BWtune || freqkeypadtune || freqBandPicker || SpectrumCovers();
}

// Covers the modulation meter (x 2..189, y 127..160). After the first draw only the value
// and the changed part of the bar are replaced, so the popup does not flicker.
static void AttakyVolumePopupDraw() {
  static String shown;
  static int wshown;
  String text = String(VolSet) + " dB";
  int w = map(VolSet, VOL_MIN, VOL_MAX, 0, 174);
  if (attakyVolumeShown == 0) {
    tft.fillRoundRect(2, 127, 188, 34, 4, BackgroundColor);
    tft.drawRoundRect(2, 127, 188, 34, 4, PrimaryColor);
    tftPrint(ALEFT, textUI(10), 9, 129, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ARIGHT, text, 182, 129, ActiveColor, ActiveColorSmooth, 16);
    tft.fillRect(9, 149, w, 6, PrimaryColor);
    tft.fillRect(9 + w, 149, 174 - w, 6, GreyoutColor);
  } else {
    if (text != shown) tftReplace(ARIGHT, shown, text, 182, 129, ActiveColor, ActiveColorSmooth, BackgroundColor, 16);
    if (w > wshown) tft.fillRect(9 + wshown, 149, w - wshown, 6, PrimaryColor);
    if (w < wshown) tft.fillRect(9 + w, 149, wshown - w, 6, GreyoutColor);
  }
  shown = text;
  wshown = w;
}

// Put the modulation meter back the way the main screen and the low level code draw it.
static void AttakyVolumePopupHide() {
  tft.fillRect(2, 127, 188, 34, BackgroundColor);
  bool active = showmodulation && (band >= BAND_GAP || LowLevelInit);
  DrawModScale(active);
  if (showmodulation) {
    if (active) {
      modLevelForceRedraw = true;
      ShowModLevel();
    } else {
      tft.fillRect(16, 133, 174, 6, GreyoutColor);
    }
  }
}

void AttakyVolumeStep(int8_t dir) {
  tottimer = millis();
  if (batteryWarningActive) {
    BatteryWarningDismiss();
    return;
  }
  if (screensavertriggered) {
    WakeToSleep(REVERSE);
    return;
  }
  if (keylock) {
    KeyLockFlash();
    return;
  }
  int8_t v = constrain(VolSet + dir, VOL_MIN, VOL_MAX);
  if (v != VolSet) {
    VolSet = v;
    radio.setVolume(VolSet);
    attakyVolumeDirty = true;
    attakyVolumeChanged = millis();
  }
  if (screensaverset > 0) screensavertimer = millis();
  if (AttakyVolumeHidden()) return;
  AttakyVolumePopupDraw();
  attakyVolumeShown = millis();
}

void AttakyKeyEvents() {
  static uint8_t keysold = 0xFF;
  static uint8_t turnold, volold;
  static unsigned long turnstart, turnrepeat, volstart, volrepeat;
  uint8_t keys = AttakyKeys();
  uint8_t pressed = ~keys & keysold;                                                            // Keys that went down this pass
  keysold = keys;

  if (bitRead(pressed, ATTAKY_KEY_POWER)) {                                                     // Short press: screen off and on, long press cuts the power in hardware
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
    } else if (!menu && !BWtune && !freqkeypadtune && !freqBandPicker) {
      deepSleep();
    }
    while (!bitRead(AttakyKeys(), ATTAKY_KEY_POWER)) delay(10);
    keysold = AttakyKeys();
  }

  // LEFT / RIGHT: in a menu or list LEFT is the previous item (rotary -1, KeyUp), on the main
  // screen RIGHT tunes up, so the step is mirrored there. The rotary direction setting of the
  // menu applies like it does to a real encoder.
  uint8_t turn = (bitRead(keys, ATTAKY_KEY_LEFT) ? 0 : 1) | (bitRead(keys, ATTAKY_KEY_RIGHT) ? 0 : 2);
  int8_t step = turn == 1 ? -1 : 1;
  if (!menu && !BWtune && !freqkeypadtune && !freqBandPicker && !afscreen && !rdsstatscreen) step = -step;
  if (rotarymode) step = -step;
  if (turn != turnold) {                                                                        // One step on the press, then repeat while held
    turnold = turn;
    turnstart = millis();
    turnrepeat = 0;
    if (turn == 1 || turn == 2) RotaryClick(step);
  } else if ((turn == 1 || turn == 2) && millis() - turnstart > 500 && millis() - turnrepeat >= 150) {
    turnrepeat = millis();
    RotaryClick(step);
  }

  uint8_t vol = (bitRead(keys, ATTAKY_KEY_UP) ? 0 : 1) | (bitRead(keys, ATTAKY_KEY_DOWN) ? 0 : 2);
  if (vol != volold) {
    volold = vol;
    volstart = millis();
    volrepeat = 0;
    if (vol == 1 || vol == 2) AttakyVolumeStep(vol == 1 ? 1 : -1);
  } else if ((vol == 1 || vol == 2) && millis() - volstart > 450 && millis() - volrepeat >= 120) {
    volrepeat = millis();
    AttakyVolumeStep(vol == 1 ? 1 : -1);
  }

  if (attakyVolumeShown != 0 && millis() - attakyVolumeShown >= 1500) {
    attakyVolumeShown = 0;
    if (!AttakyVolumeHidden()) AttakyVolumePopupHide();
  }
  if (attakyVolumeDirty && millis() - attakyVolumeChanged >= 5000) {
    attakyVolumeDirty = false;
    EEPROM.writeByte(EE_BYTE_VOLSET, VolSet);
    EEPROM.commit();
  }
}
#endif

void loop() {
  morseStep();
  AboutTick();
  wifiPoll();
  if (SpectrumLoop()) return;                                                                   // Sweep in progress or input taken by the spectrum view
  radio.amOnly = band == BAND_LW || band == BAND_MW;
  radio.updateLevel();
  CWDecode();

  if (wifi && !menu) {
    webserver.handleClient();
    ntpPoll();

    if (remoteip != IPAddress(0, 0, 0, 0) && millis() >= udplogtimer + 500) {
      sendUDPlog();
      udplogtimer = millis();
    }

    // Every 30 minutes, or sooner after a failed sync (see ntpInterval).
    if (millis() - NTPtimer >= ntpInterval()) {
      NTPupdate();
      NTPtimer = millis();
    }
  }

#ifdef ATTAKY
  {                                                                                             // Capacitive panel, polled; same first-touch and repeat cadence as below
    uint16_t x, y;
    if (AttakyTouchRead(x, y)) {
      if (screensavertriggered) {
        WakeToSleep(REVERSE);                                                                   // The waking touch is not acted on
        firstTouchHandled = true;
      } else if (!firstTouchHandled) {
        doTouchEvent(x, y);
        firstTouchHandled = true;
        lastTouchTime = millis();
      } else if (touchrepeat && millis() - lastTouchTime >= 500) {
        doTouchEvent(x, y);
      }
      tottimer = millis();
    } else {
      firstTouchHandled = false;
    }
  }
#else
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && touch_detect) {
    if (tft.getTouchRawZ() > 100) {
      uint16_t x = 0, y = 0;
      // Failed or unstable samples must never become screen coordinates.
      if (tft.getTouch(&x, &y) && x < 320 && y < 240) {
        if (!firstTouchHandled) {
          doTouchEvent(x, y);
          firstTouchHandled = true;
          lastTouchTime = millis();
        } else if (touchrepeat && millis() - lastTouchTime >= 500) {                            // Repeats after 0.5 s
          doTouchEvent(x, y);
        }
      }
    } else {
      firstTouchHandled = false;
      touch_detect = false;
    }
  }
#endif

  Communication();
  RDSSpyCheck();

#ifdef ATTAKY
  AttakyKeyEvents();
  AttakyBusCheck();
#endif

  if (LogoLoop()) return;                                                                       // The RDS2 logo fills the screen: its own keys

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
    bool shouldScan = bypassMillisCheck || millis() >= scantimer + waitTime;

    if (shouldScan) {
      if (scanmute && scanholdonsignal) {
        radio.setMute();
        if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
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
        if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
      }
      scantimer = millis();
      initdxscan = false;
    } else {
      if (scanmute && scanholdonsignal) {
        radio.setUnMute();
        SQ = false;
        if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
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
    bool dxsample = radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
    if (spectrumvisible && dxsample) SpectrumDXSample();

    if (RabbitearsUser.length() && RabbitearsPassword.length() && radio.rds.region != 0 && radio.rds.correctPI != 0 && frequency >= 8810 && frequency <= 10790 && !(frequency % 10) && ((frequency / 10) % 2)) {
      byte i = (frequency / 10 - 881) / 2;
      if (!rabbitearspi[i]) {
        rabbitearspi[i] = radio.rds.correctPI;

        rabbitearstime[i] = rtc.getEpoch() + rtc.offset;
      }
    }

    if (!initdxscan) {
      switch (scancancel) {
        case CORRECTPI:
          if (RDSstatus && radio.rds.piLocked) cancelDXScan();                                  // A confirmed PI, 0000 included; not a first guess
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

  // No AF jumps during an EON announcement: doEONTA() would take the new frequency for manual tuning and never return
  if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && !afscreen && !rdsstatscreen && !scandxmode && !eontaactive && !radio.getKHz(frequency)) {
    if (af != 0 && dropout && millis() >= aftimer + 1000) {
      aftimer = millis();
      if (radio.af_counter == 0) {
        if (findMemoryAF && radio.rds.correctPI != 0 && tunemode == TUNE_MEM && (USN > 250 || WAM > 250)) {
          radio.setMute();
          drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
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
            if (rotary != 0 || ReadButton(BANDBUTTON) == LOW || ReadButton(MODEBUTTON) == LOW || ReadButton(BWBUTTON) == LOW || ReadButton(ROTARY_BUTTON) == LOW) break;
            radio.SetFreq(x);
            radio.prepareBlockA();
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
          drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
        }
        findMemoryAF = false;
      } else {
        frequency = radio.TestAF();
      }
      if (freqold != frequency) {
        ShowFreq(0);
        dropout = true;
        if (radio.afmethodB) {
          afmethodBold = true;
          radio.clearRDS(fullsearchrds);
        }
      }
      if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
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
        frequency = radio.TestAF();
        if (freqold != frequency) {
          ShowFreq(0);
          dropout = true;
          if (radio.afmethodB) {
            afmethodBold = true;
            radio.clearRDS(fullsearchrds);
          }
          if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
          if (screenmute) {
            freqold = frequency;
            dropout = false;
          }
          store = true;
        }
      }

      if (millis() - aftimer >= 10000) {
        aftimer = millis();
        if (USN > 150 || WAM > 150) {
          frequency = radio.TestAF();
          if (freqold != frequency) {
            ShowFreq(0);
            dropout = true;
            if (radio.afmethodB) {
              afmethodBold = true;
              radio.clearRDS(fullsearchrds);
            }
            if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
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
  RotaryTune();

  if ((SStatus / 10 > LowLevelSet) && !LowLevelInit && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && band < BAND_GAP) {
    if (!screenmute && !advancedRDS && !rdsstatscreen && !afscreen) {
#ifdef ATTAKY
      if (showmodulation && !SpectrumCovers() && attakyVolumeShown == 0) DrawModScale(true);    // The volume popup covers it and draws it again when it goes
#else
      if (showmodulation && !SpectrumCovers()) DrawModScale(true);
#endif
      if (radio.rds.region == 0) {
        tftPrint(ALEFT, "PI:", 212, 193, ActiveColor, ActiveColorSmooth, 16);
      } else {
        tftPrint(ALEFT, "PI:", 212, 184, ActiveColor, ActiveColorSmooth, 16);
        tftPrint(ALEFT, "ID:", 212, 201, ActiveColor, ActiveColorSmooth, 16);
      }
      tftPrint(ALEFT, "PS:", 3, 193, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ALEFT, "RT:", 3, 221, ActiveColor, ActiveColorSmooth, 16);
      if (!SpectrumCovers()) {
        tftPrint(ALEFT, "PTY:", 3, 163, ActiveColor, ActiveColorSmooth, 16);
        if (!showmodulation) tft.drawLine(16, 143, 189, 143, GreyoutColor); else tft.drawLine(16, 143, 189, 143, ActiveColor);
      }
    }
    LowLevelInit = true;
  }

  if ((SStatus / 10 <= LowLevelSet) && band < BAND_GAP) {
    if (LowLevelInit && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
      if (!screenmute && !rdsstatscreen && !afscreen && !advancedRDS) {
#ifdef ATTAKY
        if (showmodulation && !SpectrumCovers() && attakyVolumeShown == 0) {
#else
        if (showmodulation && !SpectrumCovers()) {
#endif
          DrawModScale(false);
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
        if (!SpectrumCovers()) {
          tftPrint(ALEFT, "PTY:", 3, 163, GreyoutColor, BackgroundColor, 16);
          tft.drawLine(16, 143, 189, 143, GreyoutColor);
        }
        drawIcon(68, 5, RDSLogo, 35, 22, GreyoutColor);
      }
      modLevelForceRedraw = true;
      LowLevelInit = false;
    }

    if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && (screenmute || radio.rds.correctPI != 0)) readRds();
    if (millis() >= lowsignaltimer + 300) {
      lowsignaltimer = millis();
      if (af || !screenmute || XDRGTKTCP || XDRGTKUSB) {
        if (FMTuned()) {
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
    if (af || !screenmute || XDRGTKTCP || XDRGTKUSB) {
      if (FMTuned()) {
        radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
      } else {
        radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
      }
    }
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
      doSquelch();
      if (millis() >= tuningtimer + 200) readRds();
      GetData();
      RotaryTune();
      if (!screenmute && !rdsstatscreen && !afscreen && !advancedRDS) ShowModLevel();
    }
  }
  }

  LogoTick();
  if (SpectrumLoopEnd()) return;                                                                // The spectrum view handles its own keys
  if (keylock) KeyLockInput();                                                                  // Swallows every local input but MODE + BAND
  RotaryTune();

  if (rotary == -1 && !keylock && !RotaryTunes()) {
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
    } else if (screensavertriggered) {
      if (!touchrotating) {
        rotary = 0;
        WakeToSleep(REVERSE);
      } else {
        if (BWtune) BWSelectorMove(true); else if (freqBandPicker) FreqPickerMove(true); else if (freqkeypadtune) FreqInputMove(true); else KeyUp();
      }
    } else {
      if (BWtune) BWSelectorMove(true); else if (freqBandPicker) FreqPickerMove(true); else if (freqkeypadtune) FreqInputMove(true); else KeyUp();
      if (screensaverset > 0 && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !screensavertriggered) screensavertimer = millis();
    }
  }

  if (rotary == 1 && !keylock && !RotaryTunes()) {
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
    } else if (screensavertriggered) {
      if (!touchrotating) {
        rotary = 0;
        WakeToSleep(REVERSE);
      } else {
        if (BWtune) BWSelectorMove(false); else if (freqBandPicker) FreqPickerMove(false); else if (freqkeypadtune) FreqInputMove(false); else KeyDown();
      }
    } else {
      if (BWtune) BWSelectorMove(false); else if (freqBandPicker) FreqPickerMove(false); else if (freqkeypadtune) FreqInputMove(false); else KeyDown();
      if (screensaverset > 0 && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !screensavertriggered) screensavertimer = millis();
    }
  }

  if (ReadButton(BANDBUTTON) == LOW) {
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
      while (ReadButton(BANDBUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (ReadButton(BANDBUTTON) == LOW);
    } else {
      if (freqkeypadtune) {
        FreqInputCycleBand();
        while (ReadButton(BANDBUTTON) == LOW) delay(50);
      } else if (!freqBandPicker) {
        BANDBUTTONPress();
      }
    }
  }
  if (spectrumvisible) return;                                                                  // BAND + BW opened a view: BW is still held and belongs to it

  if (ReadButton(ROTARY_BUTTON) == LOW) {
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
      while (ReadButton(ROTARY_BUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (ReadButton(ROTARY_BUTTON) == LOW);
    } else {
      if (freqBandPicker) {
        FreqPickerConfirm();
        while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
      } else if (freqkeypadtune) {
        FreqInputAction(freqKeyFocus);
        while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
      } else if (afscreen && !menu && !BWtune && !scandxmode) {
        unsigned long counterold = millis();                                                    // Short press tunes to the selection (discussion #425)
        while (ReadButton(ROTARY_BUTTON) == LOW && millis() - counterold <= 1000);
        if (eonmapshown) EONMapClose(); else if (millis() - counterold < 1000) AFCursorTune(); else AFCursorHome();   // Long press returns to where we started
        while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
      } else if (rdsstatscreen && !menu && !BWtune && !scandxmode) {
        StatGroupToggle();                                                                      // The group decoder popup (discussion #992)
        while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
      } else if (!afscreen && !rdsstatscreen) {
        ButtonPress();
      }
    }
  }

  if (ReadButton(MODEBUTTON) == LOW) {
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
      while (ReadButton(MODEBUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (ReadButton(MODEBUTTON) == LOW);
    } else {
      if (freqBandPicker || freqkeypadtune) {
        cueBack();
        CancelFreqEntry();
        while (ReadButton(MODEBUTTON) == LOW) delay(50);
      } else if (!screenmute) {
        ModeButtonPress();
      }
    }
  }

  if (ReadButton(BWBUTTON) == LOW && freqkeypadtune && !screensavertriggered && !batteryWarningActive) {
    tottimer = millis();
    FreqInputBackspace();
    while (ReadButton(BWBUTTON) == LOW) delay(50);
  }

  if (ReadButton(BWBUTTON) == LOW && !BWtune && !freqkeypadtune && !freqBandPicker) {
    tottimer = millis();
    if (batteryWarningActive) {
      BatteryWarningDismiss();
      while (ReadButton(BWBUTTON) == LOW);
    } else if (screensavertriggered) {
      WakeToSleep(REVERSE);
      while (ReadButton(BWBUTTON) == LOW);
    } else {
      if (!screenmute) BWButtonPress();
    }
  }

  // Read the keypad on interrupt, and poll every 25 ms as a safety net.
  // The PCA9555 releases INT by itself when the input returns to the last
  // read state, so a short press between two loop passes would be lost otherwise.
  if (ReadButton(EXT_IRQ) == LOW || (keypadpresent && millis() - keypadpolltimer >= 25)) {
    keypadpolltimer = millis();
    int num = GetNum();
    if (num != -1 && keylock) {
      if (screensavertriggered) WakeToSleep(REVERSE); else KeyLockFlash();
    } else if (num == 127) NumpadBackspace();
    else if (num != -1)
    {
      if (screensavertriggered) WakeToSleep(REVERSE);
      if (!screenmute && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !advancedRDS && !rdsstatscreen && !afscreen)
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
  RotaryTune();
  if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu && !rdsstatscreen && !TextShown()) showPS();    // CW has its text there
  if (band > BAND_GAP && !BWtune && !freqkeypadtune && !freqBandPicker && !menu && !screenmute && !TextShown()) EibiShow();     // CW has its text there

  if (band < BAND_GAP && !BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
    if (advancedRDS && !afscreen && !rdsstatscreen && !screenmute) ShowAdvancedRDS();
    if (!advancedRDS && !afscreen && rdsstatscreen && !screenmute) ShowRDSStatistics();
    if (afscreen && !screenmute) ShowAFEON();
    if (!afscreen && !rdsstatscreen) {
      if (!screenmute) ShowErrors();
      showPTY();
      showECC();
      showRadioText();
      if (millis() >= tuningtimer + 200 && !eontaactive) doAF();
    }
    doEONTA();
    if (radio.afeonrebuilt) {                                                                   // The AF and EON tables were rebuilt after a jump from the AF screen
      radio.afeonrebuilt = false;
      if (afscreen) BuildAFScreen();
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

// Is this AM band switched on in the menu?
bool AMBandEnabled(byte b) {
  static const byte bands[AM_BAND_CNT] = {                                                      // 1 = LW, 2 = MW, 4 = SW, 8 = AIR, in the order of RADIO_AM_BAND_SELECTION
    15, 3, 5, 6, 1, 2, 4, 0,
#ifdef HAS_AIR_BAND
    7, 11, 13, 14, 9, 10, 12, 8
#endif
  };
  if (b == BAND_AIR && !AirBandAvailable()) return false;
  return bandAM < AM_BAND_CNT && (bands[bandAM] & (1 << (b - BAND_LW)));
}

static bool BandEnabled(byte b) {
  if (b > BAND_GAP) return AMBandEnabled(b);
  return bandFM == FM_BAND_ALL || bandFM == (b == BAND_OIRT ? FM_BAND_OIRT : FM_BAND_FM);
}

// Can a frequency be entered for this band? With everything switched off in the menu they all can.
bool BandSelectable(byte b) {
  if (b == BAND_AIR && !AirBandAvailable()) return false;
  if (BandEnabled(b)) return true;
  for (byte i = 0; i < FREQ_INPUT_BANDS; i++) if (BandEnabled(freqInputBands[i])) return false;
  return true;
}

// The first AM band from b on that is switched on, 0 = none
static byte NextAMBand(byte b) {
  for (; b <= BAND_AIR; b++) if (AMBandEnabled(b)) return b;
  return 0;
}

void CheckBandForbiddenAM() {
  bandforbidden = bandAM != AM_BAND_NONE && !AMBandEnabled(band);
}

void doBandSelectionAM() {
  if (band < BAND_GAP || AMBandEnabled(band)) return;
  byte next = NextAMBand(BAND_LW);
  if (next) band = next; else ToggleBand(band);
  SelectBand();
}

// Sends the settings to the tuner, at the start and after its patch was loaded again for another
// band. The ones that belong to a band (bandwidth, co-channel) follow in SelectBand.
void ApplyTunerSettings() {
  radio.setVolume(VolSet);
  radio.setOffset(LevelOffset);
  radio.setAMOffset(AMLevelOffset);
  if (band > BAND_GAP && band != BAND_AIR) {
    radio.setAMCoChannel(amcodect, amcodectcount);
    radio.setAMAttenuation(amgain);
  }
  if (band < BAND_GAP) {
    radio.setiMS(iMSset == 0);
    radio.setEQ(EQset == 0);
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
  radio.setFMSI(fmsi ? 2 : 1);
  if (radio.mute) radio.setMute(); else radio.setUnMute();
}

void AMjumptoFM() {
  if (bandFM != FM_BAND_NONE) {
    if (bandFM == FM_BAND_FM) band = BAND_FM; else band = BAND_OIRT;
  } else {
    FMjumptoAM();
  }
}

// The air band can be left out of the build, see config.h
bool AirBandAvailable() {
#ifdef HAS_AIR_BAND
  return true;
#else
  return false;
#endif
}

void FMjumptoAM() {
  byte next = NextAMBand(BAND_LW);
  if (next) band = next;
  if (band == BAND_LW && stepsize > 3) stepsize = 3;
}

void ToggleBand(byte nowBand) {
  switch (nowBand) {
    case BAND_LW:
    case BAND_MW:
    case BAND_SW:
    case BAND_AIR: {
      byte next = NextAMBand(nowBand + 1);
      if (next) band = next; else AMjumptoFM();
      break;
    }
    case BAND_OIRT:
      if (bandFM == FM_BAND_ALL || bandFM == FM_BAND_FM) {
        band = BAND_FM;
      } else if (bandFM == FM_BAND_OIRT && bandAM != AM_BAND_NONE) {
        FMjumptoAM();
      }
      break;
    case BAND_FM:
      if (bandAM != AM_BAND_NONE) {
        FMjumptoAM();
      } else if (bandFM == FM_BAND_OIRT || bandFM == FM_BAND_ALL) {
        band = BAND_OIRT;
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
        while (ReadButton(BANDBUTTON) == LOW && counter - counterold <= 1000) {
          counter = millis();
          if (ReadButton(MODEBUTTON) == LOW) {                                                 // BAND + MODE: key lock (discussion #353)
            KeyLockToggle();
            return;
          }
          if (ReadButton(BWBUTTON) == LOW && (SpectrumSWGrid() || SpectrumMPXOpen())) return;   // BAND + BW: short wave metre band grid, or the MPX spectrum on FM
        }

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
          while (ReadButton(BANDBUTTON) == LOW && counter - counterold <= 2500) counter = millis();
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
  while (ReadButton(BANDBUTTON) == LOW) delay(50);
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
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_FM, frequency);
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

void LimitAMFrequency() {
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
#ifdef HAS_AIR_BAND
    case BAND_AIR:
      frequency_AM = frequency_AIR;
      if (frequency_AM > AIRHighEdgeSet || frequency_AM < AIRLowEdgeSet) {
        frequency_AM = AIRLowEdgeSet;
      }
      break;
#endif
  }
}

// The metre bands of short wave from low to high: broadcast, and the amateur bands of IARU region 1
ShortBand swbands[SW_BANDS] = {
  {160, true, 1800, 2000, 0}, {120, false, 2300, 2495, 0}, {90, false, 3200, 3400, 0}, {80, true, 3500, 3800, 0}, {75, false, 3900, 4000, 0},
  {60, false, 4750, 4995, 0}, {60, true, 5351, 5367, 0}, {49, false, 5900, 6200, 0}, {40, true, 7000, 7199, 0}, {41, false, 7200, 7450, 0},
  {31, false, 9400, 9900, 0}, {30, true, 10100, 10150, 0}, {25, false, 11600, 12100, 0}, {22, false, 13570, 13870, 0}, {20, true, 14000, 14350, 0},
  {19, false, 15100, 15800, 0}, {16, false, 17480, 17900, 0}, {17, true, 18068, 18168, 0}, {15, false, 18900, 19020, 0}, {15, true, 21000, 21449, 0},
  {13, false, 21450, 21850, 0}, {12, true, 24890, 24990, 0}, {11, false, 25670, 26100, 0}, {10, true, 28000, 29700, 0}
};

int SWIndex(int f) {
  for (int i = 0; i < SW_BANDS; i++) if (f >= swbands[i].lo && f <= swbands[i].hi) return i;
  return -1;
}

// SWMIBandPos is the place in the table plus 1, 0 between the bands
void DivdeSWMIBand() {
  int i = SWIndex(frequency_AM);
  if (i >= 0) {
    SWMIBandPos = i + 1;
    swbands[i].last = frequency_AM;
    SWMIBandstring = String(swbands[i].meters) + " m";
  } else {
    if (SWMIBandPos > SW_MI_BAND_GAP) SWMIBandPosold = SWMIBandPos;
    SWMIBandPos = SW_MI_BAND_GAP;
  }
}

// To the next band up or down, on the frequency last used there or else on the edge it is entered from
void ToggleSWMIBand(bool frequencyup) {
  int i = SWMIBandPosold - 1;
  if (i < 0) i = frequencyup ? 0 : SW_BANDS - 1;
  else i = (i + (frequencyup ? 1 : SW_BANDS - 1)) % SW_BANDS;
  ShortBand &b = swbands[i];
  frequency_AM = SWMIBandPosold == SW_MI_BAND_GAP || b.last == 0 ? (frequencyup ? b.lo : b.hi) : b.last;
  SWMIBandPos = SWMIBandPosold = i + 1;
  SWMIBandstring = String(b.meters) + " m";
  radio.SetFreqAM(frequency_AM);
  frequency_SW = frequency_AM;
}

void SelectBand() {
  radio.amOnly = band == BAND_LW || band == BAND_MW;
  EibiClear();
  CWInvalidate();                                                                               // The names of PS, PI and RT are drawn over its field
  if (afscreen || advancedRDS || rdsstatscreen) {
    BuildDisplay();
    freq_in = 0;
  }

  if (band > BAND_GAP) {
    if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
    if (tunemode == TUNE_MI_BAND && band != BAND_SW) tunemode = TUNE_MAN;
    BWreset = true;
    if (band == BAND_AIR && !AirBandAvailable()) band = BAND_SW;                                // E.g. a memory channel from another radio
    BWset = BWsetOfBand();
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
      radio.SetFreqAIR(frequency_AM);
    } else {
      radio.SetFreqAM(frequency_AM);
    }
#else
    radio.SetFreqAM(frequency_AM);
#endif
    if (band != BAND_AIR) {
      radio.setAMAttenuation(amgain);
      radio.setAMCoChannel(amcodect, amcodectcount);
    }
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
      drawIcon(68, 5, RDSLogo, 35, 22, GreyoutColor);
      tft.fillRoundRect(249, 57, 30, 18, 2, GreyoutColor);
      tftPrint(ACENTER, "iMS", 265, 59, BackgroundColor, GreyoutColor, 16);
      drawCodetect(false);
      if (band == BAND_AIR) tftReplace(ALEFT, "kHz", "MHz", 258, 76, ActiveColor, ActiveColorSmooth, BackgroundColor, 28);
      else tftReplace(ALEFT, "MHz", "kHz", 258, 76, ActiveColor, ActiveColorSmooth, BackgroundColor, 28);
    }
  } else {
    if (tunemode == TUNE_MI_BAND) tunemode = TUNE_MAN;

    if (!leave) {
      radio.power(0);
      delay(50);
      if (band == BAND_FM) radio.SetFreq(frequency, radio.getKHz(frequency));
      if (band == BAND_OIRT) radio.SetFreq(frequency_OIRT, radio.getKHz(frequency_OIRT));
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
    if (!SpectrumCovers()) {                                                                      // kHz on FM, % on AM
      DrawModScale(showmodulation && (band > BAND_GAP || LowLevelInit));
      modLevelForceRedraw = true;
    }
    tft.fillRect(70, 38, 175, 4, BackgroundColor);
    ShowErrors();
    showPTY();
    showRadioText();
    showPI();
    updateiMS();
    updateEQ();
    ShowTuneMode();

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
    ShowStepSize();                                                                             // After the band names, as clearing those could cut the marks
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
      while (ReadButton(BWBUTTON) == LOW && counter - counterold <= 1000) {
        counter = millis();
        if (ReadButton(MODEBUTTON) == LOW) {                                                   // BW + MODE: the spectrum plot of the scan
          SpectrumDXShow();
          return;
        }
      }

      if (counter - counterold < 1000) {
        ShowFreq(5);
        ShowFreq(0);
      } else {
        cancelDXScan();
      }
    } else {
      if (!usesquelch) radio.setUnMute();
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
        unsigned long counterold = millis();
        unsigned long counter = millis();
        while (ReadButton(BWBUTTON) == LOW && counter - counterold <= 1000) {
          counter = millis();
          if (ReadButton(MODEBUTTON) == LOW && SpectrumOpen()) return;                          // BW + MODE: spectrum view
          if (ReadButton(BANDBUTTON) == LOW && (SpectrumSWGrid() || SpectrumMPXOpen())) return; // BW + BAND: short wave metre band grid, or the MPX spectrum on FM
        }

        if (counter - counterold < 1000) {
          if (!LogoShow()) BWSelectorOpen();                                                    // With an RDS2 logo it comes first, BW again opens the selector
        } else {
          if (band == BAND_FM || band == BAND_OIRT) {
            doStereoToggle();
          } else {
            BWSelectorOpen();
          }
        }
      }
    }
  }
  while (ReadButton(BWBUTTON) == LOW) delay(50);
  delay(100);
}

void doStereoToggle() {
  if (StereoToggle) {
    if (!screenmute) {
      drawIcon(32, 5, Stereo, 32, 22, BackgroundColor);
      drawIcon(38, 5, Mono, 22, 22, SecondaryColor);
    }
    radio.setMono(true);
    StereoToggle = false;
  } else {
    if (!screenmute) {
      drawIcon(38, 5, Mono, 22, 22, BackgroundColor);
      drawIcon(32, 5, Stereo, 32, 22, GreyoutColor);
    }
    radio.setMono(false);
    Stereostatusold = false;
    StereoToggle = true;
  }
  if (!XDRGTKUSB && !XDRGTKTCP) {                                                               // Remote clients toggle freely; the user's own setting stays in EEPROM
    EEPROM.writeByte(EE_BYTE_STEREO, StereoToggle);
    EEPROM.commit();
  }
  cueOnOff(StereoToggle);
}

// The games, from the main menu. They start when the key that opened them is released
void OpenGames() {
  while (ReadButton(ROTARY_BUTTON) == LOW) delay(10);
#ifdef DYNAMIC_SPI_SPEED
  tft.setSPISpeed(40);
#endif
  GamesMenu(ROTARY_BUTTON, MODEBUTTON, BWBUTTON, BANDBUTTON);
#ifdef DYNAMIC_SPI_SPEED
  if (spispeed != SPI_SPEED_AUTO) ApplySPISpeed();                                             // The menu itself runs at 40 MHz in auto mode
#endif
  PSSprite.unloadFont();                                                                       // A game may have put the font of the main screen back
  if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT16);
  BuildMenu();
  while (ReadButton(MODEBUTTON) == LOW) delay(50);
}

void ModeButtonPress() {
  morseStop();
  if (menu && IsSetupPage(menupage)) {
    BackSetupMenu();
    while (ReadButton(MODEBUTTON) == LOW) delay(50);
    delay(100);
    return;
  }
  if (BWtune) {  // back out of the bandwidth selector: nothing is saved
    BWSelectorClose(false);
    while (ReadButton(MODEBUTTON) == LOW) delay(50);
    delay(100);
    return;
  }
  if (seek) radio.setUnMute();
  seek = false;
  if (scandxmode) {
    unsigned long chord = millis();
    while (ReadButton(MODEBUTTON) == LOW && millis() - chord < 500) {
      if (ReadButton(BWBUTTON) == LOW) {                                                       // MODE + BW: the spectrum plot of the scan
        SpectrumDXShow();
        return;
      }
      delay(1);
    }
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
      if (statpopup) {                                                                          // MODE first closes the group decoder popup
        StatGroupClose();
        return;
      }
      BuildAFScreen();
      freq_in = 0;
    } else {
      if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
        if (!screenmute) {
          drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
        }
        memorystore = false;
        unsigned long counterold = millis();
        unsigned long counter = millis();
        while (ReadButton(MODEBUTTON) == LOW && counter - counterold <= 1000) {
          counter = millis();
          if (ReadButton(BWBUTTON) == LOW && SpectrumOpen()) return;                            // MODE + BW: spectrum view
          if (ReadButton(BANDBUTTON) == LOW) {                                                 // MODE + BAND: key lock (discussion #353)
            KeyLockToggle();
            return;
          }
        }

        if (counter - counterold <= 1000) {
          doTuneMode();
        } else {
          if (!BWtune && !freqkeypadtune && !freqBandPicker && !menu) {
            menuoption = ITEM1;
            menupage = INDEX;
            menuitem = 0;
#ifdef DYNAMIC_SPI_SPEED
            if (spispeed == SPI_SPEED_AUTO) tft.setSPISpeed(40);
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
        if (!submenu) {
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
          MWLowEdgeSet = lwmwstepsize == false ? FREQ_MW_LOW_EDGE_MIN_9K : FREQ_MW_LOW_EDGE_MIN_10K;
          MWHighEdgeSet = lwmwstepsize == false ? FREQ_MW_HIGH_EDGE_MAX_9K : FREQ_MW_HIGH_EDGE_MAX_10K;
          doBandSelectionFM();
          doBandSelectionAM();
          screensavertimer = millis();
          endMenu();
        } else {
          cueBack();
          if (menuopen) {
            if (menupage == CONNECTIVITY && menuoption == ITEM2 && wifi) tryWiFi();
            ThemeMenuLeave();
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
  while (ReadButton(MODEBUTTON) == LOW) delay(50);
  delay(100);
}

void ShowStepSize() {
  if (FineActive() || AirFineMode()) {                                                          // The digits are one place to the left of the 100 Hz; VHF AM and NFM look the same
    static const byte marks[][5] = {{222, 175, 144, 113, 82}, {225, 202, 179, 156, 123}, {225, 169, 146, 123, 100}, {225, 179, 156, 133, 100}};
    bool ten = TenHzActive();
    const byte *x = marks[(ten ? 2 : 0) + (band == BAND_AIR ? 1 : 0)];
    static const uint16_t names[] = {102, 103, 104, 223};                                       // LW, MW, SW, VHF
    int left = 70 + tftTextWidth(textUI(names[band - BAND_LW]), 16) + 3;                        // The marks stay to the right of the band name
    tft.fillRect(left, 38, 245 - left, 4, BackgroundColor);
    for (byte i = 0; i < (band == BAND_SW || band == BAND_AIR ? 5 : 4); i++) {
      int from = max((int)x[i], left);
      int to = max((int)x[i], min(left, 95)) + 15;
      if (i) to = min(to, x[i - 1] - 3);                                                        // And clear of the next mark
      if (to > from) tft.fillRect(from, 38, to - from, 4, (i ? stepsize == i : ten || AirHundredHz()) ? InsignificantColor : GreyoutColor);
    }
    return;
  }
  if (band < BAND_GAP) {
    if (advancedRDS) return;
    static const byte marks[][5] = {{0, 222, 191, 144, 113}, {225, 202, 179, 146, 123}};        // The digits are smaller with the kHz, see ShowFreq()
    bool kHz = KHzShown();
    tft.fillRect(113, 38, 131, 4, BackgroundColor);
    for (byte i = kHz ? 0 : 1; i < 5; i++) tft.fillRect(marks[kHz][i], 38, 15, 4, (i ? stepsize == i : KHzActive()) ? InsignificantColor : GreyoutColor);
    return;
  }
  if (!advancedRDS) {
    static const uint16_t names[] = {102, 103, 104, 223};                                       // LW, MW, SW, VHF
    int left = 70 + tftTextWidth(textUI(names[band - BAND_LW]), 16) + 3;
    tft.fillRect(left, 38, 245 - left, 4, BackgroundColor);                                     // The marks of the other font are gone then
    tft.fillRect(191, 38, 15, 4, GreyoutColor);
    tft.fillRect(222, 38, 15, 4, GreyoutColor);
    if (band == BAND_AIR) tft.fillRect(113, 38, 15, 4, GreyoutColor); else if (band != BAND_LW && band != BAND_MW) tft.fillRect(129, 38, 15, 4, GreyoutColor);
    tft.fillRect(159, 38, 15, 4, GreyoutColor);
    if (stepsize == 1) tft.fillRect(222, 38, 15, 4, InsignificantColor);
    if (stepsize == 2) tft.fillRect(191, 38, 15, 4, InsignificantColor);
    if (stepsize == 3) tft.fillRect(159, 38, 15, 4, InsignificantColor);
    if (stepsize == 4) {
      if (band == BAND_AIR) tft.fillRect(113, 38, 15, 4, InsignificantColor); else tft.fillRect(129, 38, 15, 4, InsignificantColor);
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
  if (frequency > HighEdgeSet * 10) frequency = HighEdgeSet * 10 - 10;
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

void RoundStep() {
  if (FineActive() || KHzActive() || AirHundredHz()) return;                                    // The step is 100 Hz, 12.5 kHz or 1 kHz then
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
      unsigned int freq = frequency_AM / (lwmwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_AM = freq * (lwmwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      if (frequency_AM < LWLowEdgeSet) frequency_AM = LWLowEdgeSet;
      frequency_LW = frequency_AM;
      radio.SetFreqAM(frequency_AM);
    } else if (band == BAND_MW) {
      unsigned int freq = frequency_AM / (lwmwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_AM = freq * (lwmwstepsize == false ? FREQ_MW_STEP_9K : FREQ_MW_STEP_10K);
      frequency_MW = frequency_AM;
      radio.SetFreqAM(frequency_AM);
    } else if (band == BAND_SW) {
      Round5K(frequency_AM);
      frequency_SW = frequency_AM;
      radio.SetFreqAM(frequency_AM);
    }
#ifdef HAS_AIR_BAND
    else if (band == BAND_AIR) {
      frequency_AIR = AirChannel(frequency_AIR);
      frequency_AM = frequency_AIR;
      radio.SetFreqAIR(frequency_AIR);
    }
#endif
  }

  StoreFrequency();

  while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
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
      while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
      return;                      // Closing the screen is the whole action; do not also change the step size or arm a memory store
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
        if (!screenmute) drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
        unsigned long counterold = millis();
        unsigned long counter = millis();
        while (ReadButton(ROTARY_BUTTON) == LOW && counter - counterold <= 1000) counter = millis();

        if (counter - counterold < 1000) {
          if (tunemode == TUNE_MAN) {
            if ((SSBActive() || band < BAND_GAP || AirFineMode()) && stepsize == 0 && !finestep) {   // SSB: 100 Hz, 10 Hz, 1 kHz and up. FM: default step, 1 kHz, 10 kHz and up. VHF AM and NFM: channel, 100 Hz, 1 kHz and up
              finestep = true;
              AirEnterFine();
            } else {
              stepsize++;
              if (finestep) {
                finestep = false;
                if (SSBActive()) radio.SetFreqFine(frequency_AM, radio.fine / 10 * 10);
                else if (band == BAND_AIR && Demod() == DEMOD_AM) AirLeaveFine();                           // Back to whole kHz
                if (band < BAND_GAP && KHzShown()) radio.SetFreq(band == BAND_FM ? frequency : frequency_OIRT);
                ShowFreq(0);
              }
            }
            if (band == BAND_SW || band == BAND_AIR || band < BAND_GAP) {
              if (stepsize > 4) stepsize = 0;
            } else {
              if (stepsize > 3) stepsize = 0;
            }

            if (!screenmute) ShowStepSize();
            cuePosition(stepsize, (band == BAND_SW || band == BAND_AIR || band < BAND_GAP) ? 5 : 4);

            EEPROM.writeByte(EE_BYTE_STEPSIZE, stepsize);
            EEPROM.commit();
            if (stepsize == 0) {                                                                // Also for 10 Hz, which shows a digit more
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
            while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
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
#ifdef HAS_AIR_BAND
            if (band == BAND_AIR && tunemode != TUNE_MEM) {                                     // Channel spacing 25 or 8.33 kHz
              if (radio.rds.region == 0) airstepsize = !airstepsize;                            // Outside Europe it stays 25 kHz
              cueOnOff(Air833());
              EEPROM.writeByte(EE_BYTE_AIRSTEPSIZE, airstepsize);
              EEPROM.commit();
              if (!screenmute) {
                FrequencySprite.fillSprite(BackgroundColor);
                FrequencySprite.loadFont(FONT28);
                FrequencySprite.setTextDatum(TC_DATUM);
                FrequencySprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
                FrequencySprite.drawString(Air833() ? "8.33 kHz" : "25 kHz", 100, 10);
                FrequencySprite.pushSprite(46, 46);
                FrequencySprite.unloadFont();
                delay(1000);
                ShowFreq(0);
              }
            }
#endif
          }
        }
      }
      screensavertimer = millis();
    } else {
      if (menu) DoMenu();
      if (BWtune) {
        if (BWSelectorModeAt(BWsettemp) != 255) {
          BWSelectorDemod(BWSelectorModeAt(BWsettemp));
          BWSelectorClose(true);
        } else if (BWOption(BWsettemp)) {
          BWOptionChange(BWsettemp);
          if (BWtune) drawBWButton(BWsettemp, true);                                           // Search closes the selector
        } else if (band < BAND_GAP && (BWsettemp == BW_FM_IMS || BWsettemp == BW_FM_EQ)) {
          BWSelectorToggle(BWsettemp == BW_FM_IMS);
          drawBWButton(BWsettemp, true);
        } else {
          BWSelectorPreview();
          BWSelectorClose(true);  // the filter under the cursor, or OK, confirms
        }
      }
    }
  }
  while (ReadButton(ROTARY_BUTTON) == LOW) delay(50);
}

void KeyUp() {
  morseStop();
  rotary = 0;
  if (afscreen && !scandxmode && !menu && !BWtune) {
    AFCursorMove(true);
    cuePosition(afcursor, AFCursorCount());
    return;
  }
  if (rdsstatscreen && !scandxmode && !menu && !BWtune) {
    StatCursorMove(true);
    cuePosition(statgroup, STAT_NONE + 1);
    return;
  }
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
          AnnounceFreq();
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
  if (afscreen && !scandxmode && !menu && !BWtune) {
    AFCursorMove(false);
    cuePosition(afcursor, AFCursorCount());
    return;
  }
  if (rdsstatscreen && !scandxmode && !menu && !BWtune) {
    StatCursorMove(false);
    cuePosition(statgroup, STAT_NONE + 1);
    return;
  }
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
          AnnounceFreq();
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
#ifndef HAS_AIR_BAND
  if (presets[memorypos].band == BAND_AIR) return true;                                           // This build can not tune there
#endif
  return false;
}

bool IsFrequencyUsed(unsigned int freq) {
  for (byte x = scanstart; x <= scanstop; x++) {
    if ((presets[x].band == BAND_FM || presets[x].band == BAND_OIRT) && presets[x].frequency == freq) return true;
  }
  return false;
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
  if (spispeed == SPI_SPEED_AUTO) tft.setSPISpeed(50);
#endif
  radio.clearRDS(fullsearchrds);

  if (IsStationEmpty()) {
    memoryposstatus = MEM_DARK;
    return;
  }
  memoryposstatus = MEM_NORMAL;

  byte presetDemod = presets[memorypos].demod;
  bool presetMode = (presets[memorypos].band == BAND_SW && (presetDemod <= DEMOD_SAM || presetDemod == DEMOD_PSK)) || (presets[memorypos].band == BAND_AIR && presetDemod <= DEMOD_WFM);
  if (presetMode) {                                                                             // A memory without a mode keeps the one of the band
    if (presets[memorypos].band == BAND_AIR) radio.demodAIR = presetDemod; else radio.demod = presetDemod;
    EEPROM.writeByte(presets[memorypos].band == BAND_AIR ? EE_BYTE_AIRDEMOD : EE_BYTE_AMDEMOD, presetDemod);
  }
  if (band != presets[memorypos].band) {
    band = presets[memorypos].band;
    SelectBand();
  }
  radio.amOnly = band == BAND_LW || band == BAND_MW;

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
      if (FineActive()) radio.SetFreqFine(frequency_SW, presets[memorypos].fine % 100); else radio.SetFreqAM(frequency_SW);
      break;
#ifdef HAS_AIR_BAND
    case BAND_AIR:
      frequency_AIR = presets[memorypos].frequency;
      if (FineActive()) radio.SetFreqFine(frequency_AIR, presets[memorypos].fine % 100); else radio.SetFreqAIR(frequency_AIR);
      break;
#endif
  }

  if (band == BAND_FM || band == BAND_OIRT) {
    StereoToggle = presets[memorypos].ms;
    if (!StereoToggle) {
      Stereostatusold = false;
      drawIcon(32, 5, Stereo, 32, 22, BackgroundColor);
      drawIcon(38, 5, Mono, 22, 22, SecondaryColor);
    } else {
      Stereostatusold = false;
      drawIcon(38, 5, Mono, 22, 22, BackgroundColor);
      drawIcon(32, 5, Stereo, 32, 22, GreyoutColor);
    }
  }

  RDSSpyReset();
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");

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

  if (presetMode || !SSBActive()) BWset = presets[memorypos].bw;                                // Old memories have no mode and an AM filter
  doBW();
  if (band > BAND_GAP) updateiMS();                                                             // The mode may have changed
  memtune = true;
  memreset = true;
  rdsflagreset = false;
  findMemoryAF = true;
  ShowFreq(0);
}

void ShowFreq(int mode) {
  if (!setupmode) {
    if (band != BAND_FM && band != BAND_OIRT && band != BAND_AIR) {
      if (!SSBActive() && freqold < 2000 && frequency_AM >= 2000 && stepsize == 0) if (frequency_AM != FREQ_SW_END && freqold != FREQ_LW_LOW_EDGE_MIN) radio.SetFreqAM(2000);
      if (!SSBActive() && freqold >= 2000 && frequency_AM < 2000 && stepsize == 0) if (frequency_AM != FREQ_LW_LOW_EDGE_MIN && freqold != FREQ_SW_END) radio.SetFreqAM(1998);
    }
  }

  if (band > BAND_GAP) {
    switch (band) {
      case BAND_LW: frequency_AM = frequency_LW; break;
      case BAND_MW: frequency_AM = frequency_MW; break;
      case BAND_SW: frequency_AM = frequency_SW; break;
#ifdef HAS_AIR_BAND
      case BAND_AIR: frequency_AM = frequency_AIR; break;
#endif
    }

    if (!screenmute) {
      FrequencySprite.fillSprite(BackgroundColor);

      LoadFrequencyFont();

      FrequencySprite.setTextDatum(TR_DATUM);
      FrequencySprite.setTextColor(FreqColor, FreqColorSmooth, false);
      if (TenHzActive() || (band == BAND_AIR && (FineActive() || AirFineMode()))) {             // More than six digits need a smaller font; VHF AM and NFM have the same
        char digits[4];
        snprintf(digits, sizeof(digits), "%02u", radio.fine);
        if (!TenHzActive()) digits[1] = 0;
        unsigned int shown = frequency_AM;
        if (band == BAND_AIR && Demod() == DEMOD_AM && !AirHundredHz()) {                       // SetFreqAIR() tunes 8 as 8.3 kHz and 17 as 16.7 kHz
          unsigned int part = frequency_AM % FREQ_AIR_CHANNEL;
          digits[0] = part == 8 ? '3' : part == 17 ? '7' : '0';
          digits[1] = 0;
          if (part == 17) shown--;
        }
        FrequencySprite.unloadFont();
        FrequencySprite.loadFont(FONT48);
        FrequencySprite.drawString((band == BAND_AIR ? AirFrequencyText(shown) : String(frequency_AM) + ".") + digits, 198, 10);
      } else if (band == BAND_AIR) {
        FrequencySprite.drawString(AirFrequencyText(frequency_AM) + " ", 218, -6);
      } else {
        FrequencySprite.drawString(String(frequency_AM) + (SSBActive() ? "." + String(radio.fine / 10) : "") + " ", 218, -6);
      }
      FrequencySprite.unloadFont();
      FrequencySprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
      FrequencySprite.setTextDatum(TL_DATUM);
      FrequencySprite.loadFont(FONT16);

      if (band == BAND_SW && showSWMIBand && !(SSBActive() && frequency_AM >= 10000)) {       // No room next to 14200.0
        DivdeSWMIBand();
        updateSWMIBand();
      }

      FrequencySprite.unloadFont();
      FrequencySprite.pushSprite(46, 46);

      static byte layoutold = 255;                                                              // The marks follow the font: another mode, another number of digits
      byte layout = (TenHzActive() ? 2 : 0) | (FineActive() || (band == BAND_AIR && AirFineMode()) ? 1 : 0);
      if (layout != layoutold) {
        layoutold = layout;
        ShowStepSize();
      }
    }

    freqold = frequency_AM;
  } else {
    unsigned int freq = 0;
    if (band == BAND_FM) freq = frequency + ConverterSet * 100;
    if (band == BAND_OIRT) freq = frequency_OIRT;
    static String freqtextold;
    String text = FMFrequencyText(freq);

    if (!screenmute) {
      if (advancedRDS) {
        for (int i = 0; i < 33; i++) tft.fillCircle((6 * i) + 10, 133, 2, GreyoutColor);
        tftReplace(ARIGHT, freqtextold, text, 273, 35, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
        freqold = freq;
        freqtextold = text;
      } else if (afscreen) {
        tftReplace(ARIGHT, freqtextold, text, 290, 201, BWAutoColor, BWAutoColorSmooth, BackgroundColor, 16);
        freqold = freq;
        freqtextold = text;
      } else {
        LoadFrequencyFont();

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
            if (KHzShown()) {                                                                   // Six digits need a smaller font, the same as for SSB
              FrequencySprite.unloadFont();
              FrequencySprite.loadFont(FONT48);
              FrequencySprite.drawString(text, 198, 10);
            } else {
              FrequencySprite.drawString(text + " ", 218, -6);
            }
            freqold = freq;
            static bool khzold = false;
            if (text.length() != freqtextold.length() || KHzShown() != khzold) ShowStepSize();  // The marks move along with the digits
            khzold = KHzShown();
            freqtextold = text;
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

  if (spispeed == SPI_SPEED_AUTO) setAutoSpeedSPI();
  rdsreset = true;
  licold = 254;
  ECCold = 253;
  afmethodBold = false;
  aid_counterold = 0;
  dropout = false;

  if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
    if (band == BAND_FM) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";freq=" + String(frequency * 10 + radio.getKHz(frequency)) + "000");
    } else if (band == BAND_OIRT) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";freq=" + String(frequency_OIRT * 10 + radio.getKHz(frequency_OIRT)) + "000");
    } else {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";freq=" + String(frequency_AM) + "000");
    }
    Udp.endPacket();
  }
  tuningtimer = millis();

  if (!rdsflagreset && !screenmute && !afscreen && !rdsstatscreen && !TextShown()) {           // CW and RTTY have their text on the radiotext row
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
    if (!SpectrumCovers() && millis() - SNRupdatetimer >= TIMER_SNR_TIMER) {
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
        byte MPprint = constrain(map(MP, 0, 1000, 0, 99), 0, 99);

        if (MPprint != MPold) {
          tftReplace(ARIGHT, String(MPold), (band < BAND_GAP ? String(MPprint) : "--"), 299, 165, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
          MPold = MPprint;
        }

        byte USprint = constrain(map(US, 0, 1000, 0, 99), 0, 99);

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

    if (!SpectrumCovers() && (SStatusprint > (SStatusold + 3) || SStatusprint < (SStatusold - 3))) {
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

        if (band < BAND_GAP || (band == BAND_AIR && radio.demodAIR == DEMOD_WFM)) {
          DisplayedSignalSegments = constrain(map(SStatus / 10, 0, 70, 0, 100), 0, 87);
        } else {
          // S9 is 50 uV (34 dBuV) and an S point is 6 dB, on VHF too: with the table for above 30 MHz (S9 at 14 dBuV) the
          // noise of this tuner alone reads S6 to S7. A segment is 1 dB and the mark of S9 is at segment 57
          DisplayedSignalSegments = constrain((SStatus + 230) / 10, 0, 87);
        }

        // 87 segments: one colour up to 25 %, a gradient to 60 %, the other colour above
        HSV hsv1 = RGB565toHSV(BarInsignificantColor);
        HSV hsv2 = RGB565toHSV(BarSignificantColor);

        int gradientStart = (87 * 25) / 100;
        int gradientEnd = (87 * 60) / 100;

        for (int i = 0; i < min(DisplayedSignalSegments, gradientStart); i++) {
          tft.fillRect(16 + 2 * i, 105, 2, 6, BarInsignificantColor);
        }

        if (DisplayedSignalSegments > gradientStart) {
          for (int i = gradientStart; i < min(DisplayedSignalSegments, gradientEnd); i++) {
            float h = map(i, gradientStart, gradientEnd, hsv1.h, hsv2.h);
            float s = map(i, gradientStart, gradientEnd, hsv1.s * 100, hsv2.s * 100) / 100.0;
            float v = map(i, gradientStart, gradientEnd, hsv1.v * 100, hsv2.v * 100) / 100.0;
            tft.fillRect(16 + 2 * i, 105, 2, 6, HSVtoRGB565(h, s, v));
          }
        }

        if (DisplayedSignalSegments > gradientEnd) {
          for (int i = gradientEnd; i < DisplayedSignalSegments; i++) {
            tft.fillRect(16 + 2 * i, 105, 2, 6, BarSignificantColor);
          }
        }

        int greyStart = 16 + 2 * DisplayedSignalSegments;
        int greyWidth = 2 * (87 - DisplayedSignalSegments);
        tft.fillRect(greyStart, 105, greyWidth, 6, GreyoutColor);
      }

      SStatusold = SStatusprint;
    }
  }

  if (!seek) {
    if (tuned && CN > (setextendbw ? 10 : 15) && SStatus > 300) {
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
    if (Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";RcvLevel=" + String(SStatus / 10));
      Udp.endPacket();
    }
  }
}

void ShowRDSLogo(bool status) {
  if (!screenmute) {
    if (status != RDSstatusold) {
      if (LogoAvailable()) {                                                                    // An RDS2 logo is there: the slideshow pictogram instead
        tft.fillRect(68, 5, 35, 22, BackgroundColor);
        drawIcon(70, 5, SlideshowLogo, 30, 22, status ? RDSColor : GreyoutColor);
      } else if (status) {
        drawIcon(68, 5, RDSLogo, 35, 22, RDSColor);
      } else {
        drawIcon(68, 5, RDSLogo, 35, 22, GreyoutColor);
      }
    }
    RDSstatusold = status;
  }
}

void ShowStereoStatus() {
  if (StereoToggle) {
    if (band < BAND_GAP) Stereostatus = radio.getStereoStatus(); else Stereostatus = false;
    if (Stereostatus != Stereostatusold) {
      if (Stereostatus && !screenmute) {
        drawIcon(32, 5, Stereo, 32, 22, StereoColor);
      } else {
        if (!screenmute) {
          drawIcon(32, 5, Stereo, 32, 22, GreyoutColor);
        }
      }
      Stereostatusold = Stereostatus;
    }
  }
}

void ShowOffset() {
  static bool sideband = false;                                                                 // SSB and CW have no carrier to measure: no indicator
  if (SSBActive() != sideband) {
    sideband = !sideband;
    OStatusold = OStatus + 1;
  }
  if (OStatus != OStatusold) {
    if (millis() - offsetupdatetimer >= TIMER_OFFSET_TIMER) {
      offsetupdatetimer = millis();
    } else {
      return;
    }

    // The centre dot with an arrow on either side; the lit arrow shows the way to tune
    int baseX = 13;
    int baseY = 2;
    int width = 4;
    int height = 26;

    int centerX = baseX + width / 2;
    int centerY = baseY + height / 2;

    int arrowGap = 3;                                                                           // Between the dot and the arrows
    int arrowWidth = 9;
    int leftArrowBaseX = centerX - arrowWidth - arrowGap;
    int rightArrowBaseX = centerX + arrowWidth + arrowGap;

    int arrowBaseYTop = baseY + 1;
    int arrowBaseYBottom = baseY + height - 1;

    if (sideband) {
      tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
      tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
      tft.fillCircle(centerX, centerY, 3, GreyoutColor);
      tuned = false;
    } else if (band < BAND_GAP) {
      if (OStatus < -250) {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else if (USN < 250 && WAM < 250 && OStatus > -250 && OStatus < 250 && !SQ) {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, InsignificantColor);
        tuned = true;
      } else if (OStatus > 250) {
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        tuned = false;
      }
    } else {
      if (OStatus < -2) {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, SignificantColor);
        tuned = false;
      } else if (OStatus >= -2 && OStatus <= 2 && !SQ) {
        tft.fillTriangle(leftArrowBaseX, arrowBaseYTop, centerX - arrowGap, centerY, leftArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, InsignificantColor);
        tuned = true;
      } else if (OStatus > 2) {
        tft.fillTriangle(rightArrowBaseX, arrowBaseYTop, centerX + arrowGap, centerY, rightArrowBaseX, arrowBaseYBottom, GreyoutColor);
        tft.fillCircle(centerX, centerY, 3, GreyoutColor);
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
  if (!BWtune && !freqkeypadtune && !freqBandPicker && millis() - bwupdatetimer >= TIMER_BW_TIMER) {
    bwupdatetimer = millis();
  } else {
    if (!BWtune && !freqkeypadtune && !freqBandPicker) return;
  }

  if (BW != BWOld || BWreset) {
    static String shown;
    String text = SSBActive() || (band > BAND_GAP && Demod() == DEMOD_AM) ? String(BWLabelAM(BWset)) : String(BW, DEC);   // SSB: the filter in the sound, AM: the own filters
    if (BWset == 0) tftReplace(ARIGHT, shown, text, 203, 4, BWAutoColor, BWAutoColorSmooth, BackgroundColor, 28);
    else tftReplace(ARIGHT, shown, text, 203, 4, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 28);
    shown = text;
    BWOld = BW;
    BWreset = false;
    if (wifi && remoteip != IPAddress(0, 0, 0, 0) && Udp.beginPacket(remoteip, 9030)) {
      Udp.print("from=TEF_tuner_" + String(stationlistid, DEC) + ";bandwidth=" + String(BW * 1000));
      Udp.endPacket();
    }
  }
}

void ShowModLevel() {
  if (SpectrumCovers()) return;
#ifdef ATTAKY
  if (attakyVolumeShown != 0) return;                                                           // The volume popup covers the meter
#endif
  if (showmodulation) {
    int segments;
    MStatus = (MStatus > 120) ? 120 : MStatus;

    if (seek || SQ) {
      MStatus = 0;
    }

    // FM shows the peak deviation, 0 - 100 kHz: from the patch, or else from the modulation of the tuner (100 % = 75 kHz),
    // which only sees L+R. AM shows the modulation, 0 - 120 %
    bool fm = band < BAND_GAP;
    uint16_t deviation = 0;
    static uint16_t lastDeviation = 0;
    static unsigned long deviationRead = 0;
    static bool fromPatch = false;
    if (fm && millis() - deviationRead >= 50) {                                                   // The patch keeps the peak until it is read: windows of 50 ms
      deviationRead = millis();
      fromPatch = radio.getDeviation(lastDeviation);
    }
    deviation = lastDeviation;
    if (fm && fromPatch) {
      // Noise of the demodulator counts as well: about 100 kHz at a C/N of 0, nothing from 24 dB on (measured on V205,
      // the median of 80 ms windows). Taken off as a power, as noise and programme add up
      float noise = CN >= 24 ? 0 : 1000 * powf((24 - max((int)CN, 0)) / 24.0f, 0.6f);
      deviation = CN >= 3 && deviation > noise ? sqrtf((float)deviation * deviation - noise * noise) : 0;   // Under 3 dB it is all noise
    } else if (fm) {
      deviation = MStatus * 15 / 2;
    }
    if (seek || SQ) deviation = 0;
    bool over = fm ? deviation > 750 : MStatus > 80;
    segments = fm ? constrain(map(deviation, 0, 1000, 0, 86), 0, 86) : constrain(map(MStatus, 0, 120, 0, 86), 0, 86);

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

    static int prevDisplayedSegments = -1;
    static int prevPeakhold = -1;
    if (!modLevelForceRedraw && DisplayedSegments == prevDisplayedSegments && peakholdold == prevPeakhold) {
      return;
    }
    modLevelForceRedraw = false;

    // Gradient colours, recomputed only when the theme or the band type changes
    static uint16_t modGradient[87];
    static uint16_t cachedInsigColor = 0;
    static uint16_t cachedSigColor = 0;
    static bool gradientReady = false, cachedFM = false;

    if (!gradientReady || cachedInsigColor != ModBarInsignificantColor || cachedSigColor != ModBarSignificantColor || cachedFM != fm) {
      HSV hsv1 = RGB565toHSV(ModBarInsignificantColor);
      HSV hsv2 = RGB565toHSV(ModBarSignificantColor);
      int gStart = fm ? 86 * 60 / 100 : (86 * 25) / 100;                                       // FM: from 60 to 75 kHz
      int gEnd = fm ? 86 * 75 / 100 : (86 * 60) / 100;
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
      cachedFM = fm;
      gradientReady = true;
    }

    for (int i = 0; i < DisplayedSegments; i++) {
      tft.fillRect(16 + 2 * i, 133, 2, 6, modGradient[i]);
    }

    int greyStart = 16 + 2 * DisplayedSegments;                                                   // 87 segments = x 16..189
    int greyWidth = (16 + 2 * 87) - greyStart;
    tft.fillRect(greyStart, 133, greyWidth, 6, GreyoutColor);

    int peakHoldPosition = constrain(16 + 2 * peakholdold, 16, 16 + 2 * 86);
    tft.fillRect(peakHoldPosition, 133, 2, 6, over ? ModBarSignificantColor : PrimaryColor);

    if (millis() - peakholdmillis >= 1000) {
      if (peakholdold <= DisplayedSegments || peakholdold >= 86) {
        tft.fillRect(peakHoldPosition, 133, 2, 6, GreyoutColor);
      }
    }

    prevDisplayedSegments = DisplayedSegments;
    prevPeakhold = peakholdold;
  }
}

// Tune to the AF or EON frequency under the cursor (discussion #425). An AF is the same station:
// PI, PS and RT are kept and only the AF and EON tables start over. A mapped EON frequency is
// another station, so start clean there.
void AFCursorTune() {
  uint16_t freq;
  if (band != BAND_FM || !AFCursorTarget(freq)) return;
  if (freq == 0) {                                                                              // The AF: label or a PI cell: show the full lists (discussions #987, #779)
    if (afpagenr == 1) AFBListOpen(); else EONMapOpen();
    cueConfirm();
    return;
  }
  if (freq == frequency) {
    cueConfirm();
    return;
  }
  bool isAF = afpagenr == 1;
  if (afhome == 0) afhome = frequency;
  if (!isAF) afhomeclear = true;
  frequency = freq;
  if (isAF) radio.rebuildAFEON(); else radio.clearRDS(fullsearchrds);
  radio.SetFreq(frequency);
  ShowFreq(0);
  store = true;
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
  cueConfirm();
  if (!isAF) {
    afpagenr = 1;
    BuildAFScreen();
  } else {
    ShowAFHome();
  }
}

// The start frequency sits just left of the tuned frequency while we are away from it,
// as "94.70 > 95.00". Bottom left is taken by the PI code.
void ShowAFHome() {
  static String afhomeold;
  if (screenmute || !afscreen) return;
  String text = afhome ? String(afhome / 100) + "." + (afhome % 100 < 10 ? "0" : "") + String(afhome % 100) + " >" : "";
  tftReplace(ARIGHT, afhomeold, text, 246, 201, ActiveColor, ActiveColorSmooth, BackgroundColor, 16);
  afhomeold = text;
}

void AFCursorHome() {
  if (afhome == 0 || band != BAND_FM) return;
  bool clear = afhomeclear;
  frequency = afhome;
  afhome = 0;
  afhomeclear = false;
  if (clear) radio.clearRDS(fullsearchrds);
  else if (radio.afeonrebuild) radio.afeonrebuild = false;                                      // Nothing came in on the AF, so the tables still belong to the home frequency
  else radio.rebuildAFEON();                                                                    // The tables were rebuilt for the AF, so they must follow us back
  radio.SetFreq(frequency);
  ShowFreq(0);
  store = true;
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
  cueBack();
  if (clear) {
    afpagenr = 1;
    BuildAFScreen();
  } else {
    ShowAFHome();
  }
}

// Key lock (discussion #353): MODE + BAND for 1.5 s. Local input only flashes the LOCK label and
// the squelch potmeter is not read; remote control keeps working. Not stored: a restart unlocks.
void ShowKeyLock(bool flash) {
  if (screenmute || advancedRDS || afscreen || rdsstatscreen || menu || BWtune || freqkeypadtune || freqBandPicker) return;
  int color = flash ? ActiveColor : SecondaryColor;
  tft.fillRect(2, 36, 40, 62, BackgroundColor);                                                 // Where MAN / AUTO / MEM sit
  tft.fillRoundRect(2, 58, 40, 18, 2, color);
  tftPrint(ACENTER, "LOCK", 22, 60, BackgroundColor, color, 16);
}

void KeyLockFlash() {
  ShowKeyLock(true);
  delay(200);
  ShowKeyLock(false);
}

void KeyLockToggle() {
  unsigned long start = millis();                                                               // Both must stay down for 1.5 s
  while (ReadButton(MODEBUTTON) == LOW && ReadButton(BANDBUTTON) == LOW && millis() - start < 1500) delay(10);
  if (millis() - start < 1500) {
    while (ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW) delay(50);
    return;
  }
  keylock = !keylock;
  if (keylock) cueConfirm(); else cueBack();
  memorystore = false;
  ShowTuneMode();
  while (ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW) delay(50);
  delay(100);
}

void KeyLockInput() {
  bool button = ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW || ReadButton(BWBUTTON) == LOW || ReadButton(ROTARY_BUTTON) == LOW;
  if (!button && rotary == 0) return;
  rotary = 0;
  tottimer = millis();
  if (batteryWarningActive) {
    BatteryWarningDismiss();
  } else if (screensavertriggered) {
    WakeToSleep(REVERSE);
  } else {
    unsigned long start = millis();
    while ((ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW) && millis() - start < 1000) {
      if (ReadButton(MODEBUTTON) == LOW && ReadButton(BANDBUTTON) == LOW) {
        KeyLockToggle();
        return;
      }
      delay(10);
    }
    KeyLockFlash();
  }
  while (ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW || ReadButton(BWBUTTON) == LOW || ReadButton(ROTARY_BUTTON) == LOW) delay(50);
  rotary = 0;                                                                                   // Pulses that came in meanwhile
}

void showAutoSquelch(bool mode) {
  drawIcon(223, 145, AutoSQ, 18, 18, mode ? PrimaryColor : BackgroundColor);
}

// EON traffic announcement switching (discussion #411): when another network of the tuned station
// starts an announcement and its frequency is known, tune there and come back afterwards.
void EONTATune(int freq) {
  radio.clearRDS(fullsearchrds);
  frequency = freq;
  radio.SetFreq(frequency);
  ShowFreq(0);
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("T" + String((frequency + ConverterSet * 100) * 10 + radio.getKHz(frequency)) + "\n");
}

void EONTAReturn() {
  eontaactive = false;
  eontacooldown = millis();                                                                     // No ping-pong on a flapping TA flag
  EONTATune(eontahome);
}

void doEONTA() {
  if (band != BAND_FM) {
    radio.rds.eonTA = false;
    eontaactive = false;
    return;
  }

  if (!eontaactive) {
    if (!radio.rds.eonTA) return;
    int target = radio.rds.eonTAfreq;
    uint16_t pi = radio.rds.eonTApi;
    radio.rds.eonTA = false;
    if (!eontaswitch || seek || scandxmode || memorystore || afscreen || rdsstatscreen) return;
    if ((tunemode == TUNE_MEM && pisquelch) || !radio.rds.piLocked || target == frequency) return;
    if (millis() - eontacooldown < 30000) return;
    eontahome = frequency;
    eontatarget = target;
    eontapi = pi;
    eontaactive = true;
    eontastart = millis();
    eontardstimer = millis();
    EONTATune(target);
    return;
  }

  if (frequency != eontatarget) {                                                               // Tuned away by the user, a scan or a remote: stay there
    eontaactive = false;
    eontacooldown = millis();
    return;
  }

  unsigned long away = millis() - eontastart;
  if (radio.rds.hasRDS) eontardstimer = millis();
  bool announcement = radio.rds.hasTA || radio.rds.stationTypeCode == 31;
  bool taread = radio.rds.taTimer != 0;                                                         // The TA flag is only read from a clean group 0
  bool back = false;
  if (radio.rds.piLocked && radio.rds.correctPI != eontapi) back = true;                         // Another station on that frequency
  else if (!radio.rds.piLocked && away > 3000) back = true;                                     // Nothing confirmed there
  else if (radio.rds.piLocked && away > 3000 && taread && !announcement) back = true;           // Announcement is over
  else if (away > 10000 && millis() - radio.rds.taTimer > 10000) back = true;                  // No clean TA reading for 10 s: reception too poor to see the end
  else if (millis() - eontardstimer > 5000) back = true;                                        // RDS lost
  else if (away > 180000) back = true;                                                          // Watchdog
  if (back) EONTAReturn();
}

// SSB, CW and NFM: the level of the squelch knob in 0.1 dBuV, -1000 when the squelch does not work that way
int ModeSquelchLevel() {
  if (band < BAND_GAP || !(SSBActive() || NFMActive()) || RTTYActive() || PSKActive()) return -1000;
  if (!usesquelch || autosquelch || XDRGTKUSB || XDRGTKTCP || Squelch == -100 || Squelch == 0) return -1000;
  return Squelch;                                                                               // At the top, ST, it stays closed
}

// SSB has no carrier, so the level falls between the words. The level is averaged, so peaks of noise do not open the
// squelch, it closes 3 dB below where it opens and stays open a while after the last word: 1 s for SSB and CW, 0.3 s
// for NFM.
static bool ModeSquelchOpen(int level) {
  static unsigned long heard = 0, last = 0;
  static float average = 0;
  static bool open = true;
  if (millis() - last > 500) average = SStatus;                                                 // Not used for a while: start again
  last = millis();
  average += (SStatus - average) * 0.2f;
  if (average >= level - (open ? 30 : 0)) heard = millis();
  open = millis() - heard < (NFMActive() ? 300UL : 1000UL);
  return open;
}

void doSquelch() {
  // PI squelch (discussion #421): on a memory channel with a stored PI the audio only opens
  // when that PI is confirmed. Another PI mutes at once, RDS loss mutes after a short hold.
  static unsigned long pilosttimer;
  static bool pishown;
  bool piactive = pisquelch && tunemode == TUNE_MEM && band < BAND_GAP && presets[memorypos].RDSPI[0] != '\0';
  bool piblock = false;
  if (piactive) {
    uint16_t storedPI = (uint16_t)strtol(presets[memorypos].RDSPI, NULL, 16);
    if (radio.rds.hasRDS) pilosttimer = millis();
    if (!radio.rds.piLocked || radio.rds.correctPI != storedPI || millis() - pilosttimer > 3000) piblock = true;
  }
  pisquelchblock = piblock;

  // The squelch box shows "PI" while the PI squelch is the reason for the mute. Squelchold is
  // set to -2 whenever the main screen is rebuilt, so that is the cue to draw it again.
  bool mainscreen = !screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker && !menu;
  if (piblock && mainscreen && (!pishown || Squelchold == -2)) {
    if (language == LANGUAGE_CHS) SquelchSprite.loadFont(FONT16_CHS); else SquelchSprite.loadFont(FONT16);
    SquelchSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
    SquelchSprite.fillSprite(BackgroundColor);
    SquelchSprite.drawString("PI", 0, 0);
    if (!SpectrumCovers()) SquelchSprite.pushSprite(223, 147);
    SquelchSprite.unloadFont();
    pishown = true;
    Squelchold = -3;
  } else if (!piblock && pishown) {
    pishown = false;
    Squelchold = -2;                                                                            // Bring the normal squelch indication back
    if (autosquelch && mainscreen) {
      if (!SpectrumCovers()) tft.fillRect(223, 147, 27, 19, BackgroundColor);
      showAutoSquelch(true);
    }
  }

#ifdef ATTAKY                                                                                   // No squelch potentiometer, the menu level is the squelch
  if (!XDRGTKUSB && !XDRGTKTCP && usesquelch && !autosquelch) Squelch = SquelchLevelValue();
#else
  if (!XDRGTKUSB && !XDRGTKTCP && usesquelch && !autosquelch && (fixedsquelch || !keylock)) Squelch = fixedsquelch ? SquelchLevelValue() : map(analogRead(PIN_POT), 0, 4095, -100, 920);
#endif
  if (Squelch < - 800) Squelch = -100;
  if (Squelch > 900) Squelch = 920;

  if (unit == 0) SquelchShow = Squelch / 10;
  if (unit == 1) SquelchShow = ((Squelch * 100) + 10875) / 1000;
  if (unit == 2) SquelchShow = round((float(Squelch) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0) / 10;

  if (autosquelch) {
    if (band < BAND_GAP) {
      if ((USN < fmscansens * 30) && (WAM < 230) && (OStatus < 100 && OStatus > -100) && (!scandxmode || !scanmute) && !piblock) {
        if (SQ || BWreset) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          autosquelchtimer = millis();
          SQ = false;
        }
      } else {
        if ((!SQ || BWreset) && (millis() >= autosquelchtimer + 1000)) {
          radio.setMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          autosquelchtimer = millis();
          SQ = true;
        }
      }
    } else {
      if (AMSignalPresent() && (!scandxmode || !scanmute)) {
        if (!seek) radio.setUnMute();
        if (!screenmute && !seek) {
          drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
        }
        SQ = false;
      } else {
        radio.setMute();
        if (!screenmute && !seek) {
          drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
        }
        SQ = true;
      }
    }
  } else {
    if (language == LANGUAGE_CHS) SquelchSprite.loadFont(FONT16_CHS); else SquelchSprite.loadFont(FONT16);

    if (!XDRGTKUSB && !XDRGTKTCP && usesquelch && (!scandxmode || !scanmute)) {
      if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !piblock) {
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
          if (!SpectrumCovers()) SquelchSprite.pushSprite(223, 147);
          Squelchold = Squelch;
        }
      }
    }

    if ((XDRGTKUSB || XDRGTKTCP) && (!scandxmode || !scanmute)) {
      if (!XDRMute) {
        if (Squelch != -1) {
          if ((Squelch < SStatus || Squelch == -100 || Squelch == 0) && !piblock) {
            if (!seek) radio.setUnMute();
            if (!screenmute && !seek) {
              drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
            }
            SQ = false;
          } else {
            radio.setMute();
            if (!screenmute && !seek) {
              drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
            }
            SQ = true;
          }
        } else {
          if (Stereostatus && !piblock) {
            radio.setUnMute();
            if (!screenmute && !seek) {
              drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
            }
            SQ = false;
          } else {
            radio.setMute();
            if (!screenmute && !seek) {
              drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
            }
            SQ = true;
          }
        }
        if (!screenmute && usesquelch && !advancedRDS && !afscreen && !rdsstatscreen && !piblock) {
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
            if (!SpectrumCovers()) SquelchSprite.pushSprite(223, 147);
            Squelchold = Squelch;
          }
        }
      }
    } else if (usesquelch && (!scandxmode || !scanmute)) {
      int modeLevel = ModeSquelchLevel();
      if (modeLevel > -1000) {
        if (ModeSquelchOpen(modeLevel) && !piblock) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          SQ = false;
        } else {
          radio.setMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          SQ = true;
        }
      } else if (Squelch != 920) {
        if ((Squelch < SStatus || Squelch == -100 || Squelch == 0) && !piblock) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          SQ = false;
        } else {
          radio.setMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          SQ = true;
        }
      } else {
        if (Stereostatus && !piblock) {
          if (!seek) radio.setUnMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
          }
          SQ = false;
        } else {
          radio.setMute();
          if (!screenmute && !seek) {
            drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
          }
          SQ = true;
        }
      }
    } else if (!scandxmode || !scanmute) {
      // No signal squelch in use, so the PI squelch drives the mute on its own
      static bool piblockold;
      if (piblock != piblockold) {
        if (piblock) radio.setMute(); else if (!seek) radio.setUnMute();
        if (!screenmute && !seek) drawIcon(249, 4, Speaker, 28, 24, piblock ? PrimaryColor : GreyoutColor);
        SQ = piblock;
        piblockold = piblock;
      }
    }
  }
  SquelchSprite.unloadFont();
}

// AM, USB, LSB, NFM or CW. The air band has its own setting.
byte &Demod() {
  if (band == BAND_AIR) return radio.demodAIR;
  if (band == BAND_SW) return radio.demod;
  if (radio.demodLM != DEMOD_SAM || !radio.hasSAM()) radio.demodLM = DEMOD_AM;                  // LW and MW: AM or SAM
  return radio.demodLM;
}

// VHF with the FM part of the tuner
bool WFMActive() {
  return band == BAND_AIR && radio.demodAIR == DEMOD_WFM;
}

// The tuner is in FM: the FM bands, and WFM on VHF
bool FMTuned() {
  return band < BAND_GAP || WFMActive();
}

// The modes of the bandwidth selector on this band, in the order of the buttons after the four filters. There are
// eight places: PSK31 is on SW only, WFM on VHF only.
static byte SelectorList(byte *list) {
  static const byte all[] = {DEMOD_AM, DEMOD_SAM, DEMOD_USB, DEMOD_LSB, DEMOD_CW, DEMOD_RTTY, DEMOD_PSK, DEMOD_NFM, DEMOD_WFM};
  byte count = 0;
  if (band < BAND_GAP) return 0;
  for (byte mode : all) {
    if ((band == BAND_LW || band == BAND_MW) && mode != DEMOD_AM && mode != DEMOD_SAM) continue;
    if ((mode == DEMOD_SAM && !radio.hasSAM()) || (mode == DEMOD_PSK && !radio.hasToneFilter())) continue;   // These need the patch for it
    if (mode == (band == BAND_AIR ? DEMOD_PSK : DEMOD_WFM)) continue;
    list[count++] = mode;
  }
  return count;
}

// The mode of a button after the filters, 255 for none
byte SelectorMode(byte index) {
  byte list[9];
  return index < SelectorList(list) ? list[index] : 255;
}

#ifdef HAS_AIR_BAND
// VHF: the air band, 108.100 - 137 MHz, is AM with channels of 8.33 kHz, the rest NFM with 12.5 kHz. Tuning from one
// part to the other changes the mode, within a part every mode can be chosen. Returns the frequency on the new raster.
static bool AirBandPart(unsigned long freq) {
  return freq >= 108100 && freq <= 137000;
}

unsigned long AirModeFollow(unsigned long before, unsigned long freq, bool up) {                // Both in 10 Hz
  if (band != BAND_AIR || AirBandPart(before / 100) == AirBandPart(freq / 100)) return freq;
  if (AirBandPart(freq / 100)) {
    radio.demodAIR = DEMOD_AM;
    airstepsize = true;
    EEPROM.writeByte(EE_BYTE_AIRSTEPSIZE, airstepsize);
    freq = AirChannel(freq / 100) * 100L;
  } else {
    radio.demodAIR = DEMOD_NFM;
    freq = up ? (freq + 1249) / 1250 * 1250 : freq / 1250 * 1250;
  }
  EEPROM.writeByte(EE_BYTE_AIRDEMOD, radio.demodAIR);
  BWset = BWsetOfBand();
  return freq;
}

// After AirModeFollow(): the filter and the name of the mode
void AirModeShow() {
  doBW();
  updateBW();
  updateiMS();                                                                                  // NR is not there in NFM
  updateEQ();
}
#endif

// Every band keeps its own filter, and SW and VHF one for each kind of mode. LW and MW are AM only.
// The bytes of SW were there before; a band without its own byte yet starts with the choice of SW.
static const uint16_t BWAddress[BW_PLACES][BW_KINDS] = {
  {EE_BYTE_BWSET_LW, 0, 0, 0},
  {EE_BYTE_BWSET_MW, 0, 0, 0},
  {EE_BYTE_BWSET_AM, EE_BYTE_BWSET_SSB, EE_BYTE_BWSET_CW, EE_BYTE_BWSET_NFM},
  {EE_BYTE_BWSET_AIR, EE_BYTE_BWSET_AIR_SSB, EE_BYTE_BWSET_AIR_CW, EE_BYTE_BWSET_AIR_NFM}
};
static const byte BWDefault[BW_KINDS] = {2, 3, 1, 4};                                           // AM 4 kHz, SSB 2.7, CW 1.5, NFM the widest

static byte BWPlace() {
  return band == BAND_LW ? 0 : band == BAND_MW ? 1 : band == BAND_AIR ? 3 : 2;
}

static byte BWKind() {
  return NFMActive() ? 3 : TextActive() ? 2 : SSBActive() ? 1 : 0;                              // RTTY has the filter of CW
}

void BWLoad() {
  for (byte k = 0; k < BW_KINDS; k++) {
    for (byte p : {2, 3, 0, 1}) {                                                                // SW first, the others can follow it
      byte value = BWAddress[p][k] ? EEPROM.readByte(BWAddress[p][k]) : 0;
      if (value < 1 || value > (k == 0 ? AM_FILTERS : 4)) value = p == 3 && k == 0 ? 4 : p != 2 && BWsets[2][k] ? BWsets[2][k] : BWDefault[k];
      BWsets[p][k] = value;
    }
  }
}

// The stored bandwidth for what is on
byte &BWsetOfBand() {
  return BWsets[BWPlace()][BWKind()];
}

static void SaveBWsetOfBand() {
  if (BWAddress[BWPlace()][BWKind()]) EEPROM.writeByte(BWAddress[BWPlace()][BWKind()], BWsetOfBand());
}

static void SaveBWsets() {
  for (byte p = 0; p < BW_PLACES; p++) for (byte k = 0; k < BW_KINDS; k++) if (BWAddress[p][k]) EEPROM.writeByte(BWAddress[p][k], BWsets[p][k]);
}

// CW is a kind of SSB, with its own filter in the sound
bool CWActive() {
  return band > BAND_GAP && Demod() == DEMOD_CW;
}

bool RTTYActive() {
  return band > BAND_GAP && Demod() == DEMOD_RTTY;
}

bool PSKActive() {
  return band > BAND_GAP && Demod() == DEMOD_PSK;
}

// CW, RTTY and PSK31 write their text where PS, PI and radiotext are
bool TextActive() {
  return CWActive() || RTTYActive() || PSKActive();
}

// The decoders need the filter of the patch of V205; without it the boxes of PS, PI and radiotext stay
bool TextShown() {
  return TextActive() && radio.hasToneFilter();
}

bool SSBActive() {
  return band > BAND_GAP && (Demod() == DEMOD_USB || Demod() == DEMOD_LSB || Demod() == DEMOD_CW || Demod() == DEMOD_RTTY || Demod() == DEMOD_PSK);
}

bool NFMActive() {
  return band > BAND_GAP && Demod() == DEMOD_NFM;
}

// The frequency is shown and tuned in 100 Hz
bool FineActive() {
  return SSBActive() || (band == BAND_AIR && NFMActive());
}

// The step is 1 kHz on FM
bool KHzActive() {
  return finestep && stepsize == 0 && tunemode == TUNE_MAN && band < BAND_GAP && !scandxmode;
}

bool KHzShown() {
  return KHzActive() || (band < BAND_GAP && radio.getKHz(band == BAND_FM ? frequency : frequency_OIRT));
}

String FMFrequencyText(unsigned int freq) {                                                     // In 10 kHz, and with the kHz when those are in use
  char text[12];
  snprintf(text, sizeof(text), "%u.%02u", freq / 100, freq % 100);
  return String(text) + (KHzShown() ? String(radio.getKHz(band == BAND_FM ? frequency : frequency_OIRT)) : "");
}

bool TenHzActive() {
  return finestep && stepsize == 0 && tunemode == TUNE_MAN && SSBActive() && !scandxmode;
}

// VHF: AM and NFM can be tuned in 100 Hz; the AM of LW, MW and SW can not, the tuner has steps of 1 kHz there
bool AirFineMode() {
  return band == BAND_AIR && (Demod() == DEMOD_AM || Demod() == DEMOD_NFM);
}

bool AirHundredHz() {
  return finestep && stepsize == 0 && tunemode == TUNE_MAN && AirFineMode() && !scandxmode;
}

void updateBW() {
  if (BWset == 0) {
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !screenmute && !advancedRDS && !afscreen && !rdsstatscreen) {
      tft.fillRoundRect(248, 36, 69, 18, 2, SecondaryColor);
      tftPrint(ACENTER, "AUTO BW", 282, 38, BackgroundColor, SecondaryColor, 16);
    }
    radio.setFMABandw();
  } else {
    if (!BWtune && !freqkeypadtune && !freqBandPicker && !screenmute && !advancedRDS && !afscreen && !rdsstatscreen) {
      bool demod = band > BAND_GAP;                                                               // The AM bands show the mode here
      uint16_t color = demod ? SecondaryColor : GreyoutColor;
      tft.fillRoundRect(248, 36, 69, 18, 2, color);
      tftPrint(ACENTER, demod ? DemodNames[Demod()] : "AUTO BW", 282, 38, BackgroundColor, color, 16);
    }
  }
}

void updateiMS() {
  if (band > BAND_GAP && Demod() != DEMOD_NFM && Demod() != DEMOD_WFM) {                         // The AM bands show the noise reduction here
    if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
      uint16_t color = radio.nr ? SecondaryColor : GreyoutColor;
      tft.fillRoundRect(249, 57, 30, 18, 2, color);
      tftPrint(ACENTER, "NR", 265, 59, BackgroundColor, color, 16);
    }
  } else if (band > BAND_GAP) {                                                                 // NFM and WFM: nothing there
    if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) tft.fillRect(249, 57, 30, 18, BackgroundColor);
  } else if (band < BAND_GAP) {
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
  } else if (!screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
    drawCodetect(false);
  }
}

// AM has no EQ: on LW, MW and SW its place shows the co-channel detector
bool codetectShown = false;

void drawCodetect(bool on) {
  if (band == BAND_AIR) {                                                                       // VHF has no detector and no EQ
    tft.fillRect(287, 57, 30, 18, BackgroundColor);
    codetectShown = false;
    return;
  }
  tft.fillRoundRect(287, 57, 30, 18, 2, on ? SecondaryColor : GreyoutColor);
  tftPrint(ACENTER, "CO", 301, 59, BackgroundColor, on ? SecondaryColor : GreyoutColor, 16);
  codetectShown = on;
}

void updateCodetect() {
  if (band > BAND_GAP && band != BAND_AIR) {
    bool on = WAM && Demod() == DEMOD_AM;                                                       // The detector looks at an AM carrier
    if (on != codetectShown) drawCodetect(on);
  }
}

void updateSWMIBand() {
  if (SWMIBandPos != SW_MI_BAND_GAP) {
    FrequencySprite.drawString(SWMIBandstring + " ", 0, 0);
    beepresetstart = true;
    if (audiofeedback && beepresetstop) {
      EdgeBeeper();
      beepresetstop = false;
    }
  } else {
    beepresetstop = true;
    if (audiofeedback && beepresetstart) {
      EdgeBeeper();
      beepresetstart = false;
    }
  }
}

void doBW() {
  if (band < BAND_GAP) {
    if (BWset > FM_FILTERS) BWset = 0;
    if (BWset) radio.setFMBandw(FMWidths[BWset]);
    BWsetFM = BWset;
    if (!BWtune && !XDRGTKUSB && !XDRGTKTCP) EEPROM.writeByte(EE_BYTE_BWSET_FM, BWsetFM);   // Remote clients do not overwrite the stored setting

    if ((XDRGTKUSB || XDRGTKTCP) && !XDRScan) {
      DataPrint("W" + String(FMWidths[BWset] * 1000UL) + "\n");
    }
  } else {
    if (WFMActive()) {                                                                         // The filter of FM follows the signal
      radio.setFMABandw();
      updateBW();
      BWreset = true;
      return;
    }
    if (NFMActive() && (BWset < 1 || BWset > 4)) BWset = 4;
    if (SSBActive() && (BWset < 1 || BWset > 4)) BWset = TextActive() ? 1 : 3;
    if (Demod() == DEMOD_AM) {
      if (BWset < 1 || BWset > AM_FILTERS) BWset = 1;
    } else if (BWset > 4) {                                                                        // Left from AM: the nearest of 3, 4, 6 and 8 kHz
      uint16_t width = radio.amFilterWidth(BWset);
      BWset = width >= 70 ? 4 : width >= 50 ? 3 : width >= 35 ? 2 : 1;
    }

    if (band > BAND_GAP && Demod() == DEMOD_SAM) {
      radio.setSSBBandw(4);                                                                       // No low pass in the sound, the AM filter below
      static const int width[] = {3000, 4000, 6000, 8000};
      int offset = width[constrain(BWset, 1, 4) - 1] / 2 - 700;                                   // One sideband: the carrier just inside the filter
      if (offset != radio.samOffset) {
        radio.samOffset = offset;
        if (radio.samSide) RetuneAM();
      }
    }
    if (SSBActive()) {
      bool narrow = TextActive() && radio.hasToneFilter();                                         // CW and RTTY: 200 Hz, 1.5, 2.1 and 2.7 kHz
      radio.setCWNarrow(narrow && BWset == 1);
      radio.setSSBBandw(narrow ? max(BWset - 1, 1) : BWset);
    } else {
      radio.setAMFilter(BWset);
    }
    BWsetOfBand() = BWset;
    if (!BWtune && !XDRGTKUSB && !XDRGTKTCP) SaveBWsetOfBand();
  }
  updateBW();
  BWreset = true;
  if (!BWtune) EEPROM.commit();
}

// Bandwidth selector. Cursor positions: FM 1 - 21 filters (28 - 48 kHz are own filters, then 56 - 311 kHz), 22 auto,
// 23 iMS, 24 EQ, 25 OK, in 5 columns. The AM bands: 1 - 14 filters on small buttons (AM has them all, the other modes 4),
// 15 - 22 the modes, 23 - 29 the settings of the mode, 30 OK, in 4 columns. In SSB the filter is always 3 kHz.
// On FM the filter under the cursor is applied at once, on the AM bands only on a push. A push
// confirms, saves and closes (except on iMS and EQ); MODE closes and restores what it opened with.
static void BWSelectorPositionCue() {
  const byte last = BWSelectorOK();
  byte count = 0, index = 0;
  if (!BWSlotUsed(BWsettemp)) return;
  for (byte i = 1; i <= last; i++) {
    if (!BWSlotUsed(i)) continue;
    if (i == BWsettemp) index = count;
    count++;
  }
  cuePosition(index, count);
}

void BWSelectorOpen() {
  BWsetOpen = BWset;
  memcpy(BWsetsOpen, BWsets, sizeof(BWsets));
  nrOpen = radio.nr;
  samSideOpen = radio.samSide;
  rttyModeOpen = rttyMode;
  pitchOpen = radio.cwPitch;
  finestepOpen = finestep;
  cwReverseOpen = radio.cwReverse;
  rttyReverseOpen = rttyReverse;
  agcFastOpen = agcFast;
  demodOpen = Demod();
  iMSsetOpen = iMSset;
  EQsetOpen = EQset;
  BuildBWSelector();
  freq_in = 0;
  BWtune = true;
  cueOpen();
  BWSelectorPositionCue();
}

void RetuneAM() {
#ifdef HAS_AIR_BAND
  if (band == BAND_AIR) {
    radio.SetFreqAIR(frequency_AIR);
    return;
  }
#endif
  radio.SetFreqAM(frequency_AM);
}

// The filters of AM by width; the choice (BWset) keeps 1 - 4 for 3, 4, 6 and 8 kHz
static const byte amFilterOrder[AM_FILTERS] = {5, 6, 7, 1, 8, 2, 9, 10, 3, 11, 4, 12, 13, 14};

byte BWSelectorOK() {
  return band < BAND_GAP ? BW_FM_OK : BW_AM_OK;
}

// The number of filter buttons
static byte BWFilters() {
  return band < BAND_GAP ? FM_FILTERS : Demod() == DEMOD_AM ? AM_FILTERS : 4;
}

// The filter (BWset) of a cursor position and back; on FM auto counts as one
static byte BWOfPosition(byte sel) {
  if (band < BAND_GAP) return sel == BW_FM_AUTO ? 0 : sel <= 5 ? FM_FILTERS + 1 - sel : sel - 5;   // The own filters first, narrowest in front
  return Demod() == DEMOD_AM ? amFilterOrder[constrain(sel, 1, AM_FILTERS) - 1] : sel;
}

byte BWPosition(byte filter) {
  if (band < BAND_GAP) return filter == 0 || filter > FM_FILTERS ? BW_FM_AUTO : filter > 16 ? FM_FILTERS + 1 - filter : filter + 5;
  if (Demod() == DEMOD_AM) for (byte i = 0; i < AM_FILTERS; i++) if (amFilterOrder[i] == filter) return i + 1;
  return constrain(filter, 1, 4);
}

// The mode of a cursor position on the AM bands, 255 for none
byte BWSelectorModeAt(byte sel) {
  return band > BAND_GAP && sel >= BW_AM_MODE && sel < BW_AM_OPTION ? SelectorMode(sel - BW_AM_MODE) : 255;
}

// Where a button is. FM: 5 x 5. The AM bands: two rows of 7 small buttons for the filters, then 4 rows of 4
void BWButtonRect(byte sel, int &x, int &y, int &w, int &h) {
  byte index = sel - 1;
  if (band < BAND_GAP) {
    x = 6 + index % 5 * 63;
    y = 35 + index / 5 * 40;
    w = 56;
    h = 30;
  } else if (sel < BW_AM_MODE) {
    x = 6 + index % 7 * 268 / 6;
    y = 35 + index / 7 * 33;
    w = 40;
    h = 28;
  } else {
    index = sel - BW_AM_MODE;
    x = 6 + index % 4 * 80;
    y = 101 + index / 4 * 33;
    w = 70;
    h = 28;
  }
}

// Settings of the mode that is on, from button 13: gain control, CW pitch and reverse, noise reduction, the
// sideband of SAM, the speed of RTTY and the search for a CW or PSK31 signal. The squelch is the knob.
enum { OPTION_NONE, OPTION_AGC, OPTION_PITCH, OPTION_REVERSE, OPTION_NR, OPTION_SIDE, OPTION_SPEED, OPTION_SEARCH };

byte BWOption(byte sel) {
  if (band < BAND_GAP || sel < BW_AM_OPTION || sel >= BW_AM_OK) return OPTION_NONE;
  static const byte am[] = {OPTION_NR}, sam[] = {OPTION_NR, OPTION_SIDE}, ssb[] = {OPTION_AGC, OPTION_NR},
                    cw[] = {OPTION_AGC, OPTION_PITCH, OPTION_REVERSE, OPTION_NR, OPTION_SEARCH},
                    rtty[] = {OPTION_AGC, OPTION_REVERSE, OPTION_SPEED, OPTION_NR}, psk[] = {OPTION_AGC, OPTION_NR, OPTION_SEARCH};

  const byte *list = nullptr;
  byte count = 0, i = sel - BW_AM_OPTION;
  switch (Demod()) {
    case DEMOD_AM: list = am; count = sizeof(am); break;
    case DEMOD_SAM: list = sam; count = sizeof(sam); break;
    case DEMOD_USB: case DEMOD_LSB: list = ssb; count = sizeof(ssb); break;
    case DEMOD_CW: list = cw; count = sizeof(cw); break;
    case DEMOD_RTTY: list = rtty; count = sizeof(rtty); break;
    case DEMOD_PSK: list = psk; count = sizeof(psk); break;
  }
  if (!radio.hasToneFilter() && (Demod() == DEMOD_CW || Demod() == DEMOD_RTTY)) count = min(count, (byte)4);   // No search without the filter
  return i < count ? list[i] : OPTION_NONE;
}

// A button that is there: the filters and modes, the settings and OK
bool BWSlotUsed(byte sel) {
  if (sel < 1 || sel > BWSelectorOK()) return false;
  if (sel == BWSelectorOK() || sel <= BWFilters()) return true;
  if (band < BAND_GAP) return sel <= BW_FM_EQ;
  return BWSelectorModeAt(sel) != 255 || BWOption(sel) != OPTION_NONE;
}

static String BWOptionLabel(byte option) {
  switch (option) {
    case OPTION_AGC: return agcFast ? "AGC fast" : "AGC slow";
    case OPTION_PITCH: return String(radio.cwPitch) + " Hz";
    case OPTION_REVERSE: return "REV";
    case OPTION_NR: return "NR";
    case OPTION_SIDE: return radio.samSide == 1 ? "Upper SB" : radio.samSide == 2 ? "Lower SB" : "Both SB";
    case OPTION_SPEED: return rttyMode == 1 ? "50/450" : rttyMode == 2 ? "75/170" : "45/170";
    case OPTION_SEARCH: return "Search";
  }
  return "";
}

static bool BWOptionActive(byte option) {
  switch (option) {
    case OPTION_AGC: return agcFast;
    case OPTION_REVERSE: return CWActive() ? radio.cwReverse : rttyReverse;
    case OPTION_NR: return radio.nr;
    case OPTION_SIDE: return radio.samSide != 0;
  }
  return false;
}

// A push or a touch on a setting changes it at once
void BWOptionChange(byte sel) {
  switch (BWOption(sel)) {
    case OPTION_AGC:
      agcFast = !agcFast;
      radio.setSSBAGC(agcFast);
      cuePosition(agcFast, 2);  // slow / fast
      break;
    case OPTION_PITCH:
      radio.cwPitch = radio.cwPitch >= 1000 ? 400 : radio.cwPitch + 100;
      RetuneAM();
      cuePosition((radio.cwPitch - 400) / 100, 7);  // 400 to 1000 Hz
      break;
    case OPTION_REVERSE:
      if (CWActive()) {
        radio.cwReverse = !radio.cwReverse;
        RetuneAM();
      } else {
        rttyReverse = !rttyReverse;
      }
      cueOnOff(BWOptionActive(OPTION_REVERSE));
      break;
    case OPTION_NR:
      radio.nr = !radio.nr;
      cueOnOff(radio.nr);
      break;
    case OPTION_SIDE:
      radio.samSide = (radio.samSide + 1) % 3;
      RetuneAM();
      cuePosition(radio.samSide, 3);  // both / upper / lower
      break;
    case OPTION_SPEED:
      rttyMode = (rttyMode + 1) % 3;
      radio.rttyShift = rttyShifts[rttyMode];
      RetuneAM();
      cuePosition(rttyMode, 3);
      break;
    case OPTION_SEARCH:                                                                           // On the main screen, where the result shows
      BWSelectorClose(true);
      CWZeroBeat();
      break;
  }
}

// Tunes a CW or PSK31 signal to its tone: the strongest tone near it, see CWSearch()
void CWZeroBeat() {
  int tone = CWSearch();
  if (tone == 0) return;
  bool psk = PSKActive();
  long freq = frequency_AM * 100L + radio.fine + (radio.cwReverse && !psk ? -1 : 1) * lroundf((tone - (psk ? PSK_TONE : radio.cwPitch)) / 10.0f);
  frequency_AM = freq / 100;
  if (band == BAND_SW) frequency_SW = frequency_AM;
#ifdef HAS_AIR_BAND
  if (band == BAND_AIR) frequency_AIR = frequency_AM;
#endif
  radio.SetFreqFine(frequency_AM, freq % 100);
  ShowFreq(0);
}

// The width of a filter (BWset) on the AM bands in kHz, as on its button
const char *BWLabelAM(byte filter) {
  static char text[8];
  if (SSBActive()) {
    filter = constrain(filter, 1, 4) - 1;
    return TextActive() && radio.hasToneFilter() ? BWButtonLabelsCW[filter] : BWButtonLabelsSSB[filter];
  }
  uint16_t width = radio.amFilterWidth(filter);
  if (width % 10) snprintf(text, sizeof(text), "%d.%d", width / 10, width % 10); else snprintf(text, sizeof(text), "%d", width / 10);
  return text;
}

// One button of the selector; the underline marks the saved filter and the iMS / EQ state
void drawBWButton(byte sel, bool selected) {
  if (BWOption(sel)) {
    int x, y, w, h;
    BWButtonRect(sel, x, y, w, h);
    drawButton(BWOptionLabel(BWOption(sel)).c_str(), x, y, w, h, BWOptionActive(BWOption(sel)), selected, true);
    return;
  }
  int x, y, w, h;
  BWButtonRect(sel, x, y, w, h);
  char text[8];
  const char *label = text;
  bool active = false, filter = sel <= BWFilters();
  if (sel == BWSelectorOK()) label = "OK";
  else if (BWSelectorModeAt(sel) != 255) {
    label = DemodNames[BWSelectorModeAt(sel)];
    active = BWSelectorModeAt(sel) == Demod();
  } else if (band > BAND_GAP) label = BWLabelAM(BWOfPosition(sel));
  else if (filter) snprintf(text, sizeof(text), "%d", FMWidths[BWOfPosition(sel)]);
  else {
    label = sel == BW_FM_AUTO ? "Auto" : sel == BW_FM_IMS ? "iMS" : "EQ";
    active = sel == BW_FM_AUTO ? BWsetOpen == 0 : sel == BW_FM_IMS ? !iMSset : !EQset;
  }
  if (filter) active = BWsetOpen == BWOfPosition(sel);
  drawButton(label, x, y, w, h, active, selected, sel != BWSelectorOK());
}

void BWSelectorPreview() {
  if (BWsettemp > BWFilters() && !(band < BAND_GAP && BWsettemp == BW_FM_AUTO)) return;          // Only a filter
  BWset = BWOfPosition(BWsettemp);
  doBW();
}

void BWSelectorDemod(byte demod) {
  if (demod > DEMOD_PSK || demod == Demod()) return;
  finestep = false;
  Demod() = demod;
  BWset = BWsetOfBand();
  RetuneAM();
  doBW();
  BWsetOpen = BWset;
  byte cursor = BWsettemp;
  BuildBWSelector();                                                                             // The settings change with the mode
  BWsettemp = cursor;
  drawBWButton(BWsettemp, true);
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
  cueOnOff(ims ? !iMSset : !EQset);  // Both settings store 0 for enabled.
}

void BWSelectorClose(bool save) {
  if (save) {
    EEPROM.writeByte(EE_BYTE_IMSSET, iMSset);
    EEPROM.writeByte(EE_BYTE_EQSET, EQset);
    if (band > BAND_GAP) {
      SaveBWsets();
      EEPROM.writeByte(EE_BYTE_CWPITCH, radio.cwPitch / 10);
      EEPROM.writeByte(EE_BYTE_CWREVERSE, radio.cwReverse);
      EEPROM.writeByte(EE_BYTE_RTTYREVERSE, rttyReverse);
      EEPROM.writeByte(EE_BYTE_AGC_FAST, agcFast);
      EEPROM.writeByte(EE_BYTE_NR, radio.nr);
      EEPROM.writeByte(EE_BYTE_SAM_SIDE, radio.samSide);
      EEPROM.writeByte(EE_BYTE_RTTY_MODE, rttyMode);
      EEPROM.commit();
    }
    EEPROM.writeByte(EE_BYTE_AMDEMOD, radio.demod);
    EEPROM.writeByte(EE_BYTE_AIRDEMOD, radio.demodAIR);
    EEPROM.writeByte(EE_BYTE_LMDEMOD, radio.demodLM);
    cueConfirm();
  } else {
    if (band > BAND_GAP) {
      bool retune = demodOpen != Demod() || pitchOpen != radio.cwPitch || cwReverseOpen != radio.cwReverse || samSideOpen != radio.samSide || rttyModeOpen != rttyMode;
      radio.nr = nrOpen;
      finestep = finestepOpen;
      radio.samSide = samSideOpen;
      rttyMode = rttyModeOpen;
      radio.rttyShift = rttyShifts[rttyMode];
      Demod() = demodOpen;
      radio.cwPitch = pitchOpen;
      radio.cwReverse = cwReverseOpen;
      if (retune) RetuneAM();
      rttyReverse = rttyReverseOpen;
      if (agcFast != agcFastOpen) radio.setSSBAGC(agcFastOpen);
      agcFast = agcFastOpen;
      memcpy(BWsets, BWsetsOpen, sizeof(BWsets));
      BWsetOpen = BWsetOfBand();
    }
    BWset = BWsetOpen;
    doBW();  // the selector is still open, so this only brings the tuner back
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

static void BWSelectorStep(bool up) {
  rotary = 0;
  byte old = BWsettemp;
  const byte last = BWSelectorOK();
  do BWsettemp = up ? BWsettemp % last + 1 : (BWsettemp + last - 2) % last + 1; while (!BWSlotUsed(BWsettemp));
  if (band < BAND_GAP) BWSelectorPreview();
  drawBWButton(old, false);
  drawBWButton(BWsettemp, true);
  BWSelectorPositionCue();
}

// Follow the same model-dependent direction as the regular menu and band picker.
void BWSelectorMove(bool dir) {
  bool forward = (hardwaremodel == BASE_ILI9341) ? dir : !dir;
  BWSelectorStep(forward);
}

void doTuneMode() {
  switch (tunemode) {
    case TUNE_MAN:
      tunemode = (band == BAND_SW && showSWMIBand && nowToggleSWMIBand) ? TUNE_MI_BAND : TUNE_AUTO;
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
  if (finestep && stepsize == 0 && !screenmute && !menu && !advancedRDS && !afscreen && !rdsstatscreen && !SpectrumCovers()) {
    ShowFreq(0);                                                                                  // The fine step only counts in manual tuning
    ShowStepSize();
  }
  cuePosition(tunemode == TUNE_MAN ? 0 : tunemode == TUNE_MEM ? 2 : 1, 3);
  EEPROM.writeByte(EE_BYTE_TUNEMODE, tunemode);
  EEPROM.commit();
}

void ShowTuneMode() {
  if (keylock) {
    ShowKeyLock(false);
    return;
  }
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

// Battery detection. The pin is GPIO13 on ADC2, which the Wi-Fi driver owns while it runs, so it
// is only read with the driver off. A portable has the divider on the pin: any reading well above
// zero is a battery. A base model leaves the pin floating: only a steady reading in the range of
// a lithium cell counts. The Attaky asks its fuel gauge. From the DX5.1 package of MCelliotG.
bool BatteryPresent() {
#ifdef ATTAKY
  return AttakyBatteryPresent();                                                                // A fuel gauge answers when the battery module is fitted
#else
  if (hardwaremodel == PORTABLE_ILI9341 || hardwaremodel == PORTABLE_TOUCH_ILI9341) return analogRead(BATTERY_PIN) >= 200;
  long mvmin = 100000, mvmax = 0, mvsum = 0;
  for (byte i = 0; i < 8; i++) {
    long mv = analogReadMilliVolts(BATTERY_PIN) * 2;                                            // Half divider
    mvsum += mv;
    if (mv < mvmin) mvmin = mv;
    if (mv > mvmax) mvmax = mv;
    delay(2);
  }
  long mvavg = mvsum / 8;
  return mvavg >= 2000 && mvavg <= 4600 && mvmax - mvmin <= 300;
#endif
}

static bool BatteryReadable() {                                                                 // The ADC pin is free of the Wi-Fi driver
#ifdef ATTAKY
  return true;
#else
  return WiFi.getMode() == WIFI_OFF;
#endif
}

static bool batteryProbePending;
static unsigned long batteryProbed;

void ResetBatteryIndicator() {                                                                  // Wi-Fi switched: detect again and repaint the corner
  batteryProbePending = true;
  rssiold = 2000;
}

void ShowRSSI() {
  if (!wifi) {
    rssi = 0;
    if (!BatteryReadable()) return;
    bool was = batterydetect;
#ifdef ATTAKY
    bool retry = false;
#else
    bool retry = !batterydetect && hardwaremodel != BASE_ILI9341 && millis() - batteryProbed >= 1000;
#endif
    if (batteryProbePending || retry) {
      batteryProbePending = false;
      batteryProbed = millis();
      batterydetect = BatteryPresent();
    }
    if (rssiold != 0 || was != batterydetect) {
      tft.fillRect(277, 3, 41, 25, BackgroundColor);
      rssiold = 0;
      if (batterydetect) {                                                                      // The gauge draws itself from scratch
        batteryold = 255;
        batteryVold = vPerold = -100;
        batupdatetimer = millis() - TIMER_BAT_TIMER;
      } else {
        drawIcon(282, 3, WiFi4, 30, 25, GreyoutColor);
        drawIcon(282, 3, WiFiX, 30, 25, BarSignificantColor);
      }
    }
    return;
  }
  rssi = WiFi.RSSI();
  if (rssiold != rssi) {
    if (rssiold == 0 || rssiold == 2000) tft.fillRect(277, 3, 41, 25, BackgroundColor);
    rssiold = rssi;
    if (rssi == 0) {
      drawIcon(282, 3, WiFi4, 30, 25, GreyoutColor);
      drawIcon(282, 3, WiFiX, 30, 25, BarSignificantColor);
    } else if (rssi > -50 && rssi < 0) {
      drawIcon(282, 3, WiFi4, 30, 25, WifiColorHigh);
    } else if (rssi > -60) {
      drawIcon(282, 3, WiFi4, 30, 25, GreyoutColor);
      drawIcon(282, 3, WiFi3, 30, 25, WifiColorHigh);
    } else if (rssi > -70) {
      drawIcon(282, 3, WiFi4, 30, 25, GreyoutColor);
      drawIcon(282, 3, WiFi2, 30, 25, WifiColorLow);
    } else {
      drawIcon(282, 3, WiFi4, 30, 25, GreyoutColor);
      drawIcon(282, 3, WiFi1, 30, 25, WifiColorLow);
    }
  }
}

void CycleBatteryDisplay() {
  screensavertimer = millis();
  tottimer = millis();
  batteryoptions = (batteryoptions + 1) % RADIO_BATTERY_CNT;
  EEPROM.writeByte(EE_BYTE_BATTERY_OPTIONS, batteryoptions);
  EEPROM.commit();
  tft.fillRect(277, 3, 41, 25, BackgroundColor);
  batteryold = 255;
  batteryVold = -100;
  vPerold = -100;
  batupdatetimer = millis() - TIMER_BAT_TIMER;
  ShowBattery();
}

// Pack voltage in millivolts: the ADC behind a half divider, or the fuel gauge on the Attaky
long BatteryMilliVolts() {
#ifdef ATTAKY
  return AttakyBatteryMilliVolts();
#else
  return analogReadMilliVolts(BATTERY_PIN) * 2;
#endif
}

void ShowBattery() {
  if (wifi || !batterydetect || !BatteryReadable()) return;
  if (millis() - batupdatetimer < TIMER_BAT_TIMER) return;
  batupdatetimer = millis();

  long mv = BatteryMilliVolts();                        // map() works on integers, so stay in millivolts
  float v = mv / 1000.0;
  const long mvEmpty = BAT_LEVEL_EMPTY * 1000;
  const long mvFull = BAT_LEVEL_FULL * 1000;
  battery = map(constrain(mv, mvEmpty, mvFull), mvEmpty, mvFull, 0, BAT_LEVEL_STAGE);
  byte batteryprobe = map(constrain(mv, mvEmpty, mvFull), mvEmpty, mvFull, 0, 20);

  bool repaint = batteryold != batteryprobe;                                                    // The bar changed: the text is drawn again too
  if (repaint) {
    uint16_t frame = battery == 0 ? BarSignificantColor : ActiveColor;
    tft.drawRoundRect(277, 6, 37, 20, 2, frame);
    tft.fillRoundRect(313, 13, 4, 6, 2, frame);
    if (batteryoptions != BATTERY_VALUE && batteryoptions != BATTERY_PERCENT && battery != 0) {
      tft.fillRoundRect(279, 8, (battery * 8) , 16, 2, BarInsignificantColor);
    } else {
      tft.fillRoundRect(279, 8, 33, 16, 2, BackgroundColor);
    }
    batteryold = batteryprobe;
  }

  // The text is refreshed independently of the bar segments
  float vPer = constrain((v - BATTERY_LOW_VALUE) / (BATTERY_FULL_VALUE - BATTERY_LOW_VALUE), 0.0, 1.0) * 100;

  if (batteryoptions == BATTERY_VALUE && (repaint || fabs(v - batteryVold) > 0.05)) {
    tft.fillRect(278, 7, 35, 18, BackgroundColor);
    tftPrint(ALEFT, String(v, 2) + "V", 279, 9, BatteryValueColor, BatteryValueColorSmooth, 16);
    batteryVold = v;
  } else if (batteryoptions == BATTERY_PERCENT && (repaint || roundf(vPer) != vPerold)) {     // On a change of the rounded value, so 49.6 and 50.4 do not flicker
    tft.fillRect(278, 7, 35, 18, BackgroundColor);
    tftPrint(ALEFT, String(int(roundf(vPer))) + "%", 279, 9, BatteryValueColor, BatteryValueColorSmooth, 16);
    vPerold = roundf(vPer);
  }
}

// Close the battery warning and bring the main screen back. BuildDisplay() leaves the
// frequency and the band labels to SelectBand(), which with leave set does not retune.
void BatteryWarningDismiss() {
  batteryWarningActive = false;
  rotary = 0;                                                                                   // The pulse that closed the popup must not tune
  leave = true;
  BuildDisplay();
  freq_in = 0;
  SelectBand();
}

void CheckBatteryWarning() {
  if (!batterydetect || wifi || screenmute || batteryWarningActive || !BatteryReadable()) return;
  if (menu || BWtune || freqkeypadtune || freqBandPicker || afscreen || rdsstatscreen || scandxmode || spectrumvisible) return;
  if (batteryWarningTimer != 0 && millis() - batteryWarningTimer < TIMER_BATTERY_WARNING_REPEAT) return;

  float v = BatteryMilliVolts() / 1000.0;
  if (v > BAT_LEVEL_WARN) return;
  if (v < BAT_LEVEL_EMPTY - 0.5) return;                                                       // Not a cell voltage: no battery fitted or disconnected by its protection

  batteryWarningActive = true;
  batteryWarningTimer = millis();

  tft.drawRoundRect(10, 30, 300, 170, 5, ActiveColor);
  tft.fillRoundRect(12, 32, 296, 166, 5, BackgroundColor);
  tftPrint(ACENTER, textUI(328), 160, 90, ActiveColor, ActiveColorSmooth, 28);
  tftPrint(ACENTER, textUI(329), 160, 140, ActiveColor, ActiveColorSmooth, 16);

  radio.tone(200, -5, 2000);
}

void DataPrint(String string) {
  if (XDRGTKUSB) Serial.print(string);
  if (XDRGTKTCP) TcpPrint(string);
}

String AirFrequencyText(unsigned int freq) {
  char text[12];
  snprintf(text, sizeof(text), "%u.%03u", freq / 1000, freq % 1000);
  return String(text);
}

#ifdef HAS_AIR_BAND
// 8.33 kHz channels are only used in Europe: the other regions (USA, Canada) keep the 25 kHz channels
bool Air833() {
  return airstepsize && radio.rds.region == 0;
}

// 100 Hz steps start where the tuner is: an 8.33 kHz carrier is 8.3 or 16.7 kHz above a multiple of 25 kHz, which the
// fine part holds, so nothing is rounded to a whole kHz by pressing the button
void AirEnterFine() {
  if (band != BAND_AIR || Demod() != DEMOD_AM) return;                                          // Whatever the region: the tuner is where it is
  unsigned int part = frequency_AIR % FREQ_AIR_CHANNEL;
  if (part != 8 && part != 17) return;
  if (part == 17) frequency_AIR--;
  frequency_AM = frequency_AIR;
  radio.SetFreqAIR(frequency_AIR, part == 8 ? 30 : 70);
}

// And back to whole kHz: 16.7 kHz is the channel at 17 again
void AirLeaveFine() {
  if (frequency_AIR % FREQ_AIR_CHANNEL == 16 && radio.fine == 70) frequency_AIR++;
  frequency_AM = frequency_AIR;
  radio.SetFreqAIR(frequency_AIR);
}

// The channel at or just below a frequency. With 8.33 kHz spacing there are three in every 25 kHz, kept in
// whole kHz as 0, 8 and 17; the tuner gets 8.3 and 16.7 kHz, see SetFreqAIR(). What is typed or stepped to can be the
// channel name (5, 10, 15 above a multiple of 25 kHz) or that carrier: both end up on the same channel.
unsigned int AirChannel(unsigned int freq) {
  unsigned int part = freq % FREQ_AIR_CHANNEL;
  return freq - part + (!Air833() || part < 8 ? 0 : part < 13 ? 8 : 17);
}

// The manual steps are 1, 10, 100 and 1000 kHz, as on the other bands
void TuneAir(bool up) {
  static const unsigned int steps[] = {0, 1, 10, 100, 1000};
  unsigned int freq = frequency_AIR;
  for (byte i = 0; i < (rotarycounter > 2 ? 2 : 1); i++) {
    if (stepsize > 0 && stepsize < 5) {
      freq = up ? freq + steps[stepsize] : freq - steps[stepsize];
    } else if (up) {
      unsigned int last = AirChannel(freq);
      while (AirChannel(freq) == last) freq += FREQ_AIR_STEP;
      freq = AirChannel(freq);
    } else {
      freq = AirChannel(freq - FREQ_AIR_STEP);
    }
  }
  if (freq > AIRHighEdgeSet || freq < AIRLowEdgeSet) {
    freq = up ? AIRLowEdgeSet : AIRHighEdgeSet;
    if (audiofeedback) EdgeBeeper();
  }
  byte mode = radio.demodAIR;
  unsigned long fine = AirModeFollow(frequency_AIR * 100L, freq * 100L, up);
  freq = fine / 100;
  frequency_AIR = freq;
  frequency_AM = freq;
  if (FineActive()) radio.SetFreqFine(freq, fine % 100); else radio.SetFreqAIR(freq);
  if (mode != radio.demodAIR) AirModeShow();
}
#endif

// Is there a station, for seek and the automatic squelch. The noise detector of the tuner says
// little about speech on VHF and an aircraft may be some kHz off, so the air band uses the level.
// In SSB the tuner is always set beside the station, and the sidebands of NFM look like noise.
bool AMSignalPresent() {
  if (band == BAND_AIR || SSBActive() || NFMActive()) return SStatus > 160 - amscansens * 5;                   // 15.5 dBuV down to 1
  return USN < amscansens * 30 && OStatus < 20 && OStatus > -20;
}

// With the automatic step SSB is tuned in 100 Hz (or 10 Hz), five times that when the knob is turned
// fast, and NFM on the air band in 12.5 kHz
bool TuneFine(bool up) {
  bool hundred = AirHundredHz() && !seek;                                                       // VHF AM and NFM in 100 Hz
  if (!(FineActive() || hundred) || stepsize != 0) return false;
  if (SSBActive() && (tunemode != TUNE_MAN || seek)) return false;
  long low, high;
  switch (band) {
    case BAND_LW: low = LWLowEdgeSet; high = LWHighEdgeSet; break;
    case BAND_MW: low = MWLowEdgeSet; high = MWHighEdgeSet; break;
#ifdef HAS_AIR_BAND
    case BAND_AIR: low = AIRLowEdgeSet; high = AIRHighEdgeSet; break;
#endif
    default: low = SWLowEdgeSet; high = SWHighEdgeSet; break;
  }
  long freq = frequency_AM * 100L + radio.fine;
  if (NFMActive() && !hundred) {
    freq = up ? (freq / 1250 + 1) * 1250 : (freq - 1) / 1250 * 1250;
  } else {
    byte step = (TenHzActive() ? 1 : 10) * (rotarycounter > 2 ? 5 : 1);
    if (up) freq += step; else freq -= step;
  }
  if (freq > high * 100 || freq < low * 100) {
    freq = 100 * (up ? low : high);
    if (audiofeedback) EdgeBeeper();
  }
#ifdef HAS_AIR_BAND
  byte mode = radio.demodAIR;
  freq = AirModeFollow(frequency_AM * 100L + radio.fine, freq, up);
#endif
  frequency_AM = freq / 100;
  switch (band) {
    case BAND_LW: frequency_LW = frequency_AM; break;
    case BAND_MW: frequency_MW = frequency_AM; break;
#ifdef HAS_AIR_BAND
    case BAND_AIR: frequency_AIR = frequency_AM; break;
#endif
    default: frequency_SW = frequency_AM; break;
  }
#ifdef HAS_AIR_BAND
  if (band == BAND_AIR && !FineActive()) radio.SetFreqAIR(frequency_AM, freq % 100); else
#endif
    radio.SetFreqFine(frequency_AM, freq % 100);
#ifdef HAS_AIR_BAND
  if (mode != radio.demodAIR) AirModeShow();
#endif
  return true;
}

// FM in steps of 1 kHz, five times that when the knob is turned fast
bool TuneKHz(bool up) {
  if (!KHzActive() || seek || scandxmode) return false;
  bool fm = band == BAND_FM;
  unsigned int &station = fm ? frequency : frequency_OIRT;
  long low = fm ? LowEdgeSet * 100L : LowEdgeOIRTSet * 10L, high = fm ? HighEdgeSet * 100L : HighEdgeOIRTSet * 10L;
  long freq = station * 10L + radio.getKHz(station);
  byte step = rotarycounter > 2 ? 5 : 1;
  if (up) freq += step; else freq -= step;
  if (freq > high || freq < low) {
    freq = up ? low : high;
    if (audiofeedback) EdgeBeeper();
  }
  station = freq / 10;
  radio.SetFreq(station, freq % 10);
  radio.clearRDS(fullsearchrds);
  return true;
}

void TuneUp() {
  if (TuneFine(true) || TuneKHz(true)) return;
  aftest = true;
  aftimer = millis();
  unsigned int temp = 0;
  if (stepsize == 0) {
    if (band > BAND_GAP) {
      if (frequency_AM <= MWHighEdgeSet) {                                                  // LW follows the MW region setting
        temp = lwmwstepsize ? FREQ_MW_STEP_10K : FREQ_MW_STEP_9K;
        frequency_AM = (frequency_AM / temp) * temp;
      } else if (frequency_AM <= SWHighEdgeSet && frequency_AM >= SWLowEdgeSet) {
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
  if (rotarycounter > 2) temp *= 2;

  if (band == BAND_FM) {
    frequency += temp;
    if (scandxmode) {
      while (IsFrequencyUsed(frequency)) {
        frequency += temp;
      }
    }

    if (fmdefaultstepsize == 2 && stepsize == 0 && LowEdgeSet == 875 && frequency == 8795) frequency = 8790;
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
      while (IsFrequencyUsed(frequency_OIRT)) {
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
    if (rotarycounter > 2) temp *= 2;
    frequency_AM += temp;
    if (frequency_AM > SWHighEdgeSet) {
      frequency_AM = SWLowEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_SW = frequency_AM;
  }
#ifdef HAS_AIR_BAND
  else if (band == BAND_AIR) TuneAir(true);
#endif
  radio.clearRDS(fullsearchrds);
  RDSSpyReset();
}

void TuneDown() {
  if (TuneFine(false) || TuneKHz(false)) return;
  aftest = true;
  aftimer = millis();
  unsigned int temp = 0;
  if (stepsize == 0) {
    if (band > BAND_GAP) {
      if (frequency_AM <= MWHighEdgeSet) {                                                  // LW follows the MW region setting
        temp = lwmwstepsize ? FREQ_MW_STEP_10K : FREQ_MW_STEP_9K;
        frequency_AM = (frequency_AM / temp) * temp;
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
  if (rotarycounter > 2) temp *= 2;

  if (band == BAND_FM) {
    frequency -= temp;
    if (fmdefaultstepsize == 2 && stepsize == 0 && LowEdgeSet == 875 && frequency == 8770) frequency = 8775;
    if (fmdefaultstepsize == 2 && stepsize == 0 && LowEdgeSet == 875 && frequency == 8755) frequency = HighEdgeSet * 10 - 10;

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
    if (frequency_AM >= LWLowEdgeSet + temp) {                                              // Compared before subtracting, the result may be below 0
      frequency_AM -= temp;
    } else {
      frequency_AM = LWHighEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_LW = frequency_AM;
  } else if (band == BAND_MW) {
    if (frequency_AM >= MWLowEdgeSet + temp) {                                              // Compared before subtracting, the result may be below 0
      frequency_AM -= temp;
    } else {
      frequency_AM = MWHighEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_MW = frequency_AM;
  } else if (band == BAND_SW) {
    if (rotarycounter > 2) temp *= 2;
    if (frequency_AM >= SWLowEdgeSet + temp) {                                              // Compared before subtracting, the result may be below 0
      frequency_AM -= temp;
    } else {
      frequency_AM = SWHighEdgeSet;
      if (audiofeedback) EdgeBeeper();
    }
    radio.SetFreqAM(frequency_AM);
    frequency_SW = frequency_AM;
  }
#ifdef HAS_AIR_BAND
  else if (band == BAND_AIR) TuneAir(false);
#endif
  radio.clearRDS(fullsearchrds);
  RDSSpyReset();
}

void EdgeBeeper() {
  radio.tone(50, -5, 2000);
  if (radio.mute) {
    radio.setMute();
    if (!screenmute) {
      drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
    }
  } else {
    radio.setUnMute();
    if (!screenmute) {
      drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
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
    drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
  }
  seek = true;                                                                                  // Also when a client asked for it, TuneFine looks at it
  if (!mode) TuneDown(); else TuneUp();
  delay(50);

  ShowFreq(0);
  if (XDRGTKUSB || XDRGTKTCP) {
    AnnounceFreq();
  }

  if (FMTuned()) {
    radio.getStatus(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
    if ((USN < fmscansens * 30) && (WAM < 230) && (OStatus < 80 && OStatus > -80) && (!usesquelch || (Squelch < SStatus || Squelch == 920))) {
      seek = false;
      radio.setUnMute();
      if (!screenmute) {
        drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
      }
      store = true;
    } else {
      seek = true;
      RDSSpyReset();
    }
  } else {
    radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
    int level = Squelch == 920 ? -1000 : ModeSquelchLevel();                                    // SSB, CW and NFM with squelch: stop where it opens
    if (level > -1000 && SStatus >= level) {                                                    // Noise peaks pass now and then: the average of more counts
      long sum = 0;
      for (byte i = 0; i < 5; i++) {
        delay(15);
        radio.getStatusAM(SStatus, USN, WAM, OStatus, BW, MStatus, CN);
        sum += SStatus;
      }
      SStatus = sum / 5;
    }
    if (level > -1000 ? SStatus >= level : AMSignalPresent() && (!usesquelch || (Squelch < SStatus || Squelch == 920))) {
      seek = false;
      radio.setUnMute();
      if (!screenmute) {
        drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);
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

static void RotaryClick(int direction) {
  rotaryclicks = direction + (rotary ? rotaryclicks : 0);                                      // Starts again when the last one was handled
  rotary = direction;
}

// The knob tunes by hand now, instead of moving through a menu, a list or the memory channels
static bool RotaryTunes() {
  return !(tunemode != TUNE_MAN || keylock || spectrumvisible || menu || BWtune || freqkeypadtune || freqBandPicker || afscreen || rdsstatscreen || scandxmode || batteryWarningActive || (screensavertriggered && !touchrotating));
}

// Tunes over all clicks at once and shows the frequency once, so fast turning loses nothing. It is
// called between the slow parts of the loop too. What else the knob does is handled at the end of the loop
void RotaryTune() {
  if (rotary == 0) {
    if (millis() - rotarytimer >= 15) rotarycounter = 0;                                        // The double step is over, also for other ways to tune
    return;
  }
  if (!RotaryTunes()) return;
  noInterrupts();
  int clicks = rotaryclicks;
  rotary = 0;
  interrupts();
  tottimer = millis();
  if (screensaverset > 0 && !screensavertriggered) screensavertimer = millis();
  morseStop();
  for (int i = min(abs(clicks), 20); i > 0; i--) if (clicks < 0) TuneUp(); else TuneDown();
  if (clicks == 0) return;
  AnnounceFreq();
  memtune = false;
  ShowFreq(0);
  store = true;
}

void read_encoder() {
  if ((!digitalRead(ROTARY_PIN_A) || !digitalRead(ROTARY_PIN_B)) && millis() - rotarytimer >= 15) rotarycounter = 0;   // More than 2 = fast, double steps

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
      RotaryClick(rotarymode ? -1 : 1);
      encval = 0;
    } else if (encval < -4) {
      RotaryClick(rotarymode ? 1 : -1);
      encval = 0;
    }
  } else {
    if (encval > 3) {
      RotaryClick(rotarymode ? -1 : 1);
      rotarycounter = rotarycounter + 1;                                                        // ++ on a volatile is deprecated in C++20
      rotarytimer = millis();
      encval = 0;
    } else if (encval < -3) {
      RotaryClick(rotarymode ? 1 : -1);
      rotarycounter = rotarycounter + 1;                                                        // ++ on a volatile is deprecated in C++20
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
  EEPROM.writeByte(EE_BYTE_ARS_DISPLAY, 0);
  for (byte i = 0; i < 30; i++) {  // empty halls of fame
    EEPROM.writeByte(EE_SNAKE_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_TETRIS_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_TEFMAN_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_INVADERS_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_TEFBROS_SCORES + i, 0xFF);
    EEPROM.writeByte(EE_RDSQUIZ_SCORES + i, 0xFF);
  }
  EEPROM.writeByte(EE_BYTE_GAMES_MUSIC, 1);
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
  EEPROM.writeByte(EE_BYTE_PISQUELCH, 0);
  EEPROM.writeByte(EE_BYTE_FIXEDSQUELCH, 0);
  EEPROM.writeByte(EE_BYTE_SQUELCHLEVEL, 30);
  EEPROM.writeByte(EE_BYTE_EONTA, 0);
  EEPROM.writeByte(EE_BYTE_SHOWMODULATION, 1);
  EEPROM.writeByte(EE_BYTE_AM_NB, 0);
  EEPROM.writeByte(EE_BYTE_FM_NB, 0);
  EEPROM.writeByte(EE_BYTE_AUDIOMODE, 0);
  EEPROM.writeByte(EE_BYTE_TOUCH_ROTATING, 0);
  EEPROM.writeByte(EE_BYTE_POWEROPTIONS, 1);
  EEPROM.writeByte(EE_BYTE_CURRENTTHEME, 0);
  ThemeReset();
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
  EEPROM.writeByte(EE_BYTE_BWSET_NFM, 4);
  EEPROM.writeByte(EE_BYTE_BWSET_SSB, 3);
  EEPROM.writeByte(EE_BYTE_BWSET_CW, 1);
  for (uint16_t address = EE_BYTE_BWSET_LW; address <= EE_BYTE_BWSET_AIR_NFM; address++) EEPROM.writeByte(address, 0);   // Follow SW
  EEPROM.writeByte(EE_BYTE_CWPITCH, 70);
  EEPROM.writeByte(EE_BYTE_CWREVERSE, 0);
  EEPROM.writeByte(EE_BYTE_RTTYREVERSE, 0);
  EEPROM.writeByte(EE_BYTE_AGC_FAST, 0);
  EEPROM.writeByte(EE_BYTE_SAM_SIDE, 0);
  EEPROM.writeByte(EE_BYTE_NR, 0);
  EEPROM.writeByte(EE_BYTE_RTTY_MODE, 0);
  EEPROM.writeByte(EE_BYTE_AMDEMOD, DEMOD_AM);
  EEPROM.writeByte(EE_BYTE_LMDEMOD, DEMOD_AM);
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
  EEPROM.writeUInt(EE_UINT16_FREQUENCY_AIR, FREQ_AIR_DEFAULT);
  EEPROM.writeByte(EE_BYTE_AIRSTEPSIZE, 0);
  EEPROM.writeByte(EE_BYTE_BWSET_AIR, 4);
  EEPROM.writeByte(EE_BYTE_AIRDEMOD, DEMOD_AM);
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
#elif defined(ATTAKY)
  EEPROM.writeByte(EE_BYTE_ROTARYMODE, 0);
  EEPROM.writeByte(EE_BYTE_INVERTDISPLAY, 0);                                                   // This panel needs the inversion on
  EEPROM.writeByte(EE_BYTE_DISPLAYFLIP, 0);
  EEPROM.writeByte(EE_BYTE_HARDWARE_MODEL, PORTABLE_TOUCH_ILI9341);
  EEPROM.writeByte(EE_BYTE_USESQUELCH, 0);                                                      // No squelch potentiometer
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

// An anti-aliased pictogram: an 8-bit coverage mask blended with the background colour.
// Drawing in BackgroundColor erases it. The pictograms always sit on a plain background.
void drawIcon(int x, int y, const uint8_t *mask, int w, int h, int color) {
  if (color == BackgroundColor) {
    tft.fillRect(x, y, w, h, BackgroundColor);
    return;
  }
  uint16_t buf[35 * 25];                                                                        // Largest pictogram
  if (w * h > 35 * 25) return;
  for (int i = 0; i < w * h; i++) buf[i] = tft.alphaBlend(pgm_read_byte(mask + i), color, BackgroundColor);
  bool swap = tft.getSwapBytes();
  tft.setSwapBytes(true);                                                                       // Native colour values, as alphaBlend returns them
  tft.pushImage(x, y, w, h, buf);
  tft.setSwapBytes(swap);
}

void tftReplace(int8_t offset, const String & textold, const String & text, int16_t x, int16_t y, int color, int smoothcolor, int background, uint8_t fontsize) {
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

  String modifiedText = text;
  modifiedText.replace("\n", " ");

  tft.drawString(modifiedText, x, y);
  tft.unloadFont();
}

void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize) {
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

  tft.setTextColor(color, smoothcolor, false);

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
#ifdef ATTAKY
  // No deep sleep here: the keys sit behind the I2C expander and could not wake the ESP32-S3.
  // Standby is the screen off with the radio playing on; any key or touch wakes it.
  screensavertriggered = true;
  MuteScreen(1);
  StoreFrequency();
#else
  analogWrite(SMETERPIN, 0);
  pinMode (STANDBYLED, OUTPUT);
  digitalWrite(STANDBYLED, LOW);
  MuteScreen(1);
  StoreFrequency();
  radio.power(1);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_34, LOW);
  esp_deep_sleep_start();
#endif
}

// The EiBi download needs heap that the main screen sprites occupy; the popup only uses OneBigLineSprite.
void ReleaseMainSprites() {
  FrequencySprite.unloadFont();
  FrequencySprite.deleteSprite();
  RDSSprite.unloadFont();
  RDSSprite.deleteSprite();
  PSSprite.unloadFont();
  PSSprite.deleteSprite();
  SquelchSprite.deleteSprite();
  FullLineSprite.unloadFont();
  FullLineSprite.deleteSprite();
  SignalSprite.deleteSprite();
}

void LoadFrequencyFont() {
  switch (freqfont) {
    case 1: FrequencySprite.loadFont(FREQFONT1); break;
    case 2: FrequencySprite.loadFont(FREQFONT2); break;
    case 3: FrequencySprite.loadFont(FREQFONT3); break;
    case 4: FrequencySprite.loadFont(FREQFONT4); break;
    default: FrequencySprite.loadFont(FREQFONT0); break;
  }
}

void OpenDXModeMenu() {                                                                         // Keypad shortcut to the DX mode menu
  freq_in = 0;
  menuoption = ITEM1;
  menupage = DXMODE;
  menuitem = 0;
#ifdef DYNAMIC_SPI_SPEED
  if (spispeed == SPI_SPEED_AUTO) tft.setSPISpeed(40);
#endif
  submenu = true;
  menu = true;
  PSSprite.unloadFont();
  if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT16_CHS); else PSSprite.loadFont(FONT16);
  BuildMenu();
  cueOpen();
}

void RestoreMainSprites() {
  FrequencySprite.createSpriteArena(200, 50);
  FrequencySprite.setTextDatum(TR_DATUM);
  FrequencySprite.setSwapBytes(true);
  FrequencySprite.setTextWrap(false);

  RDSSprite.createSpriteArena(165, 19);
  RDSSprite.setTextDatum(TL_DATUM);
  RDSSprite.setTextWrap(false);

  PSSprite.createSpriteArena(150, 32);
  PSSprite.setTextDatum(TL_DATUM);
  PSSprite.setSwapBytes(true);
  PSSprite.setTextWrap(false);

  SquelchSprite.createSpriteArena(27, 19);
  SquelchSprite.setTextDatum(TL_DATUM);
  SquelchSprite.setSwapBytes(true);
  SquelchSprite.setTextWrap(false);

  FullLineSprite.createSpriteArena(308, 19);
  FullLineSprite.setSwapBytes(true);
  FullLineSprite.setTextWrap(false);

  SignalSprite.createSpriteArena(80, 48);
  SignalSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  SignalSprite.setTextDatum(TR_DATUM);
  SignalSprite.setSwapBytes(true);
  SignalSprite.setTextWrap(false);

  UpdateFonts(0);
}

void UpdateFonts(byte mode) {
  switch (mode) {
    case 0:                                                                                     // Radio mode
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
  tunemode = scanmodeold;
  memorypos = memoryposold;
  scandxmode = false;
  if (scanmute) {
    radio.setUnMute();
    drawIcon(249, 4, Speaker, 28, 24, GreyoutColor);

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
  ThemeMenuLeave();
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
  EEPROM.writeByte(EE_BYTE_PISQUELCH, pisquelch);
  EEPROM.writeByte(EE_BYTE_FIXEDSQUELCH, fixedsquelch);
  EEPROM.writeByte(EE_BYTE_SQUELCHLEVEL, squelchlevel);
  EEPROM.writeByte(EE_BYTE_EONTA, eontaswitch);
  EEPROM.writeByte(EE_BYTE_SHOWMODULATION, showmodulation);
  EEPROM.writeByte(EE_BYTE_AM_NB, amnb);
  EEPROM.writeByte(EE_BYTE_FM_NB, fmnb);
  EEPROM.writeByte(EE_BYTE_AUDIOMODE, audiomode);
  EEPROM.writeByte(EE_BYTE_TOUCH_ROTATING, touchrotating);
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
  EEPROM.writeByte(EE_BYTE_MWREGION, lwmwstepsize);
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
  radio.rds.afreg = (af == 2);
  Serial.end();
  if (wifi) remoteip = IPAddress (WiFi.localIP()[0], WiFi.localIP()[1], WiFi.localIP()[2], subnetclient);
  if (USBmode) Serial.begin(19200); else Serial.begin(115200);
  Serial.setTimeout(100);                                                                       // readStringUntil() waits at most 100 ms for a line end

  leave = true;
  PSSprite.unloadFont();
  if (language == LANGUAGE_CHS) PSSprite.loadFont(FONT28_CHS); else PSSprite.loadFont(FONT28);
  PSSprite.setTextDatum(TL_DATUM);
  BuildDisplay();
  SelectBand();
}

void startFMDXScan() {
  screensavertimer = millis();
  initdxscan = true;
  scanholdflag = false;
  autologged = false;
  for (byte i = 0; i < 100; i++) {
    rabbitearspi[i] = 0;
    rabbitearstime[i] = 0;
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
    finestep = false;                                                                             // The scan goes in the normal steps
    TuneUp();
    ShowFreq(0);
  }
  if (scanmute) {
    radio.setMute();
    drawIcon(249, 4, Speaker, 28, 24, PrimaryColor);
    SQ = true;
    Squelchold = -2;
  }
  scantimer = millis();
  scandxmode = true;
  ShowTuneMode();
  SpectrumDXStart();
  if (XDRGTKUSB || XDRGTKTCP) DataPrint("J1\n");
}

void rabbitearssend () {
  byte i = 0;
  while (i < 100 && !rabbitearspi[i]) i++;
  if (i == 100) return;                                                                         // Nothing to report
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
      char stamp[21];
      const time_t epoch = rabbitearstime[i];
      strftime(stamp, sizeof(stamp), "%FT%TZ", localtime(&epoch));
      json += String(stamp);
      json += String("\",\"pi_code\":");
      json += String(rabbitearspi[i]);
      json += String("},");
      rabbitearspi[i] = 0;
    }
  }
  json.remove(json.length() - 1);                                                               // The trailing comma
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
  } else if (spispeed == SPI_SPEED_AUTO) {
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
  bool dostore = false;

  radio.setMute();
  radio.power(0);
  band = BAND_FM;
  tunemode = TUNE_MAN;

  tft.drawRect(59, 109, 202, 8, FrameColor);
  tft.fillRect(60, 110, 200, 6, GreyoutColor);
  tftPrint(ARIGHT, textUI(272), 120, 155, ActiveColor, ActiveColorSmooth, 16);

  for (frequency = startfreq * 10; frequency <= stopfreq * 10; frequency += 10) {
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
          break;
        }
        dostore = false;
      }
    }

    if (percent != percentold) {
      switch (ThemeBase()) {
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
    if (ReadButton(MODEBUTTON) == LOW) {
      while (ReadButton(MODEBUTTON) == LOW) delay(50);
      error = 2;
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
    finestep = false;                                                                             // 1 kHz on FM or 10 Hz on SSB does not go along to another band
    ToggleBand(band);
    radio.clearRDS(fullsearchrds);
    StoreFrequency();
    SelectBand();
    // Position tick for the new band; in morse mode the band letter follows instead.
    if (audiofeedback != AUDIO_MORSE) cuePosition(band < BAND_GAP ? band : band - 1, 6);  // OIRT, FM, LW, MW, SW, AIR
    MorseFrequency(true);
    if (XDRGTKUSB || XDRGTKTCP) {
      AnnounceFreq();
    }
  } else {
    startFMDXScan();
    return;
  }
  screensavertimer = millis();
}

void StoreMemoryPos(uint8_t _pos) {
  EEPROM.writeByte(_pos + EE_PRESETS_BAND_START, band);
  byte presetBW = BWset;                                                                        // With the mode, so SSB keeps its own filter
  presets[_pos].demod = band == BAND_SW || band == BAND_AIR ? Demod() : 255;
  presets[_pos].fine = FineActive() ? radio.fine : 0;
  EEPROM.writeByte(_pos + EE_PRESET_BW_START, presetBW);
  EEPROM.writeByte(_pos + EE_PRESET_DEMOD_START, presets[_pos].demod == 255 ? 0 : presets[_pos].demod + 1);
  EEPROM.writeByte(_pos + EE_PRESET_FINE_START, presets[_pos].fine);
  EEPROM.writeByte(_pos + EE_PRESET_MS_START, StereoToggle);
  if (band == BAND_FM) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency);
  } else if (band == BAND_OIRT) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_OIRT);
  } else if (band == BAND_LW) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_LW);
  } else if (band == BAND_MW) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_MW);
#ifdef HAS_AIR_BAND
  } else if (band == BAND_AIR) {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_AIR);
#endif
  } else {
    EEPROM.writeUInt((_pos * 4) + EE_PRESETS_FREQUENCY_START, frequency_SW);
  }

  presets[_pos].band = band;
  presets[_pos].bw = presetBW;
  presets[_pos].ms = StereoToggle;

  String stationName = radio.rds.stationName;
  char stationNameCharArray[10];
  stationName.toCharArray(stationNameCharArray, sizeof(stationNameCharArray));
  size_t nameLength = strlen(stationNameCharArray);

  for (size_t y = 0; y < 9; y++) {
    presets[_pos].RDSPS[y] = (y < nameLength) ? stationNameCharArray[y] : '\0';
    EEPROM.writeByte((_pos * 9) + y + EE_PRESETS_RDSPS_START, presets[_pos].RDSPS[y]);
  }

  for (int y = 0; y < 5; y++) {
    presets[_pos].RDSPI[y] = radio.rds.picode[y];
    EEPROM.writeByte((_pos * 5) + y + EE_PRESETS_RDSPI_START, presets[_pos].RDSPI[y]);
  }

  EEPROM.commit();

  if (band == BAND_FM) {
    presets[_pos].frequency = frequency;
  } else if (band == BAND_OIRT) {
    presets[_pos].frequency = frequency_OIRT;
  } else if (band == BAND_LW) {
    presets[_pos].frequency = frequency_LW;
  } else if (band == BAND_MW) {
    presets[_pos].frequency = frequency_MW;
#ifdef HAS_AIR_BAND
  } else if (band == BAND_AIR) {
    presets[_pos].frequency = frequency_AIR;
#endif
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

    presets[pos].band = BAND_FM;
    presets[pos].frequency = EE_PRESETS_FREQUENCY;
    presets[pos].demod = 255;
    EEPROM.writeByte(pos + EE_PRESET_DEMOD_START, 0);
    EEPROM.commit();
  }
}

void Touch_IRQ_Handler() {
  touch_detect = true;
}

byte numval[16] = {
  2, 3, 127, 5, 6, 0, 9, 13, 8, 7, 4, 1, 0, 0, 0, 0
};

static bool DirectFrequencyEntryActive() {
  return freq_in > 0 && tunemode != TUNE_MEM && !scandxmode &&
         !screenmute && !screensavertriggered && !batteryWarningActive &&
         !BWtune && !freqkeypadtune && !freqBandPicker && !menu &&
         !advancedRDS && !rdsstatscreen && !afscreen;
}

// P2 is noisy on some sets. Keep it out of digit scanning and accept only a
// debounced press/release while editing; a held key at boot cannot be a click.
static bool DXBackspaceClick(bool down, bool enabled) {
  static bool lastDown = true, stableDown = true, armed = false;
  static unsigned long changedAt = 0;
  const unsigned long now = millis();
  if (!enabled) armed = false;
  if (down != lastDown) {
    lastDown = down;
    changedAt = now;
  }
  if (now - changedAt < 20 || down == stableDown) return false;
  stableDown = down;
  if (down) {
    armed = enabled;
    return false;
  }
  const bool click = armed && enabled;
  armed = false;
  return click;
}

int GetNum(void) {
  // DP-666 keypad on a PCA9555: 12 keys on P0..P11. P2 (DX) is handled separately
  // for backspace; P12..P15 are not connected and never count.
  // Not every key line idles high: on some sets half of them idle low and go high
  // while pressed. A key is therefore a line that differs from its rest level. The
  // rest level is learned at the first read and corrected when a line stays away
  // from it for a long time (a key held during boot).
  const uint16_t usable = 0x0FFB;
  static bool firstRead = true;
  static uint16_t restLevel = 0;          // level of each pin with no key pressed
  static uint16_t stuckMask = 0;          // pins ignored until back at rest
  static uint16_t lastActive = 0;         // previous sample, for confirmation
  static uint16_t confirmed = 0;          // last confirmed state, for edge detection
  static unsigned long awaySince[16];     // when each pin left its rest level, 0 = at rest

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

  if (firstRead) {
    firstRead = false;
    restLevel = raw;
    return -1;
  }

  unsigned long now = millis();
  if (now == 0) now = 1;
  uint16_t away = raw ^ restLevel;        // pins that differ from their rest level
  for (byte b = 0; b < 16; b++) {
    uint16_t bit = 1 << b;
    if (away & bit) {
      if (awaySince[b] == 0) awaySince[b] = now;
      else if (now - awaySince[b] > 10000) {                 // this is the real rest level after all
        restLevel ^= bit;
        away &= ~bit;
        awaySince[b] = 0;
        stuckMask &= ~bit;
      } else if (now - awaySince[b] > 2000) stuckMask |= bit; // held or stuck: stop counting it
    } else {
      awaySince[b] = 0;
      stuckMask &= ~bit;                                      // back at rest: usable again
    }
  }
  away &= ~stuckMask;

  uint16_t active = away & usable;        // keys pressed right now
  const bool dxClick = DXBackspaceClick(away & 0x0004, DirectFrequencyEntryActive() && !active);

  // Accept a state only when two consecutive samples agree (glitch filter, 25 ms poll).
  if (active != lastActive) {
    lastActive = active;
    return -1;
  }

  // A key counts once, when its line becomes active. A second key pressed while the
  // first is still down counts as well, so quick typing does not lose digits.
  uint16_t newKeys = active & ~confirmed;
  confirmed = active;
  if (newKeys && !(newKeys & (newKeys - 1))) {              // exactly one new key
    byte key = 0;
    while (!(newKeys & (1 << key))) key++;
    keypadtimer = now;
    return numval[key];
  }

  if (dxClick) {
    keypadtimer = now;
    return 127;
  }
  return -1;
}

void ShowNum(int val, int color, int colorSmooth) {
  LoadFrequencyFont();

  FrequencySprite.setTextDatum(TR_DATUM);

  FrequencySprite.fillSprite(BackgroundColor);
  FrequencySprite.setTextColor((color == -1 ? SecondaryColor : color), (colorSmooth == -1 ? SecondaryColorSmooth : colorSmooth), false);
  FrequencySprite.drawString(String(val) + " ", 218, -6);
  FrequencySprite.pushSprite(46, 46);

  FrequencySprite.unloadFont();
}

byte FindBandMatches(int temp, byte* outBands, int* outFreqs) {
  if (temp <= 0 || temp > 999999) return 0;  // nothing sensible beyond six digits
  byte count = 0;

  for (byte i = 0; i < FREQ_INPUT_BANDS; i++) {
    byte b = freqInputBands[i];
    if (!BandSelectable(b)) continue;
    int t = temp;
    unsigned int lo, hi;
    switch (b) {
      case BAND_FM:   lo = LowEdgeSet * 10;  hi = HighEdgeSet * 10;  break;
      case BAND_OIRT: lo = LowEdgeOIRTSet;   hi = HighEdgeOIRTSet;   break;
      case BAND_LW:   lo = LWLowEdgeSet;     hi = LWHighEdgeSet;     break;
      case BAND_MW:   lo = MWLowEdgeSet;     hi = MWHighEdgeSet;     break;
#ifdef HAS_AIR_BAND
      case BAND_AIR:  lo = AIRLowEdgeSet;    hi = AIRHighEdgeSet;    break;
#endif
      default:        lo = SWLowEdgeSet;     hi = SWHighEdgeSet;     break;
    }
    while (t < lo) t = t * 10;
    if (b == BAND_AIR) {                                                                        // 118.02 is short for 118.025, like on an aircraft radio
      if (temp < 100000 && t % 50 == 20) t += 5;
      if (t % FREQ_AIR_CHANNEL != 8 && t % FREQ_AIR_CHANNEL != 17) t = t / FREQ_AIR_STEP * FREQ_AIR_STEP;   // Those two are 8.33 kHz channels
    }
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
    finestep = false;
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
#ifdef HAS_AIR_BAND
    case BAND_AIR: {
      byte mode = radio.demodAIR;
      unsigned long fine = AirModeFollow(frequency_AIR * 100L, freq * 100L, true);
      frequency_AM = fine / 100;
      frequency_AIR = frequency_AM;
      if (FineActive()) radio.SetFreqFine(frequency_AIR, fine % 100); else radio.SetFreqAIR(frequency_AIR);
      if (mode != radio.demodAIR) AirModeShow();
      break;
    }
#endif
  }
  radio.clearRDS(fullsearchrds);
  RDSSpyReset();
}

// Returns 0 = rejected, 1 = applied, 2 = band picker popup opened for an ambiguous entry.
int TuneFreq(int temp) {
  aftest = true;
  aftimer = millis();

  byte matchBands[FREQ_INPUT_BANDS];
  int matchFreqs[FREQ_INPUT_BANDS];
  byte count = FindBandMatches(temp, matchBands, matchFreqs);

  if (count == 0) {
    if (audiofeedback) EdgeBeeper();
    radio.clearRDS(fullsearchrds);
    RDSSpyReset();
    return 0;
  }

  if (count == 1) {
    ApplyBandMatch(matchBands[0], matchFreqs[0]);
    return 1;
  }

  // Valid in more than one band: a popup with the choices, e.g. FM 96.80 MHz or SW 9680 kHz.
  // The current band is preselected, so a second Enter stays in the band you are listening to.
  freqPickerCount = count;
  freqPickerSel = 0;
  for (byte i = 0; i < count; i++) {
    freqPickerBands[i] = matchBands[i];
    freqPickerFreqs[i] = matchFreqs[i];
    if (matchBands[i] == band) freqPickerSel = i;
  }
  freqBandPicker = true;
  BuildFreqBandPicker();
  return 2;
}

void OpenFreqInput(int value) {
  cueOpen();
  tottimer = millis();
  screensavertimer = millis();
  freq_in = value;
  freqInputBand = band;
  for (byte i = FREQ_INPUT_BANDS; i-- > 0 && !BandSelectable(band);) {                           // E.g. on a memory channel of another band
    if (BandSelectable(freqInputBands[i])) freqInputBand = freqInputBands[i];
  }
  freqKeyFocus = FREQ_INPUT_OK;
  rotary = 0;
  rotarycounter = 0;
  touchrepeat = false;
  freqkeypadtune = true;
  BuildFreqKeypad();
}

// Leaves direct frequency entry: MODE, the X key and a confirmed entry all clear the same state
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

// Moves the highlight on the band picker; dir means the same as in MenuUpDown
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

  showFreqBandPicker();
  cuePosition(freqPickerSel, freqPickerCount);
}

// Tunes the highlighted row and leaves the picker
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
  byte bands[FREQ_INPUT_BANDS];
  int freqs[FREQ_INPUT_BANDS];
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
      AnnounceFreq();
    }
    return;
  }
  // Invalid or empty input stays editable, without changing the tuner.
  showFreqInputStatus();
  tft.drawRect(4, 30, 312, 34, SignificantColor);
  cueError();
}

// DP-666 key while the entry screen is open.
void FreqInputNumber(int num) {
  tottimer = millis();
  screensavertimer = millis();
  if (num >= 0 && num <= 9) {
    if (freq_in < (AirBandAvailable() ? 100000 : 10000)) freq_in = freq_in * 10 + num;
    showFreqInputStatus();
    cueDigit(num);
  } else if (num == 13) {
    FreqKeypadConfirm();
  }
}

void FreqInputBackspace() {
  freq_in /= 10;
  showFreqInputStatus();
  cueBack();
}

// Activates a control: the band buttons, then the keypad cells (7 and 11 are empty).
void FreqInputAction(byte focus) {
  tottimer = millis();
  screensavertimer = millis();
  if (focus < FREQ_INPUT_BANDS) {
    freqInputBand = freqInputBands[focus];
    showFreqInputStatus();
    cuePosition(focus, FREQ_INPUT_BANDS);
    return;
  }
  switch (focus - FREQ_INPUT_BANDS) {
    case 0: case 1: case 2: FreqInputNumber(focus - FREQ_INPUT_BANDS + 1); break;
    case 4: case 5: case 6: FreqInputNumber(focus - FREQ_INPUT_BANDS); break;
    case 8: case 9: case 10: FreqInputNumber(focus - FREQ_INPUT_BANDS - 1); break;
    case 3: cueBack(); CancelFreqEntry(); break;
    case 12: freq_in = 0; showFreqInputStatus(); cueBack(); break;
    case 13: FreqInputNumber(0); break;
    case 14: FreqInputBackspace(); break;
    case 15: FreqKeypadConfirm(); break;
  }
}

// Rotary encoder moves the focus; same direction rule as MenuUpDown.
void FreqInputMove(bool dir) {
  rotary = 0;
  bool forward = (hardwaremodel == BASE_ILI9341) ? dir : !dir;
  int step = forward ? 1 : FREQ_INPUT_CONTROLS - 1;
  byte previous = freqKeyFocus;
  do {
    freqKeyFocus = (freqKeyFocus + step) % FREQ_INPUT_CONTROLS;
  } while (!FreqInputControlVisible(freqKeyFocus));
  drawFreqInputControl(previous);
  drawFreqInputControl(freqKeyFocus);
  cuePosition(freqKeyFocus, FREQ_INPUT_CONTROLS);
}

// BAND button steps through the band buttons.
void FreqInputCycleBand() {
  cueValue(true);
  byte i = 0;
  while (i < FREQ_INPUT_BANDS && freqInputBands[i] != freqInputBand) i++;
  do i = (i + 1) % FREQ_INPUT_BANDS; while (!FreqInputControlVisible(i));
  freqInputBand = freqInputBands[i];
  showFreqInputStatus();
}

void NumpadBackspace() {
  if (!DirectFrequencyEntryActive()) return;
  freq_in /= 10;
  if (freq_in) ShowNum(freq_in); else ShowFreq(0);
  cueBackspace();
}

void NumpadProcess(int num) {
  if (scandxmode) {
    if (num == 127) {
      ShowFreq(5);
      ShowFreq(0);
    }
  } else if (tunemode == TUNE_MEM) {
    if (num == 127) {
      OpenDXModeMenu();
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
          ShowNum(freq_in, SignificantColor, SignificantColorSmooth);                           // Flash and go back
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
    }
  } else {
    if (num == 127) {
      OpenDXModeMenu();
    } else if (num == 13) {
      if (freq_in != 0) {
        int result = TuneFreq(freq_in);
        if (result == 1) {
          if (XDRGTKUSB || XDRGTKTCP) {
            AnnounceFreq();
          }
          if (!memorystore) {
            if (!memtune) radio.clearRDS(fullsearchrds);
            memtune = false;
            ShowFreq(0);
            store = true;
          }
        } else if (result == 0) {
          ShowNum(freq_in, SignificantColor, SignificantColorSmooth);
          cueError();
          delay(1000);
          ShowFreq(0);
        }
      } else {
        ShowFreq(0);
      }
      if (!freqkeypadtune && !freqBandPicker) freq_in = 0;
    } else {
      if (freq_in < (AirBandAvailable() ? 100000 : 10000)) {
        freq_in = freq_in * 10 + num;
      }
      ShowNum(freq_in);
      cueDigit(num);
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
  if (!autologged && RDSstatus && radio.rds.piLocked) {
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
  uint8_t r = ((color >> 11) & 0x1F) * 8;
  uint8_t g = ((color >> 5) & 0x3F) * 4;
  uint8_t b = (color & 0x1F) * 8;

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
  if (number >= language_entrynumber) return "Overflow";
  return (const char*)pgm_read_ptr(&(myLanguage[language][number]));
}

void WaitSetupControlsReleased() {
  while (ReadButton(ROTARY_BUTTON) == LOW || ReadButton(BWBUTTON) == LOW ||
         ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW) delay(10);
#ifdef ATTAKY
  uint16_t x, y;
  while (AttakyTouchRead(x, y)) delay(10);
#else
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    while (tft.getTouchRawZ() > 100) delay(10);
  }
#endif
  rotary = 0;
  rotarycounter = 0;
}

void RunTouchCalibration() {
#ifdef ATTAKY
  return;                                                                                       // The capacitive panel needs no calibration
#else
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
#endif
}

// Rotation and colour order of the panel. Standard panels are BGR and landscape at
// rotation 3 / 1; the ARS panel is RGB and landscape at rotation 0 / 2. The colour
// order is written explicitly, so the build-time TFT_RGB_ORDER no longer matters.
void SetDisplayRotation() {
  byte r = arsdisplay ? (displayflip ? 2 : 0) : (displayflip ? 1 : 3);
  tft.setRotation(r);
#ifndef ATTAKY                                                                                  // The ST7789 table of TFT_eSPI is right for the Attaky panel
  static const uint8_t madctl[4] = {TFT_MAD_MX, TFT_MAD_MV, TFT_MAD_MY, TFT_MAD_MX | TFT_MAD_MY | TFT_MAD_MV};
  tft.writecommand(TFT_MADCTL);
  tft.writedata(madctl[r] | (arsdisplay ? TFT_MAD_RGB : TFT_MAD_BGR));
#endif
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
#ifndef ATTAKY                                                                                  // The Attaky touch mapping follows displayflip by itself
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    // A 180 degree turn reverses both touch axes; the measured raw ranges stay valid.
    TouchCalData[4] ^= 0x06;
    tft.setTouch(TouchCalData);
    EEPROM.writeUInt(EE_UINT16_CALTOUCH5, TouchCalData[4]);
  }
#endif
  EEPROM.writeByte(EE_BYTE_DISPLAYFLIP, displayflip);
  EEPROM.commit();
}
