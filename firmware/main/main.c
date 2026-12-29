/*
 * SPDX-FileCopyrightText: 2026 raouldittrich
 * SPDX-License-Identifier: MIT
 *
 * WiFi-LAN Bridge
 * Board: WT32-ETH01 (ESP32 + LAN8720), ESP-IDF 5.5
 *
 * How it works: the ESP32 joins the WiFi network using the MAC address of the
 * device on its LAN port and forwards all Ethernet frames unchanged (layer 2).
 * Router and servers only see the attached device; the ESP32 itself has no IP
 * address. Therefore: exactly ONE device on the LAN port, no switch.
 */
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_private/wifi.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

/* ---- WT32-ETH01 pins ---- */
#define PIN_OSC_EN      16      /* enables the 50 MHz clock */
#define PIN_MDC         23
#define PIN_MDIO        18
#define PIN_RMII_CLK    0
#define PHY_ADDR        1

/* Country used until the access point announces its own */
#define WIFI_COUNTRY    "DE"

/* ---- Timing in seconds ---- */
#define RETRY_S                 5    /* interval between WiFi connection attempts */
#define OFFLINE_RESTART_S       600  /* this long without WiFi -> reboot */
#define LINK_BOUNCE_AFTER_S     30   /* after longer outages, re-establish the LAN link */
#define STALL_S                 120  /* device sends but gets no reply -> reconnect */
#define STALL_MIN_TX            20   /* at least this many unanswered packets */
#define STALL_PAUSE_S           300  /* minimum time between two such reconnects */

static const char *TAG = "bridge";

static esp_eth_handle_t s_eth;
static esp_eth_phy_t *s_phy;
static char s_ssid[33];
static char s_pass[65];
static uint8_t s_client_mac[6];
static bool s_have_mac;

static atomic_bool s_wifi_up, s_eth_up, s_reconnect, s_learn = true;
static atomic_bool s_new_mac_ready;
static uint8_t s_new_mac[6];
static atomic_uint s_tx, s_rx, s_drop, s_connects;
/* Unicast packets since the last reply, and time of the last reply */
static atomic_uint s_tx_unanswered;
static atomic_uint s_last_rx_s;

/* Seconds since boot, starting at 1: the value 0 always means "not set" */
static uint32_t now_s(void) { return (uint32_t)(esp_timer_get_time() / 1000000) + 1; }

/* Elapsed time; never negative, so an underflow cannot trigger a timeout at once */
static uint32_t since(uint32_t now, uint32_t start)
{
    return (int32_t)(now - start) > 0 ? now - start : 0;
}

/* ------------------------------------------------ Settings (NVS) ---- */

static void cfg_load(void)
{
    nvs_handle_t h;
    if (nvs_open("bridge", NVS_READONLY, &h) != ESP_OK) {
        return;                                     /* nothing stored yet */
    }
    size_t n = sizeof(s_ssid);
    if (nvs_get_str(h, "ssid", s_ssid, &n) != ESP_OK) s_ssid[0] = 0;
    n = sizeof(s_pass);
    if (nvs_get_str(h, "pass", s_pass, &n) != ESP_OK) s_pass[0] = 0;
    n = sizeof(s_client_mac);
    s_have_mac = nvs_get_blob(h, "mac", s_client_mac, &n) == ESP_OK && n == 6;
    nvs_close(h);
}

