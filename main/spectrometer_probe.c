#include "diag.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>

static const char *TAG = "probe";

static probe_status_t s_st;
static SemaphoreHandle_t s_lock;
static TaskHandle_t s_task;

/* FTDI vendor requests */
#define FTDI_REQ_RESET        0x00
#define FTDI_REQ_SET_BAUDRATE 0x03
#define FTDI_REQ_SET_DATA     0x04
#define FTDI_REQ_SET_FLOW     0x02
#define FTDI_BM_OUT           0x40

/* FTDI divisor magic (FT232R/FT2232, base clock 3 MHz for high-speed subset).
   Table minimal — for probe sweep only. */
static uint32_t ftdi_baud_magic(uint32_t baud)
{
    switch (baud) {
        case 115200:  return 0x001A;
        case 230400:  return 0x000D;
        case 460800:  return 0x4006;
        case 500000:  return 0x0006;
        case 600000:  return 0x0005;
        case 921600:  return 0x8003;
        case 1000000: return 0x0003;
        case 3000000: return 0x0000;
        default:      return 0x001A;
    }
}

static void set_state(probe_state_t st, const char *hint)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_st.state = st;
    strncpy(s_st.hint, hint, sizeof(s_st.hint) - 1);
    s_st.hint[sizeof(s_st.hint) - 1] = 0;
    s_st.updated_ms = (uint32_t)(esp_timer_get_time() / 1000);
    xSemaphoreGive(s_lock);
}

static int ftdi_ctl(uint8_t addr, uint8_t req, uint16_t val, uint16_t idx)
{
    return usb_explorer_control_transfer(addr, FTDI_BM_OUT, req, val, idx, 0, NULL, 0, 500);
}

static bool ftdi_init(uint8_t addr, uint32_t baud)
{
    if (ftdi_ctl(addr, FTDI_REQ_RESET, 0, 0) < 0) return false;
    vTaskDelay(pdMS_TO_TICKS(20));
    uint32_t m = ftdi_baud_magic(baud);
    if (ftdi_ctl(addr, FTDI_REQ_SET_BAUDRATE, m & 0xFFFF, (m >> 16) & 0xFFFF) < 0) return false;
    if (ftdi_ctl(addr, FTDI_REQ_SET_DATA, 0x0008, 0) < 0) return false;
    if (ftdi_ctl(addr, FTDI_REQ_SET_FLOW, 0, 0) < 0) return false;
    return true;
}

/* SHPROTO CRC-16 (poly 0xA001 reflected, init 0xFFFF).
   See firmware/atomspectra-waterfall/components/shproto/shproto.c. */
#define SHP_START  0xFE
#define SHP_ESC    0xFD
#define SHP_FINISH 0xA5
#define SHP_CMD_TEXT 0x03
static uint16_t shp_crc_step(uint16_t crc, uint8_t b)
{
    crc ^= b;
    for (int i = 0; i < 8; i++)
        crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
    return crc;
}

static int shp_emit(uint8_t *out, size_t sz, size_t *pos, uint8_t b)
{
    if (b == SHP_START || b == SHP_ESC || b == SHP_FINISH) {
        if (*pos + 2 > sz) return -1;
        out[(*pos)++] = SHP_ESC;
        out[(*pos)++] = (uint8_t)(~b);
    } else {
        if (*pos + 1 > sz) return -1;
        out[(*pos)++] = b;
    }
    return 0;
}
static int shproto_encode_text(const char *text, uint8_t *out, size_t outsz)
{
    size_t pos = 0;
    if (outsz < 4) return -1;
    out[pos++] = 0xFF;
    out[pos++] = SHP_START;
    uint16_t crc = 0xFFFF;
    crc = shp_crc_step(crc, SHP_CMD_TEXT);
    if (shp_emit(out, outsz, &pos, SHP_CMD_TEXT) < 0) return -1;
    for (const char *p = text; *p; p++) {
        crc = shp_crc_step(crc, (uint8_t)*p);
        if (shp_emit(out, outsz, &pos, (uint8_t)*p) < 0) return -1;
    }
    crc = shp_crc_step(crc, 0);
    if (shp_emit(out, outsz, &pos, 0) < 0) return -1;
    if (shp_emit(out, outsz, &pos, (uint8_t)(crc & 0xFF)) < 0) return -1;
    if (shp_emit(out, outsz, &pos, (uint8_t)(crc >> 8)) < 0) return -1;
    if (pos + 1 > outsz) return -1;
    out[pos++] = SHP_FINISH;
    return (int)pos;
}

