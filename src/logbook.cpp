#include "logbook.h"
#include "constants.h"
#include <EEPROM.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>

String UDPlogold = "";

// HTML-escape a CSV cell so RDS text cannot inject markup into the logbook page
static String htmlEscape(const String &text) {
  String out;
  out.reserve(text.length() + 8);
  for (unsigned int i = 0; i < text.length(); i++) {
    char c = text.charAt(i);
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c; break;
    }
  }
  return out;
}

// A field that holds a comma, a quote or a line break is written between quotes with the quotes
// doubled (RFC 4180), so RDS text can keep its commas and spreadsheets still read the file.
static String csvField(String text) {
  text.replace("\r", " ");
  text.replace("\n", " ");
  if (text.indexOf(',') < 0 && text.indexOf('"') < 0) return text;
  text.replace("\"", "\"\"");
  return "\"" + text + "\"";
}

// Take the next field from a CSV line, quoted or not, and return the index just past it
static int csvNext(const String &line, int start, String &cell) {
  cell = "";
  int i = start;
  if (i < (int)line.length() && line.charAt(i) == '"') {
    i++;
    while (i < (int)line.length()) {
      char c = line.charAt(i);
      if (c == '"') {
        if (i + 1 < (int)line.length() && line.charAt(i + 1) == '"') {                       // Doubled quote
          cell += '"';
          i += 2;
          continue;
        }
        i++;                                                                                   // Closing quote
        break;
      }
      cell += c;
      i++;
    }
    while (i < (int)line.length() && line.charAt(i) != ',') i++;                              // Anything up to the separator
  } else {
    int end = line.indexOf(',', i);
    if (end < 0) end = line.length();
    cell = line.substring(i, end);
    i = end;
  }
  return i + 1;                                                                                // Past the comma, or past the end
}

static const char PAGE_HEAD[] PROGMEM =
  "<!DOCTYPE html><html lang=\"en\"><head>"
  "<meta charset=\"UTF-8\">"
  "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">"
  "<style>"
  "body {background-color: rgb(32, 34, 40); color: white; font-family: 'Arial', sans-serif;}"
  "h1 {text-align: center; margin-top: 20px;font-size: 32px;}"
  "img {display: block; margin: 0 auto; max-width: 100%; height: auto; padding-top: 20px; cursor: pointer;}"
  "table {width: 90%; max-width: 1500px; margin: 0 auto; border-radius: 15px; overflow: auto; padding: 20px; background-color: #2e5049; border: 0; border-collapse: separate !important; border-spacing: 0;}"
  "thead th {font-size: 18px; cursor: pointer; position: relative; user-select: none; background-color: #3c7f6a;}"
  "th, td {padding: 10px; text-align: center;}"
  "thead th:first-child, tbody th:first-child {border-radius: 15px 0 0 15px;}"
  "thead th:nth-last-of-type(1), tbody th:nth-last-of-type(1) {border-radius: 0 15px 15px 0;}"
  "tbody td:nth-child(3) {font-weight: 700;}"
  "tbody td:nth-child(4) {color: #5bd6ab;}"
  "tbody td:nth-child(5) {color: #ddd;}"
  "tbody td:nth-child(11) {color: #5bd6ab;font-weight: bold;}"
  "thead th:nth-child(1) {width: 12%;} thead th:nth-child(2) {width: 5%;} thead th:nth-child(3) {width: 10%;} thead th:nth-child(4) {width: 5%;} thead th:nth-child(5) {width: 10%;} thead th:nth-child(6) {width: 5%;} thead th:nth-child(6) {width: 5%;}"
  "button {background-color: #4db691;font-family: 'Arial', sans-serif;border: 0;padding: 15px 20px;font-size: 14px;text-transform: uppercase;cursor: pointer;border-radius: 15px;font-weight: bold;color: rgb(32, 34, 40);display: block;margin: 20px auto;transition: 0.3s ease background-color;}"
  "button:hover {background-color: #5bd6ab;}"
  ".go-to-bottom {position: fixed;bottom: 30px;right: 30px;z-index: 100;}"
  ".sort-icon {position: absolute;right: 10px;top: 50%;transform: translateY(-50%);color: #ccc;}"
  "@media (max-width: 768px) {table {width: 100%;}th, td {font-size: 14px;padding: 8px;}}"
  "a { text-decoration:none };"
  "</style>"
  "</head><body>";