static esp_err_t cfg_set(const char *key, const char *str, const uint8_t *mac)
{
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open("bridge", NVS_READWRITE, &h), TAG, "open NVS");
    esp_err_t err = str ? nvs_set_str(h, key, str)
                  : mac ? nvs_set_blob(h, key, mac, 6)
                        : nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void restart_clean(void)
{
    /* Turn off the clock on GPIO0, otherwise the ESP32 may get stuck in download mode */
    gpio_set_level(PIN_OSC_EN, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}

/* ------------------------------------------------------- Forwarding ---- */

/* LAN device -> WiFi. We own the buffer and must free it. */
static esp_err_t on_eth_frame(esp_eth_handle_t eth, uint8_t *buf, uint32_t len, void *priv)
{
    if (len >= 14) {
        const uint8_t *src = buf + 6;
        /* After every link-up, learn the MAC address from the first frame */
        if (!(src[0] & 1) && atomic_exchange(&s_learn, false)) {
            if (!s_have_mac || memcmp(src, s_client_mac, 6) != 0) {
                memcpy(s_new_mac, src, 6);
                atomic_store(&s_new_mac_ready, true);
            }
        }
        if (atomic_load(&s_wifi_up) && memcmp(src, s_client_mac, 6) == 0) {
            if (esp_wifi_internal_tx(WIFI_IF_STA, buf, len) == ESP_OK) {
                atomic_fetch_add(&s_tx, 1);
                if (!(buf[0] & 1)) atomic_fetch_add(&s_tx_unanswered, 1);
            } else {
                atomic_fetch_add(&s_drop, 1);
            }
        }
    }
    free(buf);
    return ESP_OK;
}

/* WiFi -> LAN device */
static esp_err_t on_wifi_frame(void *buf, uint16_t len, void *eb)
{
    const uint8_t *f = buf;
    /* Drop our own broadcasts reflected by the access point */
    if (len >= 14 && memcmp(f + 6, s_client_mac, 6) != 0) {
        if (!(f[0] & 1)) {
            atomic_store(&s_tx_unanswered, 0);
            atomic_store(&s_last_rx_s, now_s());
        }
        if (atomic_load(&s_eth_up) && esp_eth_transmit(s_eth, buf, len) == ESP_OK) {
            atomic_fetch_add(&s_rx, 1);
        } else {
            atomic_fetch_add(&s_drop, 1);
        }
    }
    esp_wifi_internal_free_rx_buffer(eb);
    return ESP_OK;
}

/* ------------------------------------------------------------ Ethernet ---- */

static void on_eth_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == ETHERNET_EVENT_CONNECTED) {
        atomic_store(&s_learn, true);
        atomic_store(&s_eth_up, true);
        ESP_LOGI(TAG, "LAN: link up");
    } else if (id == ETHERNET_EVENT_DISCONNECTED) {
        atomic_store(&s_eth_up, false);
        ESP_LOGW(TAG, "LAN: link down");
    }
}

static esp_err_t eth_install(void)
{
    gpio_config_t osc = { .pin_bit_mask = 1ULL << PIN_OSC_EN, .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&osc), TAG, "oscillator pin");
    gpio_set_level(PIN_OSC_EN, 1);
    vTaskDelay(pdMS_TO_TICKS(50));

    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac_cfg.smi_gpio.mdc_num = PIN_MDC;
    emac_cfg.smi_gpio.mdio_num = PIN_MDIO;
    emac_cfg.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac_cfg.clock_config.rmii.clock_gpio = PIN_RMII_CLK;
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac_cfg, &mac_cfg);

    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = PHY_ADDR;
    phy_cfg.reset_gpio_num = -1;
    s_phy = esp_eth_phy_new_lan87xx(&phy_cfg);
    ESP_RETURN_ON_FALSE(mac && s_phy, ESP_FAIL, TAG, "create MAC/PHY");

    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(mac, s_phy);
    ESP_RETURN_ON_ERROR(esp_eth_driver_install(&cfg, &s_eth), TAG, "Ethernet driver");
    ESP_RETURN_ON_ERROR(esp_eth_update_input_path(s_eth, on_eth_frame, NULL), TAG, "RX path");
    bool on = true;
    ESP_RETURN_ON_ERROR(esp_eth_ioctl(s_eth, ETH_CMD_S_PROMISCUOUS, &on), TAG, "promiscuous mode");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID,
                                                   on_eth_event, NULL), TAG, "events");
    return ESP_OK;
}

/* Take the LAN link down (visible to the attached device) or bring it back up */
static void lan_off(void)
{
    esp_eth_stop(s_eth);                    /* error is fine if already stopped */
    atomic_store(&s_eth_up, false);
    s_phy->pwrctl(s_phy, false);
}

static void lan_on(void)
{
    s_phy->pwrctl(s_phy, true);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_eth_start(s_eth));
}

/* ---------------------------------------------------------------- WiFi ---- */

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_STA_CONNECTED) {
        const wifi_event_sta_connected_t *e = data;
        esp_wifi_internal_reg_rxcb(WIFI_IF_STA, on_wifi_frame);
        atomic_store(&s_tx_unanswered, 0);
        atomic_store(&s_last_rx_s, now_s());
        atomic_fetch_add(&s_connects, 1);
        atomic_store(&s_wifi_up, true);
        ESP_LOGI(TAG, "WiFi: connected, channel %d", e->channel);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *e = data;
        esp_wifi_internal_reg_rxcb(WIFI_IF_STA, NULL);
        atomic_store(&s_wifi_up, false);
        atomic_store(&s_reconnect, true);
        ESP_LOGW(TAG, "WiFi: disconnected (reason %d)%s", e->reason,
                 e->reason == WIFI_REASON_NO_AP_FOUND ? " - SSID not found" :
                 e->reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                 e->reason == WIFI_REASON_HANDSHAKE_TIMEOUT ||
                 e->reason == WIFI_REASON_AUTH_FAIL ? " - check password" : "");
    }
}