static bool try_handshake(uint8_t addr, uint8_t ep_in, uint8_t ep_out, uint32_t baud, char *hint, size_t hintsz)
{
    char st[96];
    snprintf(st, sizeof(st), "baud %lu: FTDI init", (unsigned long)baud);
    set_state(PROBE_CONFIG, st);
    if (!ftdi_init(addr, baud)) {
        snprintf(hint, hintsz, "baud %lu: FTDI ctl failed", (unsigned long)baud);
        return false;
    }
    /* drain any pending */
    uint8_t drain[64];
    usb_explorer_bulk_in(addr, ep_in, drain, sizeof(drain), 50);

    uint8_t frame[32];
    int flen = shproto_encode_text("-inf", frame, sizeof(frame));
    if (flen < 0) return false;
    snprintf(st, sizeof(st), "baud %lu: send -inf (%d bytes)", (unsigned long)baud, flen);
    set_state(PROBE_TALK, st);
    int wr = usb_explorer_bulk_out(addr, ep_out, frame, flen, 500);
    if (wr < 0) {
        snprintf(hint, hintsz, "baud %lu: bulk-out err %d", (unsigned long)baud, wr);
        return false;
    }
    uint8_t rx[320] = {0};
    int rd = usb_explorer_bulk_in(addr, ep_in, rx, 256, 800);
    if (rd <= 2) {
        snprintf(hint, hintsz, "baud %lu: no reply (rd=%d)", (unsigned long)baud, rd);
        return false;
    }
    /* FTDI prepends 2-byte modem status on every bulk-in packet; skip. */
    int payload_len = rd - 2;
    if (payload_len <= 0) return false;
    snprintf(hint, hintsz, "baud %lu: reply %d bytes, head=%02x %02x %02x",
             (unsigned long)baud, payload_len,
             rx[2], payload_len > 1 ? rx[3] : 0, payload_len > 2 ? rx[4] : 0);
    return true;
}

static void probe_task(void *arg)
{
    set_state(PROBE_SCAN, "scanning bus");
    usb_explorer_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    for (int i = 0; i < 40; i++) {
        usb_explorer_snapshot(&snap);
        if (snap.bus_dev_count > 0) break;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    if (snap.bus_dev_count == 0) {
        set_state(PROBE_NOT_FOUND, "no USB devices on bus");
        s_task = NULL; vTaskDelete(NULL); return;
    }
    int idx = -1;
    for (int i = 0; i < snap.bus_dev_count && i < USB_MAX_DEVICES; i++) {
        usb_class_id_t c = snap.devs[i].detected;
        if (c == USB_CLASS_FTDI || c == USB_CLASS_CH34X ||
            c == USB_CLASS_CP210X || c == USB_CLASS_PL2303 ||
            c == USB_CLASS_CDC_ACM) { idx = i; break; }
    }
    if (idx < 0) {
        set_state(PROBE_NOT_FOUND, "no serial-class device");
        s_task = NULL; vTaskDelete(NULL); return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_st.target_vid = snap.devs[idx].vid;
    s_st.target_pid = snap.devs[idx].pid;
    s_st.target_class = snap.devs[idx].detected;
    xSemaphoreGive(s_lock);

    uint8_t addr    = snap.devs[idx].address;
    uint8_t ep_in   = snap.devs[idx].ep_in_addr  ? snap.devs[idx].ep_in_addr  : 0x81;
    uint8_t ep_out  = snap.devs[idx].ep_out_addr ? snap.devs[idx].ep_out_addr : 0x02;

    if (snap.devs[idx].detected != USB_CLASS_FTDI) {
        char h[128];
        snprintf(h, sizeof(h), "class %d: FTDI-only handshake in skeleton; ep_in=%02x ep_out=%02x",
                 snap.devs[idx].detected, ep_in, ep_out);
        set_state(PROBE_NOT_FOUND, h);
        s_task = NULL; vTaskDelete(NULL); return;
    }

    const uint32_t bauds[] = { 600000 };
    char hint[128] = {0};
    for (size_t i = 0; i < sizeof(bauds)/sizeof(bauds[0]); i++) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.baud_tried = bauds[i];
        xSemaphoreGive(s_lock);
        set_state(PROBE_BAUD_SWEEP, "trying baud");
        if (try_handshake(addr, ep_in, ep_out, bauds[i], hint, sizeof(hint))) {
            set_state(PROBE_FOUND, hint);
            s_task = NULL; vTaskDelete(NULL); return;
        }
        ESP_LOGW(TAG, "handshake %lu failed: %s", (unsigned long)bauds[i], hint);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    set_state(PROBE_NOT_FOUND, hint[0] ? hint : "handshake exhausted");
    s_task = NULL;
    vTaskDelete(NULL);
}

void spectrometer_probe_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    memset(&s_st, 0, sizeof(s_st));
    s_st.state = PROBE_IDLE;
    strcpy(s_st.hint, "idle");
}

void spectrometer_probe_start(void)
{
    if (s_task) return;
    xTaskCreate(probe_task, "probe", 6144, NULL, 5, &s_task);
}

void spectrometer_probe_stop(void)
{
    if (s_task) { vTaskDelete(s_task); s_task = NULL; }
    set_state(PROBE_IDLE, "stopped");
}

void spectrometer_probe_status(probe_status_t *out)
{
    if (!out || !s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(out, &s_st, sizeof(*out));
    xSemaphoreGive(s_lock);
}
