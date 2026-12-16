#include "direct_link.h"
#include "drive_test.h"
#include "esp_err.h"
#include "motion_start.h"
#include "tasks_config.h"

void app_main(void)
{
    ESP_ERROR_CHECK(motion_start_init(TASK_MOTION_PRIORITY, TASK_MOTION_STACK));
    ESP_ERROR_CHECK(drive_test_init(TASK_TEST_PRIORITY, TASK_TEST_STACK));
    direct_link_init(); /* driving and the tests work without Wi-Fi */
}
