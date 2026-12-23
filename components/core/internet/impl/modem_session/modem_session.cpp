#include "modem_session.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include "cxx_include/esp_modem_api.hpp"
#include "cxx_include/esp_modem_dte.hpp"
#include "cxx_include/esp_modem_terminal.hpp"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_modem_config.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "esp_netif_ppp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gateway_link_data.h"
#include "lwip/ip4.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"

/* An answer to AT and a whole CMUX frame must fit. */
#define DTE_BUFFER 1024
#define READ_SIZE 512
/* A pause of the gateway board takes 180 ms. The IP stack writes, so a longer wait would also stop the Wi-Fi. */
#define WRITE_WAIT_MS 250

static const char *TAG = "modem";
static const EventBits_t UP = BIT0, DOWN = BIT1;
static EventGroupHandle_t s_events;
static unsigned s_priority;
static uint32_t s_stack_size;

namespace {

class BridgeTerminal : public esp_modem::Terminal {
public:
    BridgeTerminal()
    {
        gateway_link_data_start();
        if (!ended_ || xTaskCreate(run, "modem", s_stack_size, this, s_priority, nullptr) != pdPASS) {
            gateway_link_data_stop();
            if (ended_) vSemaphoreDelete(ended_);
            throw std::bad_alloc();
        }
    }

    ~BridgeTerminal() override
    {
        BridgeTerminal::stop();
        vSemaphoreDelete(ended_);
    }

    void start() override {}

    void stop() override
    {
        if (!runs_.exchange(false)) return;
        xSemaphoreTake(ended_, portMAX_DELAY);
        gateway_link_data_stop();
    }

    int write(uint8_t *data, size_t len) override
    {
        const size_t sent = gateway_link_data_write(data, len, stuck_ ? 0 : WRITE_WAIT_MS);
        stuck_ = sent < len;
        return sent;
    }

    int read(uint8_t *data, size_t len) override
    {
        const size_t size = std::min(len, size_ - at_);
        memcpy(data, bytes_ + at_, size);
        at_ += size;
        return size;
    }

private:
    static void run(void *arg)
    {
        auto *self = static_cast<BridgeTerminal *>(arg);
        while (self->runs_) self->pass_on();
        xSemaphoreGive(self->ended_);
        vTaskDelete(nullptr);
    }

    void pass_on()
    {
        size_ = gateway_link_data_read(bytes_, sizeof bytes_, 100);
        at_ = 0;
        while (at_ < size_) {
            const size_t before = at_;
            {
                esp_modem::Scoped<esp_modem::Lock> lock(cb_lock);
                if (on_read) on_read(nullptr, size_ - at_);
            }
            if (at_ == before) return; /* nobody wants them, as the start messages of the modem */
        }
    }

    SemaphoreHandle_t ended_ = xSemaphoreCreateBinary();
    std::atomic_bool runs_{true}, stuck_{false};
    uint8_t bytes_[READ_SIZE];
    size_t size_ = 0, at_ = 0;
};

esp_netif_t *s_netif;
std::unique_ptr<esp_modem::DCE> s_dce;
bool s_channels, s_dialed;
std::atomic<netif *> s_counted; /* the network of the modem */
netif_output_fn s_output;
std::atomic<uint32_t> s_sent, s_received;

err_t send_counted(netif *to, pbuf *packet, const ip4_addr_t *address)
{
    s_sent += packet->tot_len;
    return s_output(to, packet, address);
}

} // namespace

/* PPP gives its packets directly to this function of lwIP, so only the linker can put a count between them. */
extern "C" err_t __real_ip4_input(pbuf *packet, netif *from);
extern "C" err_t __wrap_ip4_input(pbuf *packet, netif *from)
{
    if (from == s_counted) s_received += packet->tot_len;
    return __real_ip4_input(packet, from);
}

void modem_session_count(uint32_t *sent, uint32_t *received)
{
    *sent = s_sent;
    *received = s_received;
}

static void note(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == IP_EVENT_PPP_GOT_IP) xEventGroupSetBits(s_events, UP);
    if (id == IP_EVENT_PPP_LOST_IP) {
        xEventGroupClearBits(s_events, UP);
        xEventGroupSetBits(s_events, DOWN);
    }
}

esp_err_t modem_session_init(unsigned priority, uint32_t stack_size)
{
    if (s_events) return ESP_OK;
    s_priority = priority;
    s_stack_size = stack_size;
    esp_err_t err = gateway_link_data_init();
    if (err == ESP_OK) err = esp_netif_init();
    if (err == ESP_OK) err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err; /* the Wi-Fi also creates the loop */
    s_events = xEventGroupCreate();
    if (!s_events) return ESP_ERR_NO_MEM;
    return esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, note, nullptr);
}