static const char PAGE_SCRIPT[] PROGMEM =
  "<script>"
  "function sortTable(columnIndex) {"
  "var table = document.getElementById('logbookTable');"
  "var rows = Array.from(table.rows).slice(1);"
  "var isAscending = table.rows[0].cells[columnIndex].classList.toggle('asc');"
  "Array.from(table.rows[0].cells).forEach((th, index) => {"
  "if (index !== columnIndex) th.classList.remove('asc', 'desc');});"
  "rows.sort((a, b) => {"
  "var cellA = a.cells[columnIndex].textContent.trim();"
  "var cellB = b.cells[columnIndex].textContent.trim();"
  "return isAscending ? cellA.localeCompare(cellB) : cellB.localeCompare(cellA);});"
  "rows.forEach(row => table.appendChild(row));"
  "updateSortIcons(columnIndex, isAscending);}"
  "function updateSortIcons(columnIndex, isAscending) {"
  "document.querySelectorAll('th').forEach((th, index) => {"
  "th.querySelector('.sort-icon').textContent = '';"
  "if (index === columnIndex) {"
  "th.querySelector('.sort-icon').textContent = isAscending ? '▲' : '▼';}});}"
  "</script>";

// The page goes out in pieces, so a long logbook does not have to fit in memory as one String
static size_t freeBefore;                                                                       // Free memory with nothing waiting to be sent

static size_t FreeBytes() {
  return heap_caps_get_free_size(MALLOC_CAP_8BIT);
}

// What the browser has not confirmed yet stays in memory, so each part waits until most of that is gone
static void sendText(const char *text, size_t length) {
  while (length) {
    size_t part = min(length, (size_t)1000);
    webserver.sendContent(text, part);
    text += part;
    length -= part;
    for (byte i = 0; i < 50 && FreeBytes() + 1500 < freeBefore; i++) delay(2);
  }
}

static void sendPiece(String &html) {
  sendText(html.c_str(), html.length());
  html = "";
}

