#include "logbook.h"
#include "constants.h"
#include <EEPROM.h>
#include <esp_timer.h>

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

void handleRoot() {
  fs::File file = SPIFFS.open("/logbook.csv", "r");
  if (!file) {
    webserver.send(500, "text/plain", "Failed to open logbook");
    return;
  }

  String html = "<!DOCTYPE html><html lang=\"en\"><head>";
  html += "<meta charset=\"UTF-8\">";
  html += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">";

  // Add CSS styling
  html += "<style>";
  html += "body {background-color: rgb(32, 34, 40); color: white; font-family: 'Arial', sans-serif;}";
  html += "h1 {text-align: center; margin-top: 20px;font-size: 32px;}";
  html += "img {display: block; margin: 0 auto; max-width: 100%; height: auto; padding-top: 20px; cursor: pointer;}";
  html += "table {width: 90%; max-width: 1500px; margin: 0 auto; border-radius: 15px; overflow: auto; padding: 20px; background-color: #2e5049; border: 0; border-collapse: separate !important; border-spacing: 0;}";
  html += "thead th {font-size: 18px; cursor: pointer; position: relative; user-select: none; background-color: #3c7f6a;}";
  html += "th, td {padding: 10px; text-align: center;}";
  html += "thead th:first-child, tbody th:first-child {border-radius: 15px 0 0 15px;}";
  html += "thead th:nth-last-of-type(1), tbody th:nth-last-of-type(1) {border-radius: 0 15px 15px 0;}";
  html += "tbody td:nth-child(3) {font-weight: 700;}";
  html += "tbody td:nth-child(4) {color: #5bd6ab;}";
  html += "tbody td:nth-child(5) {color: #ddd;}";
  html += "tbody td:nth-child(11) {color: #5bd6ab;font-weight: bold;}";
  html += "thead th:nth-child(1) {width: 12%;} thead th:nth-child(2) {width: 5%;} thead th:nth-child(3) {width: 10%;} thead th:nth-child(4) {width: 5%;} thead th:nth-child(5) {width: 10%;} thead th:nth-child(6) {width: 5%;} thead th:nth-child(6) {width: 5%;}";
  html += "button {background-color: #4db691;font-family: 'Arial', sans-serif;border: 0;padding: 15px 20px;font-size: 14px;text-transform: uppercase;cursor: pointer;border-radius: 15px;font-weight: bold;color: rgb(32, 34, 40);display: block;margin: 20px auto;transition: 0.3s ease background-color;}";
  html += "button:hover {background-color: #5bd6ab;}";
  html += ".go-to-bottom {position: fixed;bottom: 30px;right: 30px;z-index: 100;}";
  html += ".sort-icon {position: absolute;right: 10px;top: 50%;transform: translateY(-50%);color: #ccc;}";
  html += "@media (max-width: 768px) {table {width: 100%;}th, td {font-size: 14px;padding: 8px;}}";
  html += "a { text-decoration:none };";
  html += "</style>";
  html += "</head><body>";

  // Add logo as a clickable link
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

  // Sorting function with icons
  html += "<script>";
  html += "function sortTable(columnIndex) {";
  html += "var table = document.getElementById('logbookTable');";
  html += "var rows = Array.from(table.rows).slice(1);";
  html += "var isAscending = table.rows[0].cells[columnIndex].classList.toggle('asc');";
  html += "Array.from(table.rows[0].cells).forEach((th, index) => {";
  html += "if (index !== columnIndex) th.classList.remove('asc', 'desc');});";
  html += "rows.sort((a, b) => {";
  html += "var cellA = a.cells[columnIndex].textContent.trim();";
  html += "var cellB = b.cells[columnIndex].textContent.trim();";
  html += "return isAscending ? cellA.localeCompare(cellB) : cellB.localeCompare(cellA);});";
  html += "rows.forEach(row => table.appendChild(row));";
  html += "updateSortIcons(columnIndex, isAscending);}";

  // Function to update the sort icons
  html += "function updateSortIcons(columnIndex, isAscending) {";
  html += "document.querySelectorAll('th').forEach((th, index) => {";
  html += "th.querySelector('.sort-icon').textContent = '';";
  html += "if (index === columnIndex) {";
  html += "th.querySelector('.sort-icon').textContent = isAscending ? '▲' : '▼';}});}";
  html += "</script>";

  html += "<table id=\"logbookTable\"><thead>";

  String header = "";
  if (file.available()) {
    header = file.readStringUntil('\n');
    html += "<tr>";
    int startIndex = 0;
    int columnIndex = 0;

    // Generate table headers with sorting functionality
    while (startIndex < (int)header.length()) {
      String column;
      startIndex = csvNext(header, startIndex, column);

      // Add clickable headers for sorting
      html += "<th onclick=\"sortTable(" + String(columnIndex) + ")\">" + htmlEscape(column);
      html += "<span class=\"sort-icon\"></span></th>";  // Sorting icon placeholder

      columnIndex++;
    }
    html += "<th></th></tr></thead><tbody>";
  }

  bool hasData = false;
  int piCodeIndex = -1, frequencyIndex = -1;

  // Identify column indices for PI code and Frequency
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
    // Generate rows
    while (file.available()) {
      String line = file.readStringUntil('\n');
      if (line.length() > 0) {
        html += "<tr>";

        String piCode = "", freqCell = "";
        startIndex = 0, columnIndex = 0;

        while (startIndex < (int)line.length()) {
          String cell;
          startIndex = csvNext(line, startIndex, cell);

          // Extract PI code and Frequency
          if (columnIndex == piCodeIndex) piCode = cell;
          if (columnIndex == frequencyIndex) freqCell = cell;

          html += "<td>" + htmlEscape(cell) + "</td>";
          columnIndex++;
        }

        // Remove " MHz" from Frequency
        freqCell.replace(" MHz", "");

        // Make row clickable
        html += "<td><a href =\"https://maps.fmdx.org/#qth=&freq=" + htmlEscape(freqCell) + "&findPi=" + htmlEscape(piCode) + "\"target=\"_blank\">🌐</a></td>";
        html += "</tr>";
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

  webserver.send(200, "text/html", html);
}

void handleDownloadCSV() {
  // Attempt to open the CSV file from SPIFFS in read mode
  fs::File file = SPIFFS.open("/logbook.csv", "r");

  // Check if the file was successfully opened
  if (!file) {
    // If the file could not be opened, send an error response
    webserver.send(500, "text/plain", "Failed to open logbook for download");
    return;  // Exit the function if the file cannot be opened
  }

  // Set the headers to specify that the response will be a CSV file for download
  webserver.sendHeader("Content-Type", "text/csv");  // Set MIME type for CSV files
  webserver.sendHeader("Content-Disposition", "attachment; filename=logbook.csv");  // Suggests the file name for download

  // Stream the CSV file content directly to the browser
  webserver.streamFile(file, "text/csv");

  // Close the file after streaming the content to release resources
  file.close();
}

bool handleCreateNewLogbook() {
  // Check if the file "logbook.csv" already exists
  if (SPIFFS.exists("/logbook.csv")) {
    // If it exists, delete the file
    if (!SPIFFS.remove("/logbook.csv")) {
      return false;
    }
  }

  // Create a new "logbook.csv" file in write mode
  fs::File file = SPIFFS.open("/logbook.csv", "w");
  if (!file) {
    return false;
  }

  // Write the header to the new CSV file
  String header = "Date,Time,Frequency,PI,Signal,Stereo,TA,TP,PTY,ECC,PS,Radiotext,Long PS\n";
  file.print(header);

  file.flush();
  file.close();

  logcounter = 0;
  EEPROM.writeUInt(EE_UINT16_LOGCOUNTER, logcounter);
  EEPROM.commit();

  return true;
}

byte addRowToCSV() {
  // Ensure there is at least 150 bytes of free space in SPIFFS before proceeding
  if (SPIFFS.totalBytes() - SPIFFS.usedBytes() < 1024 || logcounter > 1500) {   // A row with a long RT and eRT can exceed 150 bytes, and SPIFFS needs a free page
    return 2;  // Return 2 if insufficient free space is available
  }

  // Older logbooks have no Long PS column; only add the cell when the header has it
  bool hasLongPSColumn = false;
  fs::File check = SPIFFS.open("/logbook.csv", "r");
  if (check) {
    hasLongPSColumn = check.readStringUntil('\n').indexOf("Long PS") >= 0;
    check.close();
  }

  // Open the "logbook.csv" file in append mode
  fs::File file = SPIFFS.open("/logbook.csv", "a");

  // Check if the file could not be opened
  if (!file) {
    return 1;  // Return 1 if the file cannot be opened
  }

  // Fetch the current date and time as a string
  String currentDateTime = getCurrentDateTime(false);

  // Use a placeholder ("-,-") if the date and time could not be retrieved
  if (currentDateTime == "") {
    currentDateTime = "-,-";
  }

  // Prepare the frequency in a formatted string (e.g., "XX.XX MHz")
  int freqInt = (band == BAND_OIRT) ? (int)frequency_OIRT : (int)frequency;
  int adjustedFreq = freqInt + (band != BAND_OIRT ? ConverterSet * 100 : 0);
  String frequencyFormatted = String(adjustedFreq / 100) + "." +
                              ((adjustedFreq % 100 < 10) ? "0" : "") +
                              String(adjustedFreq % 100) + " MHz";

  // Calculate signal strength based on the selected unit
  int SStatusPrint = 0;
  if (unit == 0) SStatusPrint = SStatus;  // dBμV
  else if (unit == 1) SStatusPrint = ((SStatus * 100) + 10875) / 100;  // dBf
  else if (unit == 2) SStatusPrint = round((float(SStatus) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0);  // dBm

  // Format the signal strength with appropriate decimal places and unit
  String signal = String(SStatusPrint / 10) + "." + String(abs(SStatusPrint % 10));
  if (unit == 0) signal += " dBμV";
  else if (unit == 1) signal += " dBf";
  else if (unit == 2) signal += " dBm";

  // Prepare the radio text with station information, including enhanced options if available
  String radioText = String(radio.rds.stationText + " " + radio.rds.stationText32);
  if (radio.rds.hasEnhancedRT) {
    radioText += " eRT: " + String(radio.rds.enhancedRTtext);
  }

  // Quote the station name and radio text where needed so their commas survive. During a DX
  // scan the radio text is only logged when the hold time gives it a chance to arrive.
  String stationName = csvField(radio.rds.stationName);
  String radioTextModified = csvField((scanhold > 4 || !scandxmode) ? radioText : "");
  String stationNameLong = csvField(radio.rds.hasLongPS ? radio.rds.stationNameLong : "");

  // Handle ECC, PTY, TA, TP, and Stereo flag
  String TA = radio.rds.hasTA ? "•" : " ";
  String TP = radio.rds.hasTP ? "•" : " ";
  String StereoMark = radio.getStereoStatus() ? "•" : " ";
  String pty = String(radio.rds.stationTypeCode);
  String ECC = "--";
  if (radio.rds.hasECC) {
    char eccBuffer[3];  // Buffer to hold 2-digit hex value + null terminator
    snprintf(eccBuffer, sizeof(eccBuffer), "%02X", radio.rds.ECC);  // Format ECC as uppercase 2-digit hex
    ECC = String(eccBuffer);
  }

  // Construct the CSV row data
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

  // Write the row to the file and close it
  if (file.print(row)) {
    file.close();  // Successfully wrote to the file
    logcounter++;
    EEPROM.writeUInt(EE_UINT16_LOGCOUNTER, logcounter);
    EEPROM.commit();
    return 0;  // Return 0 to indicate success
  } else {
    file.close();  // Close the file if writing fails
    return 1;  // Return 1 to indicate failure
  }
}

String getCurrentDateTime(bool inUTC) {
  // Check if the RTC has been set
  if (!rtcset) {
    return "-,-";  // Return placeholder when the RTC is not set
  }

  // Use the ESP32's time functions to retrieve the current time
  struct tm timeInfo;
  if (!getLocalTime(&timeInfo, 0)) {                  // Timeout 0: the default waits up to 5 s when the year is before 2017
    return "-,-";  // Return placeholder if local time is unavailable
  }

  // Convert struct tm to time_t format
  time_t currentEpoch = mktime(&timeInfo);

  // UTC offset as text, for the log in UTC
  String utcOffset;

  if (!inUTC) {
    // Adjust for time zone offset and DST if not in UTC
    currentEpoch += (NTPupdated ? NTPoffsetSeconds() : radio.rds.offset); // Apply GMT offset if NTPupdated, else RDS offset

    // Apply DST adjustment if NTPupdated and autoDST are true
    if (NTPupdated && autoDST) {
      struct tm tempTimeInfo;
      localtime_r(&currentEpoch, &tempTimeInfo); // Convert to struct tm for DST calculation
      if (isDST(mktime(&tempTimeInfo))) { // Check if DST is in effect
        currentEpoch += 3600; // Add 1-hour DST offset
      }
    }
  } else {
    utcOffset = UTCoffsetText(NTPupdated ? NTPoffsetSeconds() : radio.rds.offset);
  }

  // Convert adjusted (or original) time back to struct tm format
  localtime_r(&currentEpoch, &timeInfo);

  // Buffer for formatted date-time string
  char buf[20];

  if (clockampm) {
    // USA format: MM/DD/YYYY, HH:MM:SS AM/PM
    strftime(buf, sizeof(buf), "%m/%d/%Y", &timeInfo);  // Format as MM/DD/YYYY

    // Format time in 12-hour format with AM/PM
    int hour = timeInfo.tm_hour;
    String ampm = (hour >= 12) ? "PM" : "AM";  // Determine AM or PM
    if (hour == 0) hour = 12;  // Convert 0 hour to 12 AM
    else if (hour > 12) hour -= 12;  // Convert to 12-hour format for PM

    String timeWithAMPM = String(hour) + ":" + (timeInfo.tm_min < 10 ? "0" : "") + String(timeInfo.tm_min) + ":" + (timeInfo.tm_sec < 10 ? "0" : "") + String(timeInfo.tm_sec) + " " + ampm;

    // Append UTC offset if inUTC
    if (inUTC) {
      String utcOffsetStr = ", " + utcOffset + ",";
      return String(buf) + "," + timeWithAMPM + utcOffsetStr;
    }

    // Return the final formatted date and time for the USA region
    return String(buf) + "," + timeWithAMPM;
  } else {
    // European format: DD-MM-YYYY, HH:MM:SS
    strftime(buf, sizeof(buf), "%d-%m-%Y", &timeInfo);  // Format as DD-MM-YYYY
    String timeEuropean = String(timeInfo.tm_hour) + ":" + (timeInfo.tm_min < 10 ? "0" : "") + String(timeInfo.tm_min) + ":" + (timeInfo.tm_sec < 10 ? "0" : "") + String(timeInfo.tm_sec); // Format time with leading zero if needed

    // Append UTC offset if inUTC
    if (inUTC) {
      String utcOffsetStr = ", " + utcOffset + ",";
      return String(buf) + "," + timeEuropean + utcOffsetStr;
    }

    return String(buf) + "," + timeEuropean;
  }
}

bool isDST(time_t t) {
  struct tm timeInfo;
  localtime_r(&t, &timeInfo); // Convert time_t to struct tm

  int month = timeInfo.tm_mon + 1; // tm_mon is 0-based, so add 1
  int day = timeInfo.tm_mday;     // tm_mday is the day of the month
  int hour = timeInfo.tm_hour;    // tm_hour is the hour of the day
  int weekday = timeInfo.tm_wday; // tm_wday is the day of the week (0 = Sunday)

  // DST starts last Sunday in March at 2:00 AM
  if (month == 3) {
    int lastSunday = 31 - ((weekday + 31 - day) % 7);
    if (day > lastSunday || (day == lastSunday && hour >= 2)) {
      return true;
    }
    return false;
  }

  // DST ends last Sunday in October at 3:00 AM
  else if (month == 10) {
    int lastSunday = 31 - ((weekday + 31 - day) % 7);
    if (day < lastSunday || (day == lastSunday && hour < 3)) {
      return true;
    }
    return false;
  }

  // DST is active from April to September
  else if (month > 3 && month < 10) {
    return true;
  }

  return false;
}

void handleLogo() {
  webserver.send_P(200, "image/png", (const char*)logo_png, sizeof(logo_png));
}

void printLogbookCSV() {
  // Attempt to open the CSV file stored in SPIFFS
  fs::File file = SPIFFS.open("/logbook.csv", "r");

  // Check if the file was successfully opened
  if (!file) {
    Serial.println("Failed to open logbook!");
    return;
  }

  // Print a message indicating the start of the file content
  Serial.println("===== Start of logbook.csv =====");

  // Read and print the contents of the file line by line
  while (file.available()) {
    String line = file.readStringUntil('\n');  // Read one line at a time
    Serial.println(line);  // Print the line to the Serial Monitor
  }

  // Close the file after reading
  file.close();

  // Print a message indicating the end of the file content
  Serial.println("===== End of logbook.csv =====");
}

void sendUDPlog() {
  // Get the current date and time as a string
  String currentDateTime = getCurrentDateTime(true);

  // Use a placeholder if the date and time could not be retrieved
  if (currentDateTime == "") {
    currentDateTime = "-,-";
  }

  // Format the frequency, adjusting based on the band and converter settings
  int freqInt = (band == BAND_OIRT) ? (int)frequency_OIRT : (int)frequency;
  int adjustedFreq = freqInt + (band != BAND_OIRT ? ConverterSet * 100 : 0);
  String frequencyFormatted = String(adjustedFreq / 100) + "." +
                              ((adjustedFreq % 100 < 10) ? "0" : "") +
                              String(adjustedFreq % 100);

  // Calculate signal strength and format it with the selected unit
  int SStatusPrint = 0;
  if (unit == 0) SStatusPrint = SStatus;  // dBμV
  else if (unit == 1) SStatusPrint = ((SStatus * 100) + 10875) / 100;  // dBf
  else if (unit == 2) SStatusPrint = round((float(SStatus) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0);  // dBm

  String signal = String(SStatusPrint / 10) + "." + String(abs(SStatusPrint % 10));
  if (unit == 0) signal += " dBμV";
  else if (unit == 1) signal += " dBf";
  else if (unit == 2) signal += " dBm";

  // Prepare the radio text with RDS station information and enhanced options
  String radioText = String(radio.rds.stationText + " " + radio.rds.stationText32);
  if (radio.rds.hasEnhancedRT) {
    radioText += " eRT: " + String(radio.rds.enhancedRTtext);
  }

  // Replace commas in the station name and radio text to avoid conflicts in the CSV format
  String stationName = radio.rds.stationName;
  stationName.replace(",", " ");
  String radioTextModified = radioText;
  radioTextModified.replace(",", " ");

  // Extract and format ECC (Extended Country Code) if available
  String ECC = "";
  if (radio.rds.hasECC) {
    char eccBuffer[3];
    snprintf(eccBuffer, sizeof(eccBuffer), "%02X", radio.rds.ECC);
    ECC = String(eccBuffer);
  }

  // Extract and format LIC (Language Identifier Code) if available
  String LIC = "";
  if (radio.rds.hasLIC) {
    char licBuffer[3];
    snprintf(licBuffer, sizeof(licBuffer), "%02X", radio.rds.LIC);
    LIC = String(licBuffer);
  }

  // Format the list of Alternative Frequencies (AF) if available
  String AF = "";
  if (radio.rds.hasAF && radio.af_counter > 0) {
    for (byte i = 0; i < radio.af_counter; i++) {
      AF += String(radio.af[i].frequency / 100) + "." + String((radio.af[i].frequency % 100) / 10) +
            (i == radio.af_counter - 1 ? "" : ";");
    }
  }

  // Format Enhanced Other Networks (EON) data if available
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

  // set Chipmodel
  String CHIP = "";
  switch (chipmodel) {
    case 0: CHIP = "TEF6686"; break;
    case 1: CHIP = "TEF6687"; break;
    case 2: CHIP = "TEF6688"; break;
    case 3: CHIP = "TEF6689"; break;
  }

  // Extract RT+ (RadioText Plus) content if available
  String RTPLUS = "";
  if (radio.rds.hasRDSplus) {
    RTPLUS += radio.rds.RTContent1 + ";" + radio.rds.RTContent2;
  }

  // Construct the data row to send via UDP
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

  // Send the data via UDP if it's new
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
  // Assuming a typical subnet mask of 255.255.255.0
  return IPAddress(ip[0], ip[1], ip[2], 255);
}