bool modem_session_open(void)
{
    xEventGroupClearBits(s_events, UP | DOWN);
    const esp_netif_config_t network = ESP_NETIF_DEFAULT_PPP();
    s_netif = esp_netif_new(&network);
    if (!s_netif) return false;
    auto *const counted = static_cast<netif *>(esp_netif_get_netif_impl(s_netif));
    s_output = counted->output;
    counted->output = send_counted;
    s_counted = counted;
    try {
        esp_modem_dte_config_t dte = {};
        dte.dte_buffer_size = DTE_BUFFER;
        const esp_modem_dce_config_t dce = ESP_MODEM_DCE_DEFAULT_CONFIG("internet");
        s_dce = esp_modem::create_SIM7600_dce(&dce, std::make_shared<esp_modem::DTE>(&dte, std::make_unique<BridgeTerminal>()), s_netif);
    } catch (const std::exception &) {
        ESP_LOGW(TAG, "not enough memory");
    }
    return s_dce != nullptr;
}

bool modem_session_answers(void) { return s_dce->sync() == esp_modem::command_result::OK; }

bool modem_session_has_network(void)
{
    int attached = 0;
    return s_dce->get_network_attachment_state(attached) == esp_modem::command_result::OK && attached == 1;
}

/* The manual modes keep CMUX open: a modem that left CMUX gives no connection in a second one. */
static bool change(esp_modem::modem_mode mode)
{
    try {
        return s_dce->set_mode(mode);
    } catch (const std::exception &) {
        return false;
    }
}

bool modem_session_connect(uint32_t timeout_ms)
{
    if (!s_channels) s_channels = change(esp_modem::modem_mode::CMUX_MANUAL_MODE);
    if (!s_channels) return false;
    if (s_dialed && !change(esp_modem::modem_mode::CMUX_MANUAL_COMMAND)) ESP_LOGW(TAG, "the old connection does not end");
    xEventGroupClearBits(s_events, UP | DOWN);
    s_dialed = change(esp_modem::modem_mode::CMUX_MANUAL_DATA);
    if (!s_dialed) return false;
    return xEventGroupWaitBits(s_events, UP | DOWN, pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms)) & UP;
}

bool modem_session_is_connected(void) { return xEventGroupGetBits(s_events) & UP; }

int modem_session_signal(void)
{
    int level = 0, errors = 0;
    const bool known = s_dce->get_signal_quality(level, errors) == esp_modem::command_result::OK && level >= 0 && level <= 31;
    return known ? -113 + 2 * level : 0; /* of AT+CSQ. Its other values mean not known */
}

static bool answers(int fd, const addrinfo *to, uint32_t timeout_ms)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    if (connect(fd, to->ai_addr, to->ai_addrlen) == 0) return true;
    if (errno != EINPROGRESS) return false;
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(fd, &writable);
    timeval wait = {.tv_sec = static_cast<time_t>(timeout_ms / 1000), .tv_usec = static_cast<suseconds_t>(timeout_ms % 1000 * 1000)};
    int error = 0;
    socklen_t size = sizeof error;
    return select(fd + 1, nullptr, &writable, nullptr, &wait) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && !error;
}

bool modem_session_reaches(const char *host, uint16_t port, uint32_t timeout_ms)
{
    char service[6];
    snprintf(service, sizeof service, "%u", port);
    addrinfo hints = {}, *found = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, service, &hints, &found) != 0 || !found) {
        ESP_LOGW(TAG, "no address for %s", host);
        return false;
    }
    const int fd = socket(found->ai_family, found->ai_socktype, 0);
    const bool reached = fd >= 0 && answers(fd, found, timeout_ms);
    if (fd >= 0) close(fd);
    freeaddrinfo(found);
    if (!reached) ESP_LOGW(TAG, "%s does not answer", host);
    return reached;
}

bool modem_session_close(void)
{
    bool in_command_mode = true;
    if (s_dce) {
        if (s_dialed) change(esp_modem::modem_mode::CMUX_MANUAL_COMMAND);
        if (s_channels) change(esp_modem::modem_mode::CMUX_MANUAL_EXIT);
        in_command_mode = modem_session_answers();
        s_dce.reset();
    }
    s_counted = nullptr;
    if (s_netif) esp_netif_destroy(s_netif);
    s_netif = nullptr;
    s_channels = s_dialed = false;
    xEventGroupClearBits(s_events, UP);
    return in_command_mode;
}
