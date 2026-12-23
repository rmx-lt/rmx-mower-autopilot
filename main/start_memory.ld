/*
 * Until the main task runs, only two parts of the internal memory are free: the first one after the fixed data, and the
 * rest of the low-power memory. ESP-IDF and the driver of the Wi-Fi chip take 127200 bytes of them before app_main.
 * Without them the chip restarts without end. 4096 bytes are the margin.
 * After a change of ESP-IDF, of the Wi-Fi driver or of their settings, measure again: wiki Mower-Autopilot, "Memory at the start".
 */
ASSERT((0x4ff3afc0 - _heap_start_low) + (0x50110000 - _rtc_force_slow_end) >= 127200 + 4096,
       "Too much fixed data (.data, .bss, IRAM_ATTR, RTC_NOINIT_ATTR): the chip would restart without end before app_main. Make fixed data smaller, or take it with malloc after the start. See wiki Mower-Autopilot, Memory at the start.")