static void wifi_begin(void)
{
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_country_code(WIFI_COUNTRY, true));
    ESP_ERROR_CHECK(esp_wifi_set_mac(WIFI_IF_STA, s_client_mac));

    wifi_config_t cfg = {
        .sta = {
            .scan_method = WIFI_ALL_CHANNEL_SCAN,
            .sort_method = WIFI_CONNECT_AP_BY_SIGNAL,   /* pick the strongest access point */
            .threshold.authmode = s_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
            .pmf_cfg = { .capable = true, .required = false },
            .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
        },
    };
    /* A 32-character SSID or 64-character key is valid without a null byte */
    memcpy(cfg.sta.ssid, s_ssid, strnlen(s_ssid, sizeof(cfg.sta.ssid)));
    memcpy(cfg.sta.password, s_pass, strnlen(s_pass, sizeof(cfg.sta.password)));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));     /* no power saving */
    ESP_ERROR_CHECK(esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20));
    ESP_ERROR_CHECK(esp_wifi_connect());
}

/* ----------------------------------------------- Serial setup ---- */

static void print_status(void)
{
    printf("\nWiFi-LAN Bridge %s, uptime %" PRIu32 " s, last reset reason %d\n",
           esp_app_get_description()->version, now_s(), esp_reset_reason());
    printf("  SSID:      %s\n", s_ssid[0] ? s_ssid : "(not set)");
    printf("  Password:  %s\n", s_pass[0] ? "set" : "(not set)");
    if (s_have_mac) printf("  Device:    " MACSTR "\n", MAC2STR(s_client_mac));
    else            printf("  Device:    (not detected yet)\n");
    wifi_ap_record_t ap;
    if (atomic_load(&s_wifi_up) && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        printf("  WiFi:      connected, %d dBm, channel %d\n", ap.rssi, ap.primary);
    } else if (!s_ssid[0]) {
        printf("  WiFi:      off, not configured\n");
    } else if (!s_have_mac) {
        printf("  WiFi:      off, waiting for a device on the LAN port\n");
    } else {
        printf("  WiFi:      not connected, retrying\n");
    }
    printf("  LAN:       %s\n", atomic_load(&s_eth_up) ? "link up" : "link down");
    printf("  Packets:   %u sent, %u received, %u dropped, %u WiFi logins\n",
           atomic_load(&s_tx), atomic_load(&s_rx), atomic_load(&s_drop), atomic_load(&s_connects));
    printf("  Memory:    %" PRIu32 " bytes free (minimum %" PRIu32 ")\n",
           esp_get_free_heap_size(), esp_get_minimum_free_heap_size());
}

static void print_help(void)
{
    printf("\nCommands:\n"
           "  ssid <name>       store WiFi name\n"
           "  pass <password>   store WiFi password\n"
           "  status            show current state\n"
           "  forget-device     forget the learned device and reboot\n"
           "  factory-reset     erase all settings and reboot\n"
           "  reboot            apply settings\n");
}

static void report(esp_err_t err)
{
    if (err == ESP_OK) printf("Saved. Enter 'reboot' to apply.\n");
    else               printf("ERROR while saving: %s\n", esp_err_to_name(err));
}

static void handle_line(char *line)
{
    if (strncmp(line, "ssid ", 5) == 0) {
        size_t n = strlen(line + 5);
        if (n < 1 || n > 32) { printf("SSID must be 1 to 32 characters long.\n"); return; }
        strcpy(s_ssid, line + 5);
        report(cfg_set("ssid", s_ssid, NULL));
    } else if (strncmp(line, "pass ", 5) == 0) {
        size_t n = strlen(line + 5);
        if (n < 8 || n > 64) { printf("Password must be 8 to 64 characters long.\n"); return; }
        strcpy(s_pass, line + 5);
        report(cfg_set("pass", s_pass, NULL));
    } else if (strcmp(line, "status") == 0) {
        print_status();
    } else if (strcmp(line, "forget-device") == 0) {
        if (cfg_set("mac", NULL, NULL) == ESP_OK) restart_clean();
        printf("ERROR while erasing\n");
    } else if (strcmp(line, "factory-reset") == 0) {
        nvs_flash_deinit();
        nvs_flash_erase();
        restart_clean();
    } else if (strcmp(line, "reboot") == 0) {
        restart_clean();
    } else if (line[0]) {
        print_help();
    }
}

