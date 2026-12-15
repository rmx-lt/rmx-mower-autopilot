#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "motor_bus.h"
#include "motor_bus_close.h"
#include "motor_bus_out.h"
#include "storage_settings.h"

#define SDA 1
#define SCL 2
#define HUB 0x70
#define TIMEOUT_MS 10
#define DEVICES 4

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_hub;
static struct {
    uint8_t address;
    i2c_master_dev_handle_t handle;
} s_device[DEVICES];

static esp_err_t add(uint8_t address, i2c_master_dev_handle_t *out)
{
    const i2c_device_config_t config = {
        .device_address = address,
        .scl_speed_hz = (uint32_t)storage_settings_get(SETTING_BUS_KHZ) * 1000,
    };
    return i2c_master_bus_add_device(s_bus, &config, out);
}

static esp_err_t select_device(unsigned hub_channel, uint8_t address, i2c_master_dev_handle_t *out)
{
    if (!s_bus) return ESP_ERR_INVALID_STATE;
    int i = 0;
    while (i < DEVICES && s_device[i].handle && s_device[i].address != address) i++;
    if (i == DEVICES) return ESP_ERR_NO_MEM;
    if (!s_device[i].handle) {
        esp_err_t err = add(address, &s_device[i].handle);
        if (err != ESP_OK) return err;
        s_device[i].address = address;
    }
    *out = s_device[i].handle;
    const uint8_t mask = 1 << hub_channel;
    return i2c_master_transmit(s_hub, &mask, 1, TIMEOUT_MS);
}

static void clock_level(int level)
{
    gpio_set_level(SCL, level);
    esp_rom_delay_us(5);
}

/* Frees a device that holds SDA low, seen on the mower after a power cycle. i2c_master_bus_reset cannot do it here: before
 * the first transfer the driver has no clock timing set (ESP-IDF v6.1). */
static esp_err_t free_bus(void)
{
    gpio_set_level(SDA, 1);
    gpio_set_level(SCL, 1);
    const gpio_config_t pins = {
        .pin_bit_mask = 1ULL << SDA | 1ULL << SCL, .mode = GPIO_MODE_INPUT_OUTPUT_OD, .pull_up_en = GPIO_PULLUP_ENABLE};
    esp_err_t err = gpio_config(&pins);
    if (err != ESP_OK) return err;
    for (int i = 0; i < 9; i++) {
        clock_level(0);
        clock_level(1);
    }
    clock_level(0);
    gpio_set_level(SDA, 0);
    clock_level(0);
    clock_level(1);
    gpio_set_level(SDA, 1); /* stop condition */
    esp_rom_delay_us(5);
    return ESP_OK;
}

esp_err_t motor_bus_open(void)
{
    if (s_bus) return ESP_OK;
    esp_err_t err = storage_settings_init();
    if (err != ESP_OK) return err;
    esp_log_level_set("i2c.master", ESP_LOG_NONE); /* its error text would block the caller's control loop */
    const i2c_master_bus_config_t config = {
        .i2c_port = -1,
        .sda_io_num = SDA,
        .scl_io_num = SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    err = free_bus();
    if (err == ESP_OK) err = i2c_new_master_bus(&config, &s_bus);
    if (err != ESP_OK) {
        s_bus = NULL;
        return err;
    }
    err = add(HUB, &s_hub);
    if (err == ESP_OK) err = i2c_master_transmit(s_hub, &(uint8_t){0}, 1, TIMEOUT_MS);
    if (err != ESP_OK) motor_bus_close();
    return err;
}

void motor_bus_close(void)
{
    if (!s_bus) return;
    for (int i = 0; i < DEVICES; i++) {
        if (s_device[i].handle) i2c_master_bus_rm_device(s_device[i].handle);
        s_device[i].handle = NULL;
    }
    if (s_hub) i2c_master_bus_rm_device(s_hub);
    s_hub = NULL;
    i2c_del_master_bus(s_bus);
    s_bus = NULL;
}

esp_err_t motor_bus_read(unsigned hub_channel, uint8_t address, uint8_t reg, uint8_t *out, size_t size)
{
    i2c_master_dev_handle_t device;
    esp_err_t err = select_device(hub_channel, address, &device);
    return err == ESP_OK ? i2c_master_transmit_receive(device, &reg, 1, out, size, TIMEOUT_MS) : err;
}

esp_err_t motor_bus_out_write(unsigned hub_channel, uint8_t address, const uint8_t *data, size_t size)
{
    i2c_master_dev_handle_t device;
    esp_err_t err = select_device(hub_channel, address, &device);
    return err == ESP_OK ? i2c_master_transmit(device, data, size, TIMEOUT_MS) : err;
}
