"""Makes a crash report readable: python tools/crash_report.py REPORT ELF

REPORT: the file from the server. ELF: build/rmx_mower_autopilot.elf of the same build of the firmware.
Run it in a terminal of ESP-IDF. When the names of the tasks are missing, run it again: the first start of GDB can be too slow.
The stacks can hold secrets, so do not publish the output."""
import subprocess
import sys

if len(sys.argv) != 3:
    sys.exit(__doc__)
sys.exit(subprocess.call([sys.executable, "-m", "esp_coredump", "info_corefile", "--core-format", "raw", "--core", sys.argv[1], sys.argv[2]]))
