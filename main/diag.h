#pragma once
/* esp32s3-diag - "рентген платы". Общий заголовок. */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ---- WiFi ---- */
void wifi_mgr_init(void);
bool wifi_mgr_is_connected(void);
bool wifi_mgr_is_ap_mode(void);

/* ---- Web server ---- */
void web_server_init(void);

/* ---- USB explorer ---- */
typedef enum {
    USB_CLASS_UNKNOWN = 0,
    USB_CLASS_FTDI, USB_CLASS_CH34X, USB_CLASS_CP210X, USB_CLASS_PL2303,
    USB_CLASS_CDC_ACM, USB_CLASS_MSC, USB_CLASS_HID, USB_CLASS_VENDOR,
} usb_class_id_t;

#define USB_MAX_DEVICES  4
#define USB_MAX_STRINGS  32

typedef struct {
    uint8_t  address;
    uint16_t vid, pid, bcd_device;
    uint8_t  dev_class, dev_subclass, dev_protocol;
    uint8_t  num_configs, max_pkt_size_0;
    usb_class_id_t detected;
    char     manufacturer[USB_MAX_STRINGS];
    char     product[USB_MAX_STRINGS];
    char     serial[USB_MAX_STRINGS];
    uint8_t  config_raw[256];
    uint16_t config_raw_len;
    uint8_t  ep_in_addr;  uint16_t ep_in_mps;
    uint8_t  ep_out_addr; uint16_t ep_out_mps;
    bool     opened;
} usb_dev_info_t;

typedef struct {
    bool     host_installed;
    uint32_t enum_events;
    uint32_t last_event_ts_ms;
    uint8_t  bus_dev_count;
    usb_dev_info_t devs[USB_MAX_DEVICES];
    uint32_t vbus_off_seen;
    /* Последнее устройство, дошедшее до enumeration (даже если потом
       отвалилось и не попало в devs[] через open). Отличает «шина пуста»
       от «что-то мелькнуло, но не тот чип / отвал питания». */
    uint16_t last_enum_vid, last_enum_pid;
    uint8_t  last_enum_class;      /* bDeviceClass из дескриптора */
    uint32_t dev_gone_events;      /* счётчик detach (DEV_GONE) */
    uint32_t uptime_ms;
} usb_explorer_snapshot_t;

void usb_explorer_init(void);
void usb_explorer_snapshot(usb_explorer_snapshot_t *out);
int  usb_explorer_control_transfer(uint8_t addr, uint8_t bmRequestType,
                                   uint8_t bRequest, uint16_t wValue,
                                   uint16_t wIndex, uint16_t wLength,
                                   uint8_t *out, size_t outsz,
                                   uint32_t timeout_ms);
int  usb_explorer_bulk_out(uint8_t addr, uint8_t ep, const uint8_t *data,
                           size_t len, uint32_t timeout_ms);
int  usb_explorer_bulk_in(uint8_t addr, uint8_t ep, uint8_t *out,
                          size_t outsz, uint32_t timeout_ms);

/* ---- Spectrometer probe ---- */
typedef enum {
    PROBE_IDLE=0, PROBE_SCAN, PROBE_CONFIG, PROBE_BAUD_SWEEP,
    PROBE_TALK, PROBE_FOUND, PROBE_NOT_FOUND,
} probe_state_t;

typedef struct {
    probe_state_t state;
    uint16_t      target_vid, target_pid;
    usb_class_id_t target_class;
    uint32_t      baud_tried;
    uint32_t      updated_ms;
    char          hint[128];
} probe_status_t;

void spectrometer_probe_init(void);
void spectrometer_probe_start(void);
void spectrometer_probe_stop(void);
void spectrometer_probe_status(probe_status_t *out);

/* ---- System forensic ---- */
typedef struct {
    char     chip_model[16];
    uint8_t  chip_revision;
    uint8_t  cores;
    uint32_t cpu_freq_mhz;
    char     idf_version[32];
    uint32_t reset_reason;
    char     reset_reason_str[24];
    uint32_t free_heap, min_free_heap, largest_free_block;
    uint32_t free_dma;
    bool     psram_ok;
    uint32_t psram_size, psram_free;
    uint32_t flash_size;
    char     flash_jedec[16];
    uint32_t uptime_ms;
    uint32_t task_count;
} sys_forensic_t;

void system_forensic_snapshot(sys_forensic_t *out);
int  system_forensic_tasks_dump(char *out, size_t outsz);

/* ---- Ring log ---- */
#define RING_LOG_CAPACITY 8192
void ring_log_init(void);
int  ring_log_read(uint32_t since_seq, char *out, size_t outsz, uint32_t *next_seq);