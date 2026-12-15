#pragma once

/* ESP-IDF's own tasks: esp_timer 22, main 1. The motion task is the most important one of the application. */
#define TASK_MOTION_PRIORITY 18
#define TASK_MOTION_STACK 4096
#define TASK_TEST_PRIORITY 5
#define TASK_TEST_STACK 6144
