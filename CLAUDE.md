# rmx-mower-autopilot — notes for agents

Project-wide agent rules live in the meta repo's [CLAUDE.md](https://github.com/rmx-lt/blade-of-grass/blob/development/CLAUDE.md); read it first. This file only adds what is specific to this repo.

## Firmware

The design is `.espstack/architecture/`: the brief (requirements first), the manifest, and the generated diagrams. Change it with the espstack plugin (`esp-mode`, playbook `arch-change`) before the code. Code never cites a requirement ID.

The first architecture covers the epic https://github.com/rmx-lt/rmx-mower-autopilot/issues/26. Each later epic adds its own requirements and components.

- Flash with `python tools/flash.py`: it builds, then flashes over USB when the board is connected, else through the server. Never erase the flash: the certificates of the mower are in it.
- Build with `idf.py` (ESP-IDF v6.1). PlatformIO has no board for the ESP32-P4. Commands, test sequences and settings: `wiki/Mower-Autopilot.md`.
- The board is a JC-ESP32P4-M3-DEV with chip revision v1.3. Its port is the CH340 of USB1. COM3 and COM4 of the owner's PC are Bluetooth.
- Run the host tests before each flash. `test/sim/` simulates the mower: when the wiring on wiki Mower-Hardware changes, change it there too.
- Each new component goes in the manifest first. `test/CMakeLists.txt` finds the code by itself.
