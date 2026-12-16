#pragma once

/* ESP-IDF's own tasks: esp_timer 22, main 1. The motion task is the most important one of the application. */
#define TASK_MOTION_PRIORITY 18
#define TASK_MOTION_STACK 4096
/* Control stops the motors when the link is gone, so it must not wait for the link. */
#define TASK_CONTROL_PRIORITY 8
#define TASK_CONTROL_STACK 6144
#define TASK_LINK_PRIORITY 7
#define TASK_LINK_STACK 8192
#define TASK_TEST_PRIORITY 5
#define TASK_TEST_STACK 6144
