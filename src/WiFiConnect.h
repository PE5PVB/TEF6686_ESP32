/*!
   @file WiFiConnect.h

   WiFi Connection Manager with Captive Portal for ESP32.

   Provides WiFi auto-connect and a web-based configuration portal
   with support for custom user parameters.

   Based on WiFiConnect by Stuart Blair
   (https://github.com/smurf0969/WiFiConnect), itself derived from
   WiFiManager by tzapu (https://github.com/tzapu/WiFiManager).

   Simplified for ESP32-only use. Removed: ESP8266 support, OLED display,
   debug output, params-only portal, and callbacks.

   GNU General Public License v3.0
*/
#ifndef WiFiConnect_h
#define WiFiConnect_h

#include <Arduino.h>
#include <WiFi.h>
#include <FS.h>
using fs::FS;              // ESP32 core 3.x: WebServer.h needs FS in global scope
#include <WebServer.h>
#include <DNSServer.h>
#include <esp_wifi.h>
#include <memory>

#define WiFiConnect_MAX_PARAMS 10

// Unique per chip, from the eFuse MAC
#define ESP_getChipId() ((uint32_t)ESP.getEfuseMac())

extern const char* textUI(uint16_t number);

void setWiFiCountryWorldwide();

class WiFiConnect;

// A custom parameter of the configuration portal: a plain HTML label or an input field
class WiFiConnectParam {
public:
  WiFiConnectParam(const char *custom);                                       // Label only, no input field

  // Input field; a value saved from the form holds at most length - 1 characters
  WiFiConnectParam(const char *id, const char *placeholder, const char *defaultValue, int length);

  ~WiFiConnectParam();

  const char *getID();
  const char *getValue();
  const char *getPlaceholder();
  int         getValueLength();
  const char *getCustomHTML();

private:
  const char *_id;
  const char *_placeholder;
  char       *_value;
  int         _length;
  const char *_customHTML;

  void init(const char *id, const char *placeholder, const char *defaultValue, int length, const char *custom);
  void setValue(const char *newValue);

  friend class WiFiConnect;
};

// Connects to the last-known network, or opens an access point with a web page for configuration
class WiFiConnect {
public:
  WiFiConnect();

  boolean autoConnect();                                                      // Last-known network, 3 attempts of 10 s

  void addParameter(WiFiConnectParam *p);                                     // The pointer is kept: p must outlive the portal

  // Static IP configuration shown in the portal (call before startConfigurationPortal)
  void setStaticIP(boolean enabled, uint32_t ip, uint32_t gateway, uint32_t subnet);

  boolean getStaticIPEnabled();
  uint32_t getStaticIP();
  uint32_t getGateway();
  uint32_t getSubnetMask();

  // Blocks until configured or cancelled; cancelPin is a button (active LOW) that cancels, -1 for none
  boolean startConfigurationPortal(int8_t cancelPin = -1);

private:
  static const int RETRY_ATTEMPTS = 3;
  static const int CONNECTION_TIMEOUT_SECS = 10;
  static const byte DNS_PORT = 53;
  static const int MINIMUM_QUALITY = 8;

  int _paramsCount = 0;
  boolean _readyToConnect = false;
  String _ssid;
  String _password;

  boolean _staticIPEnabled = false;
  IPAddress _ip;
  IPAddress _gw;
  IPAddress _sn;

  WiFiConnectParam* _params[WiFiConnect_MAX_PARAMS];

  std::unique_ptr<DNSServer> dnsServer;
  std::unique_ptr<WebServer> server;

  char _apName[33];

  void setAPName();

  boolean autoConnect(const char *ssidName, const char *ssidPassword, WiFiMode_t acWiFiMode);

  void handleRoot();
  void handleWifi();
  void handleScan();
  void handleWifiSave();
  void handleLogo();
  void handleNotFound();
  void beginPage();
  void sendPart(String &page);

  boolean captivePortal();
  boolean isIp(String str);
  String  toStringIp(IPAddress ip);
  int     getRSSIasQuality(int RSSI);
};

#endif
