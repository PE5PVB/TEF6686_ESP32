#ifndef LANGUAGE_H
#define LANGUAGE_H

// English only (DP-666 speech build); generated from language.h
// [number of languages][number of texts]

static const char* const myLanguage[1][372] PROGMEM = {
  { "English", // English
    "Rotary direction changed", // 1
    "Please release button", // 2
    "Screen flipped", // 3
    "Calibrate analog meter", // 4
    "USB mode", // 5
    "Encoder set to optical", // 6
    "Encoder set to standard", // 7
    "FM/AM receiver", // 8
    "Tuner: !None!", // 9
    "Volume", // 10
    "Converter", // 11
    "Low band edge", // 12
    "High band edge", // 13
    "FM RF Level offset", // 14
    "Stereo threshold", // 15
    "High Cut corner", // 16
    "Highcut threshold", // 17
    "Low level threshold", // 18
    "Brightness", // 19
    "Set volume", // 20
    "Converter offset", // 21
    "Low band edge", // 22
    "High band edge", // 23
    "Level offset", // 24
    "Stereo separation threshold", // 25
    "High cut corner frequency", // 26
    "High cut threshold", // 27
    "Low level threshold", // 28
    "Display brightness", // 29
    "Off", // 30
    "On", // 31
    "PRESS MODE TO EXIT AND STORE", // 32
    "PRESS BAND TO CLOSE", // 33
    "SCANNING...", // 34
    "Tuner not detected", // 35
    "AM antenna attenuation", // 36 (speech build: the TEF command is an attenuator, 0 = full sensitivity)
    "FM AGC", // 37
    "Show RDS errors", // 38
    "Language", // 39
    "Choose language", // 40
    "PI locked CT sync", // 41
    "Error! No RDS signal", // 42
    "Softmute FM", // 43
    "Softmute AM", // 44
    "Audio feedback", // 45
    "Region", // 46
    "Europe", // 47
    "USA", // 48
    "Show underscore in RDS", // 49
    "PS only", // 50
    "Wi-Fi active", // 51
    "Configure Wi-Fi", // 52
    "Connect to: ", // 53
    "to configure Wi-Fi", // 54
    "Trying to connect Wi-Fi", // 55
    "FAILED!", // 56
    "CONNECTED!", // 57
    "Stationlist client IP", // 58
    "Show SW wavelength", // 59
    "RDS filter", // 60
    "Show PI errors", // 61
    "Use squelch", // 62
    "Audio level meter", // 63
    "AM Noise blanker", // 64
    "FM Noise blanker", // 65
    "Defaults loaded", // 66
    "Audio output", // 67
    "Allow tuning without\ndeactivating screensaver", // 68
    "Invert display colors", // 69
    "About software", // 70
    "Main code:", // 71
    "Contributors:", // 72
    "Unknown", // 73
    "Screensaver options", // 74
    "Auto Power off", // 75
    "Screen off", // 76
    "Theme", // 77
    "Skin", // 78
    "Detected applications", // 79
    "Min.", // 80
    "Dynamic SPI speed", // 81
    "Scan sensitivity", // 82
    "NONE", // 83
    "Software version", // 84
    "Frequency font", // 85
    "Auto", // 86
    "No AF available", // 87
    "No EON available", // 88
    "No RT+ available", // 89
    "FM default stepsize", // 90
    "Screensaver", // 91
    "Sec", // 92
    "Clock mode", // 93
    "1% brightness", // 94
    "25% brightness", // 95
    "50% brightness", // 96
    "AM RF Level offset", // 97
    "Signalmeter unit", // 98
    "Use AF", // 99
    "Select FM Band", // 100
    "Select AM Band", // 101
    "LW", // 102
    "MW", // 103
    "SW", // 104
    "FM", // 105
    "OIRT", // 106
    "Stop screen wake on tune", // 107
    "Model selector", // 108
    "Base", // 109
    "Portable", // 110
    "Portable touch", // 111
    "Title", // 112
    "Album", // 113
    "Track", // 114
    "Artist", // 115
    "Composition", // 116
    "Movement", // 117
    "Conductor", // 118
    "Composer", // 119
    "Band", // 120
    "Comment", // 121
    "Genre", // 122
    "News", // 123
    "Local news", // 124
    "Stockmarket", // 125
    "Sport", // 126
    "Lottery", // 127
    "Horoscope", // 128
    "Daily Diversion", // 129
    "Health", // 130
    "Event", // 131
    "Scene", // 132
    "Cinema", // 133
    "TV", // 134
    "Date/time", // 135
    "Weather", // 136
    "Traffic", // 137
    "Alarm", // 138
    "Advertisement", // 139
    "Website", // 140
    "Other", // 141
    "Short PS", // 142
    "Long PS", // 143
    "Now", // 144
    "Next", // 145
    "Part", // 146
    "Host", // 147
    "Editor", // 148
    "Frequency", // 149
    "Homepage", // 150
    "Subchannel", // 151
    "Hotline", // 152
    "Studio phone", // 153
    "Phone", // 154
    "SMS studio", // 155
    "SMS", // 156
    "Email hotline", // 157
    "Email studio", // 158
    "Email", // 159
    "Chat", // 160
    "Chat centre", // 161
    "Vote question", // 162
    "Vote centre", // 163
    "Place", // 164
    "Appointment", // 165
    "Identifier", // 166
    "Purchase", // 167
    "Get data", // 168
    "MW default stepsize", // 169
    "Tangerine", // 170
    "Ocean", // 171
    "Indigo", // 172
    "Battery options", // 173
    "Show voltage", // 174
    "Show percentage", // 175
    "RT buffering", // 176
    "Main settings", // 177
    "Audio settings", // 178
    "Display settings", // 179
    "RDS settings", // 180
    "FM settings", // 181
    "AM settings", // 182
    "Connectivity & clock", // 183
    "PRESS MODE TO RETURN", // 184
    "CoChannel Detector", // 185
    "CoChannel Detector\nsensitivity", // 186
    "CoChannel Detector\nthreshold", // 187
    "CoChannel Detector\ncounter", // 188
    "MAIN", // 189
    "AUDIO", // 190
    "DISPLAY", // 191
    "RDS", // 192
    "FM", // 193
    "AM", // 194
    "CONNECT", // 195
    "DX MODE", // 196
    "AUTO MEM", // 197
    "AM AGC", // 198
    "FM deemphasis", // 199
    "Small", // 200
    "Large", // 201
    "All", // 202
    "Fast PS", // 203
    "Default", // 204
    "Mute screen on\nXDRGTK connection", // 205
    "FMSI stereo\nimprovement", // 206
    "Function only available\non TEF6687/6689!", // 207
    "Function not available\non selected skin!", // 208
    "Begin scanning\nmemory channels", // 209
    "Stop scanning\nmemory channels", // 210
    "Wait time", // 211
    "Start DX scanning", // 212
    "FM DX Options", // 213
    "Abort! The start channel\nis marked as skipped.", // 214
    "Auto sort AF", // 215
    "Memory channels", // 216
    "Exclude", // 217
    "Only", // 218
    "Auto cancel scan", // 219
    "Correct PI", // 220
    "Signal", // 221
    "Mute audio\nwhile scanning", // 222
    "AIR", // 223
    "5 sec. bandbutton press", // 224
    "Power off", // 225
    "Screen off", // 226
    "Disabled", // 227
    "None", // 228
    "News", // 229
    "Current Affairs", // 230
    "Information", // 231
    "Sport", // 232
    "Education", // 233
    "Drama", // 234
    "Culture", // 235
    "Science", // 236
    "Varied", // 237
    "Pop Music", // 238
    "Rock Music", // 239
    "Easy Listening", // 240
    "Light Classical", // 241
    "Serious Classical", // 242
    "Other Music", // 243
    "Weather", // 244
    "Finance", // 245
    "Children's Progs", // 246
    "Social Affairs", // 247
    "Religion", // 248
    "Phone-In", // 249
    "Travel", // 250
    "Leisure", // 251
    "Jazz Music", // 252
    "Country Music", // 253
    "National Music", // 254
    "Oldies Music", // 255
    "Folk Music", // 256
    "Documentary", // 257
    "Alarm Test", // 258
    "Alarm!!!", // 259
    "Initial", // 260
    "Always", // 261
    "Show clock", // 262
    "Show long PS", // 263
    "Start frequency", // 264
    "Stop frequency", // 265
    "Start memory channel", // 266
    "Stop memory channel", // 267
    "Only store with RDS", // 268
    "Start auto memory", // 269
    "Auto memory", // 270
    "Stationlist ID", // 271
    "Found", // 272
    "Abort! Out of memorychannels", // 273
    "Abort! User pressed button", // 274
    "Scan finished without errors", // 275
    "Clear memory channels", // 276
    "cleared", // 277
    "Prevent double PI", // 278
    "Range", // 279
    "Full", // 280
    "Wait time on\nsignal only", // 281
    "Press highlighted corner", // 282
    "To calibrate touchscreen", // 283
    "Hold BW button to\nstop DX scanner", // 284
    "Select Bandwidth", // 285
    "Your logbook", // 286
    "Download logbook", // 287
    "Logbook is empty", // 288
    "Go to bottom", // 289
    "Entry added\nto the logbook", // 290
    "Error adding\nentry to the logbook", // 291
    "Clear logbook", // 292
    "Logbook cleared", // 293
    "Clear failed", // 294
    "Can't add entry!\nLogbook is full!", // 295
    "Autologger", // 296
    "Auto DST on NTP time", // 297
    "Set NTP time offset", // 298
    "The logbook contains over 130 entries, which the viewer cannot process. Please download the CSV file to process it.", // 299
    "Canada", // 300
    "Connect this device to a WiFi network to enable remote features.", // 301
    "Configure WiFi", // 302
    "Hidden network", // 303
    "WiFi Network Name", // 304
    "Enter SSID or tap a network above", // 305
    "Password", // 306
    "Enter password", // 307
    "Save and Connect", // 308
    "Scan again", // 309
    "Connecting to", // 310
    "Connected to", // 311
    "You may now close this page.", // 312
    "Could not connect to", // 313
    "Click here to try again", // 314
    "Options", // 315
    "Select WiFi", // 316
    "No networks found. Refresh to scan again.", // 317
    "Credentials Saved", // 318
    "Set XDRGTK password (max 8 characters)", // 319
    "Set rabbitears.info live bandscan user ID", // 320
    "Set rabbitears.info password", // 321
    "ID", // 322
    "DHCP", // 323
    "IP address", // 324
    "Subnet mask", // 325
    "Gateway", // 326
    "Direct tuning", // 327
    "Battery almost empty", // 328
    "PRESS ANY BUTTON TO CLOSE", // 329
    "Input settings", // 330
    "Frequency keypad", // 331
    "INPUT", // 332
    "MODE: BACK", // 333
    "Device settings", // 334
    "DEVICE", // 335
    "Screen settings", // 336
    "SCREEN", // 337
    "Reverse encoder", // 338
    "Optical encoder", // 339
    "Flip screen 180°", // 340
    "Invert colors", // 341
    "Analog meter", // 342
    "Factory reset", // 343
    "No", // 344
    "Yes", // 345
    "Start calibration?", // 346
    "Erase settings\nand presets?", // 347
    "Release all\ncontrols", // 348
    "Full scale", // 349
    "ARS display", // 350
    "On + morse", // 351
    "Speech", // 352 (speech build)
    "Speech rate", // 353 (speech build)
    "Speech volume", // 354 (speech build)
    "AM noise reduction", // 355 (speech build)
    "Screen reader", // 356 (speech build)
    "Screen off", // 357 (speech build)
    "SCREEN READER", // 358 (speech build)
    "Voice", // 359 (speech build)
    "English", // 360 (speech build)
    "Lithuanian", // 361 (speech build)
    "Verbosity", // 362 (speech build)
    "Full", // 363 (speech build)
    "Brief", // 364 (speech build)
    "Signal after tuning", // 365 (speech build)
    "Hourly time", // 366 (speech build)
    "Auto radio text", // 367 (speech build)
    "Tuning delay", // 368 (speech build)
    "Short", // 369 (speech build)
    "Normal", // 370 (speech build)
    "Long" // 371 (speech build)
  }
};

#endif
