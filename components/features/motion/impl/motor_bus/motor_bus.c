#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "motor_bus.h"
#include "motor_bus_close.h"
#include "motor_bus_out.h"
#include "motor_bus_repair.h"
#include "storage_settings.h"

#define SDA 1
#define SCL 2
#define TIMEOUT_MS 10
#define FIRST_VALUE_BITS 27 /* the address, the register number and one value, each with its acknowledge bit */

static const struct {
    uint8_t address, channel; /* of the hub */
} s_place[MOTOR_BUS_CHIPS] = {
    [MOTOR_BUS_HUB] = {0x70}, [MOTOR_BUS_PWM] = {0x40, 1}, [MOTOR_BUS_LEFT] = {0x36, 6}, [MOTOR_BUS_RIGHT] = {0x36, 7}, [MOTOR_BUS_BLADE] = {0x36, 5}};

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_device[MOTOR_BUS_CHIPS];
static bool s_broken; /* the next message of the driver of ESP-IDF can begin with clock pulses, so there is none */
static uint8_t s_channels, s_channels_before; /* the last selection, and the last one that the hub confirmed */
static int64_t s_silent_until;
static motor_bus_repair_t s_repair;

/* data NULL: only read. out NULL: only write */
static esp_err_t message(motor_bus_chip_t chip, bool writing, const uint8_t *data, size_t size, uint8_t *out, size_t out_size)
{
    if (!s_bus || s_broken) return ESP_ERR_INVALID_STATE;
    const int64_t start = esp_timer_get_time();
    if (start < s_silent_until) {
        s_repair.us = 0;
        s_repair.err = ESP_ERR_NOT_ALLOWED;
    } else {
        s_repair.messages[chip]++;
        /* With a low wire, the driver would begin with clock pulses. */
        const esp_err_t err = motor_bus_repair_ioctl_held() ? ESP_ERR_INVALID_STATE
                              : !out  ? i2c_master_transmit(s_device[chip], data, size, TIMEOUT_MS)
                              : !data ? i2c_master_receive(s_device[chip], out, out_size, TIMEOUT_MS)
                                      : i2c_master_transmit_receive(s_device[chip], data, size, out, out_size, TIMEOUT_MS);
        if (err == ESP_OK) return ESP_OK;
        s_repair.us = esp_timer_get_time() - start;
        s_repair.err = err;
        s_repair.failed[chip]++;
    }
    s_repair.sda = gpio_get_level(SDA);
    s_repair.scl = gpio_get_level(SCL);
    s_repair.chip = chip;
    s_repair.writing = writing;
    /* After its time limit, the driver can already have sent clock pulses. */
    const bool value_taken = chip == MOTOR_BUS_PWM && writing && s_repair.us * storage_settings_get(SETTING_BUS_KHZ) >= FIRST_VALUE_BITS * 1000;
    s_repair.certain = s_repair.us < TIMEOUT_MS * 1000 && !value_taken;
    s_broken = true;
    return s_repair.err;
}

static esp_err_t set_channels(uint8_t channels)
{
    s_channels = channels;
    const esp_err_t err = message(MOTOR_BUS_HUB, true, &channels, 1, NULL, 0);
    if (err == ESP_OK) s_channels_before = channels;
    return err;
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

static void close_driver(void)
{
    if (!s_bus) return;
    for (int i = 0; i < MOTOR_BUS_CHIPS; i++) {
        if (s_device[i]) i2c_master_bus_rm_device(s_device[i]);
        s_device[i] = NULL;
    }
    i2c_del_master_bus(s_bus);
    s_bus = NULL;
}

static esp_err_t open_driver(void)
{
    const i2c_master_bus_config_t config = {
        .i2c_port = -1,
        .sda_io_num = SDA,
        .scl_io_num = SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&config, &s_bus);
    if (err != ESP_OK) {
        s_bus = NULL;
        return err;
    }
    for (int i = 0; err == ESP_OK && i < MOTOR_BUS_CHIPS; i++) {
        const i2c_device_config_t device = {
            .device_address = s_place[i].address,
            .scl_speed_hz = (uint32_t)storage_settings_get(SETTING_BUS_KHZ) * 1000,
        };
        err = i2c_master_bus_add_device(s_bus, &device, &s_device[i]);
        if (err != ESP_OK) s_device[i] = NULL;
    }
    if (err != ESP_OK) close_driver();
    s_broken = false;
    return err;
}

esp_err_t motor_bus_open(void)
{
    if (s_bus) return ESP_OK;
    esp_err_t err = storage_settings_init();
    if (err != ESP_OK) return err;
    esp_log_level_set("i2c.master", ESP_LOG_NONE); /* its error text would block the caller's control loop */
    err = free_bus();
    if (err == ESP_OK) err = open_driver();
    if (err == ESP_OK) err = set_channels(0);
    if (err != ESP_OK) close_driver();
    return err;
}

void motor_bus_close(void) { close_driver(); }

esp_err_t motor_bus_read(motor_bus_chip_t chip, uint8_t reg, uint8_t *out, size_t size)
{
    const esp_err_t err = set_channels(1 << s_place[chip].channel);
    return err == ESP_OK ? message(chip, false, &reg, 1, out, size) : err;
}

esp_err_t motor_bus_out_write(motor_bus_chip_t chip, const uint8_t *data, size_t size)
{
    const esp_err_t err = set_channels(1 << s_place[chip].channel);
    return err == ESP_OK ? message(chip, true, data, size, NULL, 0) : err;
}

void motor_bus_repair_read(motor_bus_repair_t *out) { *out = s_repair; }

bool motor_bus_repair_ioctl_held(void) { return !gpio_get_level(SDA) || !gpio_get_level(SCL); }

/* A new driver, because the old one sends clock pulses after a time limit, before its next message (i2c_master.c of ESP-IDF v6.1). */
esp_err_t motor_bus_repair_ioctl_renew(bool clock_pulses)
{
    close_driver();
    if (clock_pulses) {
        const esp_err_t err = free_bus();
        if (err != ESP_OK) return err;
        if (motor_bus_repair_ioctl_held()) return ESP_ERR_INVALID_STATE;
    }
    return open_driver();
}

esp_err_t motor_bus_repair_ioctl_hub(uint8_t *channels, motor_bus_repair_state_t *state)
{
    const esp_err_t err = message(MOTOR_BUS_HUB, false, NULL, 0, channels, 1);
    if (err != ESP_OK) return err;
    const uint8_t pwm = 1 << s_place[MOTOR_BUS_PWM].channel;
    *state = *channels == s_channels || *channels == s_channels_before ? MOTOR_BUS_REPAIR_KEPT : *channels ? MOTOR_BUS_REPAIR_UNCLEAR : MOTOR_BUS_REPAIR_RESTARTED;
    if (*channels || (s_channels != pwm && s_channels_before != pwm)) return ESP_OK;
    /* A PWM board that restarted also answers to the address of the hub, and hides its value. If the board can be reached, the hub kept
     * its channel. */
    const esp_err_t found = i2c_master_probe(s_bus, s_place[MOTOR_BUS_PWM].address, TIMEOUT_MS);
    *state = found == ESP_OK ? MOTOR_BUS_REPAIR_KEPT : MOTOR_BUS_REPAIR_RESTARTED;
    if (found == ESP_OK || found == ESP_ERR_NOT_FOUND) return ESP_OK;
    s_repair.certain = false; /* it ran into its time limit */
    s_broken = true;
    return found;
}

void motor_bus_repair_ioctl_silence(float seconds) { s_silent_until = esp_timer_get_time() + (int64_t)(seconds * 1e6f); }