static void console_task(void *arg)
{
    static char line[96];
    size_t n = 0;
    bool overflow = false;
    print_help();
    printf("> ");
    fflush(stdout);
    for (;;) {
        char c;
        if (uart_read_bytes(UART_NUM_0, &c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\r' || c == '\n') {
            line[n] = 0;
            if (n || overflow) {
                printf("\n");
                if (overflow) printf("Line too long.\n");
                else handle_line(line);
                printf("> ");
            }
            n = 0;
            overflow = false;
        } else if (c == 8 || c == 127) {
            if (n) { n--; printf("\b \b"); }
        } else if ((unsigned char)c >= 32) {
            if (n < sizeof(line) - 1) { line[n++] = c; putchar(c); }
            else overflow = true;
        }
        fflush(stdout);
    }
}

/* ------------------------------------------------------------ Main ---- */

static void adopt_new_mac(void)
{
    ESP_LOGI(TAG, "New device on LAN port: " MACSTR ", rebooting", MAC2STR(s_new_mac));
    if (cfg_set("mac", NULL, s_new_mac) == ESP_OK) restart_clean();
    ESP_LOGE(TAG, "Could not store MAC address");
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    cfg_load();

    /* If the monitoring loop hangs for more than 30 s, the ESP32 reboots */
    const esp_task_wdt_config_t wdt = {
        .timeout_ms = 30000, .idle_core_mask = 0x3, .trigger_panic = true,
    };
    ESP_ERROR_CHECK(esp_task_wdt_init(&wdt));

    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 512, 0, 0, NULL, 0));
    xTaskCreate(console_task, "console", 4096, NULL, 3, NULL);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    if (!s_ssid[0]) {
        ESP_LOGW(TAG, "WiFi not configured. Enter 'ssid' and 'pass', then 'reboot'.");
        for (;;) vTaskDelay(portMAX_DELAY);
    }

    if (eth_install() != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet chip does not respond, rebooting in 10 s");
        vTaskDelay(pdMS_TO_TICKS(10000));
        restart_clean();
    }

    if (!s_have_mac) {
        ESP_LOGI(TAG, "Waiting for the first device on the LAN port ...");
        lan_on();
        while (!atomic_load(&s_new_mac_ready)) vTaskDelay(pdMS_TO_TICKS(100));
        adopt_new_mac();
        vTaskDelay(pdMS_TO_TICKS(5000));
        restart_clean();
    }

    /* WiFi first, then LAN: the device's DHCP request never goes nowhere. */
    s_phy->pwrctl(s_phy, false);
    wifi_begin();
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    bool lan_running = false;
    uint32_t down_since = now_s(), last_try = now_s(), last_stall = 0;
    for (;;) {
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(250));
        uint32_t t = now_s();

        if (atomic_load(&s_new_mac_ready)) {
            adopt_new_mac();
            atomic_store(&s_new_mac_ready, false);
        }

        if (!atomic_load(&s_wifi_up)) {
            if (!down_since) down_since = t;
            if (atomic_load(&s_reconnect) && since(t, last_try) >= RETRY_S) {
                atomic_store(&s_reconnect, false);
                last_try = t;
                if (esp_wifi_connect() != ESP_OK) atomic_store(&s_reconnect, true);
            }
            if (since(t, down_since) >= OFFLINE_RESTART_S) {
                ESP_LOGE(TAG, "No WiFi for too long, rebooting");
                restart_clean();
            }
            continue;
        }

        if (!lan_running) {
            lan_on();
            lan_running = true;
        } else if (down_since && since(t, down_since) >= LINK_BOUNCE_AFTER_S) {
            ESP_LOGI(TAG, "WiFi was down for a while, re-establishing LAN link");
            lan_off();
            vTaskDelay(pdMS_TO_TICKS(3000));
            lan_on();
        }
        down_since = 0;

        /* Connected but silent? Never stay in this state. */
        if (atomic_load(&s_tx_unanswered) >= STALL_MIN_TX &&
            since(t, atomic_load(&s_last_rx_s)) >= STALL_S &&
            (!last_stall || since(t, last_stall) >= STALL_PAUSE_S)) {
            last_stall = t;
            ESP_LOGW(TAG, "No more replies from WiFi, reconnecting");
            atomic_store(&s_tx_unanswered, 0);
            esp_wifi_disconnect();
        }
    }
}
