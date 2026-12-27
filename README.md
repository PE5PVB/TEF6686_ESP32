[![contributions welcome](https://img.shields.io/badge/contributions-welcome-brightgreen.svg?style=flat)](https://github.com/PE5PVB/TEF6686_ESP32#contributing)
[![License](https://img.shields.io/badge/license%20-%20GNU_GPLv3-GPLv3?color=blue)](https://github.com/PE5PVB/TEF6686_ESP32/blob/main/LICENSE)

# Note:
The version in the repository is an ongoing development. It could and will contain bugs. To make sure you use the latest fully tested firmware, check the releases!



# TEF6686_ESP32
Advanced Tuner software for NXP TEF668x tuners with ESP32 board\
More information: https://www.pe5pvb.nl/tef6686/

## Wiki
- [About the software & features](https://github.com/PE5PVB/TEF6686_ESP32/wiki)
- [Getting started](https://github.com/PE5PVB/TEF6686_ESP32/wiki#getting-started)
- [How to install the software](https://github.com/PE5PVB/TEF6686_ESP32/wiki/Installing-the-software)
- [How to use memory channels](https://github.com/PE5PVB/TEF6686_ESP32/wiki/How-to-use-memory-channels)
- [How to use the FM DX scanner](https://github.com/PE5PVB/TEF6686_ESP32/wiki/How-to-use-the-FM-DX-scanner)
- [Menu options explained](https://github.com/PE5PVB/TEF6686_ESP32/wiki/Menu-options-explained)

## Contributing
We are open for a new ideas in our project. Feel free to share your thoughts in [Discussions](https://github.com/PE5PVB/TEF6686_ESP32/discussions).\
You can also contribute your own code using [Pull Requests](https://github.com/PE5PVB/TEF6686_ESP32/pulls). We will review it and merge into main branch.

You are using our software and you found a difficulty? Please create new [issue](https://github.com/PE5PVB/TEF6686_ESP32/issues) and describe your problem.

We also would like to invite you to join our Discord community where we share our ideas and help each other with some issues.\
[<img alt="Join the TEF6686 Discord community!" src="https://i.imgur.com/lI9Tuxf.png" height="120">](https://discord.gg/ZAVNdS74mC)  

Special thanks to all [contributors](https://github.com/PE5PVB/TEF6686_ESP32/graphs/contributors). You are awesome! ❤️
## Attaky Radio series
The firmware also runs on the Attaky Core (ESP32-S3) with the FM/AM radio module. Build the PlatformIO env `attaky`, or uncomment `ATTAKY` in `src/config.h` for the Arduino IDE and follow the notes there. Keys: LEFT / RIGHT tune, UP / DOWN volume, SELECT is the encoder push, L1 is MODE, R1 is BAND (L1 + R1 held locks the keys), the ninth key is BW and POWER switches the screen off and on. The key combinations at power-up work as on the other models, with SELECT as the encoder push. Based on the port by [Attaky](https://github.com/Attaky-Module/TEF6686_ESP32).

## Shortwave schedule
The station names shown on LW, MW and SW come from the EiBi shortwave schedule by Eike Bierwirth, http://www.eibispace.de/. The tuner downloads the current schedule on request (Download EiBi schedule under AM settings) and stores a compact copy in its flash. EiBi lists are free to use within third-party software; please report mistakes in the schedule to EiBi, not here.

## License
This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation; either version 3 of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details. 

## If you like this software
[![Buy Me A Coffee](https://img.shields.io/badge/buy%20me%20a-coffee-yellow?logo=buymeacoffee)](https://www.buymeacoffee.com/pe5pvb)

