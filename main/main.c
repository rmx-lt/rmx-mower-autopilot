#include "control_start.h"
#include "corrections_start.h"
#include "crash_report_start.h"
#include "direct_link.h"
#include "drive_test.h"
#include "enrollment_start.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "firmware_key.h"
#include "gnss_start.h"
#include "gateway_link_start.h"
#include "internet_start.h"
#include "logbook_start.h"
#include "motion_start.h"
#include "server_link_start.h"
#include "tasks_config.h"
#include "update_start.h"

void app_main(void)
{
    ESP_LOGI("start", "free before app_main: %u bytes of the first memory, %u of the low-power memory",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_RETENTION), (unsigned)heap_caps_get_free_size(MALLOC_CAP_RTCRAM));
    ESP_ERROR_CHECK(logbook_start_init());
    ESP_ERROR_CHECK(crash_report_start_init());
    ESP_ERROR_CHECK(motion_start_init(TASK_MOTION_PRIORITY, TASK_MOTION_STACK));
    ESP_ERROR_CHECK(gnss_start_init(TASK_GNSS_PRIORITY, TASK_GNSS_STACK));
    ESP_ERROR_CHECK(gateway_link_start_init(TASK_GATEWAY_PRIORITY, TASK_GATEWAY_STACK));
    ESP_ERROR_CHECK(internet_start_init(TASK_INTERNET_PRIORITY, TASK_INTERNET_STACK, TASK_MODEM_PRIORITY, TASK_MODEM_STACK));
    ESP_ERROR_CHECK(corrections_start_init(TASK_CORRECTIONS_PRIORITY, TASK_CORRECTIONS_STACK));
    ESP_ERROR_CHECK(update_start_init(FIRMWARE_KEY_SHA256, TASK_UPDATE_PRIORITY, TASK_UPDATE_STACK));
    ESP_ERROR_CHECK(control_start_init(TASK_CONTROL_PRIORITY, TASK_CONTROL_STACK, TASK_MONITOR_PRIORITY, TASK_MONITOR_STACK));
    ESP_ERROR_CHECK(enrollment_start_init(TASK_ENROLLMENT_PRIORITY, TASK_ENROLLMENT_STACK));
    ESP_ERROR_CHECK(server_link_start_init(TASK_SERVER_PRIORITY, TASK_SERVER_STACK, TASK_MQTT_PRIORITY, TASK_MQTT_STACK));
    ESP_ERROR_CHECK(drive_test_init(TASK_TEST_PRIORITY, TASK_TEST_STACK));
    direct_link_init(TASK_LINK_PRIORITY, TASK_LINK_STACK); /* driving and the tests work without Wi-Fi */
}
