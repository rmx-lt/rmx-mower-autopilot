#pragma once

/* ESP-IDF's own tasks: esp_timer 22, main 1. The motion task is the most important one of the application. */
#define TASK_MOTION_PRIORITY 18
#define TASK_MOTION_STACK 4096
/* A pause of the gateway board must stop the modem bytes within 11 ms, so this is above every task that sends them. */
#define TASK_GATEWAY_PRIORITY 9
#define TASK_GATEWAY_STACK 4096
/* Control stops the motors when the link is gone, so it must not wait for the link. */
#define TASK_CONTROL_PRIORITY 8
#define TASK_CONTROL_STACK 6144
/* The streams of fast values. Below control, so that they do not delay the driving. */
#define TASK_MONITOR_PRIORITY 6
#define TASK_MONITOR_STACK 6144
#define TASK_LINK_PRIORITY 7
/* The encryption and the check of a certificate need most of it. */
#define TASK_LINK_STACK 16384
#define TASK_GNSS_PRIORITY 6
#define TASK_GNSS_STACK 4096
#define TASK_TEST_PRIORITY 5
#define TASK_TEST_STACK 10240
/* The bytes of the modem wait at most 350 ms, also while the link is busy. */
#define TASK_MODEM_PRIORITY 7
#define TASK_MODEM_STACK 4096
/* The check of a new firmware takes seconds. */
#define TASK_UPDATE_PRIORITY 3
#define TASK_UPDATE_STACK 8192
#define TASK_ENROLLMENT_PRIORITY 4
/* The encryption and the check of a certificate need most of it. */
#define TASK_ENROLLMENT_STACK 12288
#define TASK_INTERNET_PRIORITY 4
#define TASK_INTERNET_STACK 6144
/* The driving never waits for the server. */
#define TASK_SERVER_PRIORITY 4
#define TASK_SERVER_STACK 8192
#define TASK_MQTT_PRIORITY 4
/* The encryption needs most of it. */
#define TASK_MQTT_STACK 12288
/* The driving never waits for the corrections. */
#define TASK_CORRECTIONS_PRIORITY 4
#define TASK_CORRECTIONS_STACK 6144
