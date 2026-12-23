#pragma once
#define IRAM_ATTR
/* The variables that a restart does not clear, together, so that sim_memory_file can keep them. */
#ifdef _WIN32
#define RTC_NOINIT_ATTR __attribute__((section("kept$m")))
#else
#define RTC_NOINIT_ATTR __attribute__((section("kept")))
#endif