void handleRoot() {
  // The page needs about 18 kB for a moment, also with an empty logbook, of which 2 kB is taken by now. With less it
  // came cut off and the radio stood still for 8 to 14 seconds, so the browser is asked to come back
  if (FreeBytes() < 17000) {
    webserver.send(503, "text/html", "<meta http-equiv=\"refresh\" content=\"3\">Busy, trying again...");
    return;
  }
  if (!SPIFFS.exists("/logbook.csv")) {
    webserver.send(500, "text/plain", "Failed to open logbook");
    return;
  }

  freeBefore = FreeBytes();
  webserver.setContentLength(CONTENT_LENGTH_UNKNOWN);
  webserver.send(200, "text/html", "");
  sendText(PAGE_HEAD, sizeof(PAGE_HEAD) - 1);
  String html;

  html += "<a href=\"https://fmdx.org/\" target=\"_blank\">";
  html += "<img src=\"/logo.png\" alt=\"FMDX website\">";
  html += "</a>";

  html += "<h1>" + String(textUI(286)) + "</h1>";
  html += "<button onclick=\"window.location.href='/downloadCSV'\">" + String(textUI(287)) + "</button>";

  // Diagnostics line (issue #988): tells a reboot apart from a lost Wi-Fi link. Only here, the
  // serial port belongs to the applications that use it.
  uint64_t up = esp_timer_get_time() / 1000000ULL;
  char uptime[32];
  snprintf(uptime, sizeof(uptime), "%ud %02u:%02u:%02u", (unsigned)(up / 86400), (unsigned)((up / 3600) % 24), (unsigned)((up / 60) % 60), (unsigned)(up % 60));
  html += String("<p style=\"font-size:0.8em;color:#888;text-align:center\">") + VERSION + " | reset: " + resetReasonText + " | uptime: " + uptime +
          " | free heap: " + String(ESP.getFreeHeap()) + " (min " + String(ESP.getMinFreeHeap()) + ") | Wi-Fi links lost: " + String(wifiDisconnects) + "</p>";
  html += "<button class=\"go-to-bottom\" onclick=\" window.scrollTo(0, document.body.scrollHeight);\">" + String(textUI(289)) + "</button>";

  sendPiece(html);
  sendText(PAGE_SCRIPT, sizeof(PAGE_SCRIPT) - 1);
  fs::File file = SPIFFS.open("/logbook.csv", "r");                                           // Only now: an open file takes 6 kB

  html += "<table id=\"logbookTable\"><thead>";

  String header = "";
  if (file.available()) {
    header = file.readStringUntil('\n');
    html += "<tr>";
    int startIndex = 0;
    int columnIndex = 0;

    while (startIndex < (int)header.length()) {
      String column;
      startIndex = csvNext(header, startIndex, column);

      html += "<th onclick=\"sortTable(" + String(columnIndex) + ")\">" + htmlEscape(column);
      html += "<span class=\"sort-icon\"></span></th>";

      columnIndex++;
    }
    html += "<th></th></tr></thead><tbody>";
  }

  freeBefore = FreeBytes();
  bool hasData = false;
  int piCodeIndex = -1, frequencyIndex = -1;

  int startIndex = 0, columnIndex = 0;
  while (startIndex < (int)header.length()) {
    String column;
    startIndex = csvNext(header, startIndex, column);

    if (column.equalsIgnoreCase("PI")) piCodeIndex = columnIndex;
    if (column.equalsIgnoreCase("Frequency")) frequencyIndex = columnIndex;

    columnIndex++;
  }

  if (file.available()) hasData = true;

  if (logcounter < 130) {
    while (file.available()) {
      String line = file.readStringUntil('\n');
      if (line.length() > 0) {
        html += "<tr>";

        String piCode = "", freqCell = "";
        startIndex = 0, columnIndex = 0;

        while (startIndex < (int)line.length()) {
          String cell;
          startIndex = csvNext(line, startIndex, cell);

          if (columnIndex == piCodeIndex) piCode = cell;
          if (columnIndex == frequencyIndex) freqCell = cell;

          html += "<td>" + htmlEscape(cell) + "</td>";
          columnIndex++;
        }

        freqCell.replace(" MHz", "");

        html += "<td><a href =\"https://maps.fmdx.org/#qth=&freq=" + htmlEscape(freqCell) + "&findPi=" + htmlEscape(piCode) + "\"target=\"_blank\">🌐</a></td>";
        html += "</tr>";
        if (html.length() > 1000) sendPiece(html);
      }
    }

    file.close();
  } else {
    file.close();
    html += "<tr><td colspan=\"100%\" style=\"text-align: center; color: red;\">" + String(textUI(299)) + "</td></tr>";
  }

  if (!hasData) {
    html += "<tr><td colspan=\"100%\" style=\"text-align: center; color: red;\">" + String(textUI(288)) + "</td></tr>";
  }

  html += "</table>";
  html += "</body></html>";

  sendPiece(html);
  webserver.sendContent("");                                                                   // The end of the page
}

void handleDownloadCSV() {
  fs::File file = SPIFFS.open("/logbook.csv", "r");
  if (!file) {
    webserver.send(500, "text/plain", "Failed to open logbook for download");
    return;
  }

  webserver.sendHeader("Content-Disposition", "attachment; filename=logbook.csv");
  webserver.setContentLength(file.size());
  webserver.send(200, "text/csv", "");
  freeBefore = FreeBytes();
  char part[512];
  size_t length;
  while ((length = file.read((uint8_t *)part, sizeof(part))) > 0) sendText(part, length);
  file.close();
}

bool handleCreateNewLogbook() {
  if (SPIFFS.exists("/logbook.csv")) {
    if (!SPIFFS.remove("/logbook.csv")) {
      return false;
    }
  }

  fs::File file = SPIFFS.open("/logbook.csv", "w");
  if (!file) {
    return false;
  }

  String header = "Date,Time,Frequency,PI,Signal,Stereo,TA,TP,PTY,ECC,PS,Radiotext,Long PS\n";
  file.print(header);

  file.flush();
  file.close();

  logcounter = 0;
  EEPROM.writeUInt(EE_UINT16_LOGCOUNTER, logcounter);
  EEPROM.commit();

  return true;
}

// Returns 0 when the row is stored, 1 when the file cannot be written, 2 when the logbook is full
byte addRowToCSV() {
  if (SPIFFS.totalBytes() - SPIFFS.usedBytes() < 1024 || logcounter > 1500) {   // A row with a long RT and eRT can exceed 150 bytes, and SPIFFS needs a free page
    return 2;
  }

  // Older logbooks have no Long PS column; only add the cell when the header has it
  bool hasLongPSColumn = false;
  fs::File check = SPIFFS.open("/logbook.csv", "r");
  if (check) {
    hasLongPSColumn = check.readStringUntil('\n').indexOf("Long PS") >= 0;
    check.close();
  }

  fs::File file = SPIFFS.open("/logbook.csv", "a");
  if (!file) {
    return 1;
  }

  String currentDateTime = getCurrentDateTime(false);

  int freqInt = (band == BAND_OIRT) ? (int)frequency_OIRT : (int)frequency;
  int adjustedFreq = freqInt + (band != BAND_OIRT ? ConverterSet * 100 : 0);
  String frequencyFormatted = String(adjustedFreq / 100) + "." +
                              ((adjustedFreq % 100 < 10) ? "0" : "") +
                              String(adjustedFreq % 100) + " MHz";

  int SStatusPrint = 0;                                                        // In tenths of the unit
  if (unit == 0) SStatusPrint = SStatus;  // dBuV
  else if (unit == 1) SStatusPrint = ((SStatus * 100) + 10875) / 100;  // dBf
  else if (unit == 2) SStatusPrint = round((float(SStatus) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0);  // dBm

  String signal = String(SStatusPrint < 0 && SStatusPrint > -10 ? "-" : "") + String(SStatusPrint / 10) + "." + String(abs(SStatusPrint % 10));   // -0.x loses its sign in the division
  if (unit == 0) signal += " dBμV";
  else if (unit == 1) signal += " dBf";
  else if (unit == 2) signal += " dBm";

  String radioText = String(radio.rds.stationText + " " + radio.rds.stationText32);
  if (radio.rds.hasEnhancedRT) {
    radioText += " eRT: " + String(radio.rds.enhancedRTtext);
  }

  // Quote the station name and radio text where needed so their commas survive. During a DX
  // scan the radio text is only logged when the hold time gives it a chance to arrive.
  String stationName = csvField(radio.rds.stationName);
  String radioTextModified = csvField((scanhold > 4 || !scandxmode) ? radioText : "");
  String stationNameLong = csvField(radio.rds.hasLongPS ? radio.rds.stationNameLong : "");

  String TA = radio.rds.hasTA ? "•" : " ";
  String TP = radio.rds.hasTP ? "•" : " ";
  String StereoMark = radio.getStereoStatus() ? "•" : " ";
  String pty = String(radio.rds.stationTypeCode);
  String ECC = "--";
  if (radio.rds.hasECC) {
    char eccBuffer[3];
    snprintf(eccBuffer, sizeof(eccBuffer), "%02X", radio.rds.ECC);
    ECC = String(eccBuffer);
  }

  String row = currentDateTime + "," +
               frequencyFormatted + "," +
               String(radio.rds.picode).substring(0, 4) + "," +
               signal + "," +
               StereoMark + "," +
               TA + "," +
               TP + "," +
               pty + "," +
               ECC + "," +
               stationName + "," +
               radioTextModified +
               (hasLongPSColumn ? "," + stationNameLong : "") + "\n";

  if (file.print(row)) {
    file.close();
    logcounter++;
    EEPROM.writeUInt(EE_UINT16_LOGCOUNTER, logcounter);
    EEPROM.commit();
    return 0;
  } else {
    file.close();
    return 1;
  }
}

// Date and time as two CSV fields, "-,-" when the clock is not set. With inUTC the time is UTC
// and the offset to local time follows as a third field.
String getCurrentDateTime(bool inUTC) {
  if (!rtcset) {
    return "-,-";
  }

  struct tm timeInfo;
  if (!getLocalTime(&timeInfo, 0)) {                  // Timeout 0: the default waits up to 5 s when the year is before 2017
    return "-,-";
  }

  time_t currentEpoch = mktime(&timeInfo);

  String utcOffset;

  if (!inUTC) {
    currentEpoch += (NTPupdated ? NTPoffsetSeconds() : radio.rds.offset);

    if (NTPupdated && autoDST) {
      struct tm tempTimeInfo;
      localtime_r(&currentEpoch, &tempTimeInfo);
      if (isDST(mktime(&tempTimeInfo))) {
        currentEpoch += 3600;
      }
    }
  } else {
    utcOffset = UTCoffsetText(NTPupdated ? NTPoffsetSeconds() : radio.rds.offset);
  }

  localtime_r(&currentEpoch, &timeInfo);

  char buf[20];
  String minutesSeconds = String(":") + (timeInfo.tm_min < 10 ? "0" : "") + String(timeInfo.tm_min) + ":" + (timeInfo.tm_sec < 10 ? "0" : "") + String(timeInfo.tm_sec);
  String timeText;

  if (clockampm) {                                    // MM/DD/YYYY,H:MM:SS AM
    strftime(buf, sizeof(buf), "%m/%d/%Y", &timeInfo);

    int hour = timeInfo.tm_hour;
    String ampm = (hour >= 12) ? "PM" : "AM";
    if (hour == 0) hour = 12;
    else if (hour > 12) hour -= 12;

    timeText = String(hour) + minutesSeconds + " " + ampm;
  } else {                                            // DD-MM-YYYY,H:MM:SS
    strftime(buf, sizeof(buf), "%d-%m-%Y", &timeInfo);
    timeText = String(timeInfo.tm_hour) + minutesSeconds;
  }

  if (inUTC) return String(buf) + "," + timeText + ", " + utcOffset + ",";
  return String(buf) + "," + timeText;
}

// European summer time: from the last Sunday of March, 2:00, to the last Sunday of October, 3:00
bool isDST(time_t t) {
  struct tm timeInfo;
  localtime_r(&t, &timeInfo);

  int month = timeInfo.tm_mon + 1;
  int day = timeInfo.tm_mday;
  int hour = timeInfo.tm_hour;
  int weekday = timeInfo.tm_wday;                     // 0 = Sunday

  if (month == 3) {
    int lastSunday = 31 - ((weekday + 31 - day) % 7);
    return day > lastSunday || (day == lastSunday && hour >= 2);
  }

  if (month == 10) {
    int lastSunday = 31 - ((weekday + 31 - day) % 7);
    return day < lastSunday || (day == lastSunday && hour < 3);
  }

  return month > 3 && month < 10;
}

void handleLogo() {
  freeBefore = FreeBytes();
  webserver.setContentLength(sizeof(logo_png));
  webserver.send(200, "image/png", "");
  sendText((const char *)logo_png, sizeof(logo_png));
}

void printLogbookCSV() {
  fs::File file = SPIFFS.open("/logbook.csv", "r");
  if (!file) {
    Serial.println("Failed to open logbook!");
    return;
  }

  Serial.println("===== Start of logbook.csv =====");

  while (file.available()) {
    String line = file.readStringUntil('\n');
    Serial.println(line);
  }

  file.close();

  Serial.println("===== End of logbook.csv =====");
}

void sendUDPlog() {
  String currentDateTime = getCurrentDateTime(true);

  int freqInt = (band == BAND_OIRT) ? (int)frequency_OIRT : (int)frequency;
  int adjustedFreq = freqInt + (band != BAND_OIRT ? ConverterSet * 100 : 0);
  String frequencyFormatted = String(adjustedFreq / 100) + "." +
                              ((adjustedFreq % 100 < 10) ? "0" : "") +
                              String(adjustedFreq % 100);

  int SStatusPrint = 0;                                                        // In tenths of the unit
  if (unit == 0) SStatusPrint = SStatus;  // dBuV
  else if (unit == 1) SStatusPrint = ((SStatus * 100) + 10875) / 100;  // dBf
  else if (unit == 2) SStatusPrint = round((float(SStatus) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0);  // dBm

  String signal = String(SStatusPrint < 0 && SStatusPrint > -10 ? "-" : "") + String(SStatusPrint / 10) + "." + String(abs(SStatusPrint % 10));   // -0.x loses its sign in the division
  if (unit == 0) signal += " dBμV";
  else if (unit == 1) signal += " dBf";
  else if (unit == 2) signal += " dBm";

  String radioText = String(radio.rds.stationText + " " + radio.rds.stationText32);
  if (radio.rds.hasEnhancedRT) {
    radioText += " eRT: " + String(radio.rds.enhancedRTtext);
  }

  // The receiving program splits on every comma, so commas in the texts become spaces
  String stationName = radio.rds.stationName;
  stationName.replace(",", " ");
  String radioTextModified = radioText;
  radioTextModified.replace(",", " ");

  String ECC = "";
  if (radio.rds.hasECC) {
    char eccBuffer[3];
    snprintf(eccBuffer, sizeof(eccBuffer), "%02X", radio.rds.ECC);
    ECC = String(eccBuffer);
  }

  String LIC = "";
  if (radio.rds.hasLIC) {
    char licBuffer[3];
    snprintf(licBuffer, sizeof(licBuffer), "%02X", radio.rds.LIC);
    LIC = String(licBuffer);
  }

  String AF = "";
  if (radio.rds.hasAF && radio.af_counter > 0) {
    for (byte i = 0; i < radio.af_counter; i++) {
      AF += String(radio.af[i].frequency / 100) + "." + String((radio.af[i].frequency % 100) / 10) +
            (i == radio.af_counter - 1 ? "" : ";");
    }
  }

  String EON = "";
  if (radio.eon_counter > 0) {
    for (byte i = 0; i < radio.eon_counter; i++) {
      EON += String(radio.eon[i].picode) +
             (radio.eon[i].ps.length() > 0 ? String(";" + radio.eon[i].ps) : ";") +
             (radio.eon[i].mappedfreq > 0 ? String(";" + String(radio.eon[i].mappedfreq / 100) + "." + String((radio.eon[i].mappedfreq % 100) / 10)) : ";") +
             (radio.eon[i].mappedfreq2 > 0 ? String(";" + String(radio.eon[i].mappedfreq2 / 100) + "." + String((radio.eon[i].mappedfreq2 % 100) / 10)) : ";") +
             (radio.eon[i].mappedfreq3 > 0 ? String(";" + String(radio.eon[i].mappedfreq3 / 100) + "." + String((radio.eon[i].mappedfreq3 % 100) / 10)) : ";") +
             (i == radio.eon_counter - 1 ? "" : ";");
    }
  }

  String CHIP = "";
  switch (chipmodel) {
    case 0: CHIP = "TEF6686"; break;
    case 1: CHIP = "TEF6687"; break;
    case 2: CHIP = "TEF6688"; break;
    case 3: CHIP = "TEF6689"; break;
    case 4: CHIP = "TEA685x"; break;
  }

  String RTPLUS = "";
  if (radio.rds.hasRDSplus) {
    RTPLUS += radio.rds.RTContent1 + ";" + radio.rds.RTContent2;
  }

  String row = CHIP + "," +
               VERSION + "," +
               String(scandxmode) + "," +
               currentDateTime + "," +
               frequencyFormatted + "," +
               String(radio.rds.picode).substring(0, 4) + "," +
               signal + "," +
               String(radio.getStereoStatus()) + "," +
               String(radio.rds.hasTA) + "," +
               String(radio.rds.hasTP) + "," +
               String(radio.rds.hasTMC) + "," +
               String(radio.rds.stationTypeCode) + "," +
               ECC + "," +
               LIC + "," +
               stationName + "," +
               radioTextModified + "," +
               AF + "," +
               EON + "," +
               RTPLUS + "\n";

  if (UDPlogold != row) {
    IPAddress broadcastIP = makeBroadcastAddress(remoteip);
    if (Udp.beginPacket(broadcastIP, 9100)) {                       // Without memory for the packet, print() would crash
      Udp.print(row);
      Udp.endPacket();
      UDPlogold = row;
    }
  }
}

IPAddress makeBroadcastAddress(IPAddress ip) {
  // Assumes a subnet mask of 255.255.255.0
  return IPAddress(ip[0], ip[1], ip[2], 255);
}