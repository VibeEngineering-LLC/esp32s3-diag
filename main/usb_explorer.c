#include "diag.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "usb/usb_host.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "usb_expl";

static usb_explorer_snapshot_t s_snap;
static SemaphoreHandle_t s_lock;

static usb_class_id_t classify(uint16_t vid, uint16_t pid, uint8_t dev_class)
{
    if (vid == 0x0403) return USB_CLASS_FTDI;
    if (vid == 0x1A86 && (pid == 0x7523 || pid == 0x5523 || pid == 0x55D3)) return USB_CLASS_CH34X;
    if (vid == 0x10C4 && (pid == 0xEA60 || pid == 0xEA70 || pid == 0xEA71)) return USB_CLASS_CP210X;
    if (vid == 0x067B && pid == 0x2303) return USB_CLASS_PL2303;
    if (dev_class == 0x02) return USB_CLASS_CDC_ACM;
    if (dev_class == 0x08) return USB_CLASS_MSC;
    if (dev_class == 0x03) return USB_CLASS_HID;
    if (dev_class == 0xFF) return USB_CLASS_VENDOR;
    return USB_CLASS_UNKNOWN;
}

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static bool enum_filter_cb(const usb_device_desc_t *dev_desc, uint8_t *bConfigurationValue)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_snap.enum_events++;
    s_snap.last_event_ts_ms = now_ms();
    s_snap.last_enum_vid   = dev_desc->idVendor;
    s_snap.last_enum_pid   = dev_desc->idProduct;
    s_snap.last_enum_class = dev_desc->bDeviceClass;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "enum: VID=%04x PID=%04x class=%02x", dev_desc->idVendor, dev_desc->idProduct, dev_desc->bDeviceClass);
    *bConfigurationValue = 1;
    return true;
}

static void capture_device(usb_device_handle_t dh, uint8_t addr, usb_dev_info_t *out)
{
    memset(out, 0, sizeof(*out));
    out->address = addr;
    const usb_device_desc_t *dd = NULL;
    if (usb_host_get_device_descriptor(dh, &dd) == ESP_OK && dd) {
        out->vid = dd->idVendor;
        out->pid = dd->idProduct;
        out->bcd_device = dd->bcdDevice;
        out->dev_class = dd->bDeviceClass;
        out->dev_subclass = dd->bDeviceSubClass;
        out->dev_protocol = dd->bDeviceProtocol;
        out->num_configs = dd->bNumConfigurations;
        out->max_pkt_size_0 = dd->bMaxPacketSize0;
        out->detected = classify(out->vid, out->pid, out->dev_class);
    }
    const usb_config_desc_t *cd = NULL;
    if (usb_host_get_active_config_descriptor(dh, &cd) == ESP_OK && cd) {
        uint16_t n = cd->wTotalLength;
        if (n > sizeof(out->config_raw)) n = sizeof(out->config_raw);
        memcpy(out->config_raw, cd, n);
        out->config_raw_len = n;
        const uint8_t *p = (const uint8_t *)cd;
        const uint8_t *end = p + n;
        while (p + 2 <= end) {
            uint8_t len = p[0], type = p[1];
            if (len == 0) break;
            if (type == 0x05 && p + 7 <= end) {
                uint8_t ep_addr = p[2];
                uint16_t mps = p[4] | (p[5] << 8);
                if (ep_addr & 0x80) {
                    if (!out->ep_in_addr) { out->ep_in_addr = ep_addr; out->ep_in_mps = mps; }
                } else {
                    if (!out->ep_out_addr) { out->ep_out_addr = ep_addr; out->ep_out_mps = mps; }
                }
            }
            p += len;
        }
    }
    usb_device_info_t di;
    if (usb_host_device_info(dh, &di) == ESP_OK) {
        if (di.str_desc_manufacturer) {
            for (size_t i = 0; i < di.str_desc_manufacturer->bLength/2 - 1 && i < USB_MAX_STRINGS - 1; i++)
                out->manufacturer[i] = di.str_desc_manufacturer->wData[i] & 0x7F;
        }
        if (di.str_desc_product) {
            for (size_t i = 0; i < di.str_desc_product->bLength/2 - 1 && i < USB_MAX_STRINGS - 1; i++)
                out->product[i] = di.str_desc_product->wData[i] & 0x7F;
        }
        if (di.str_desc_serial_num) {
            for (size_t i = 0; i < di.str_desc_serial_num->bLength/2 - 1 && i < USB_MAX_STRINGS - 1; i++)
                out->serial[i] = di.str_desc_serial_num->wData[i] & 0x7F;
        }
    }
    out->opened = true;
}

static usb_host_client_handle_t s_client;
static void client_event_cb(const usb_host_client_event_msg_t *ev, void *arg)
{
    (void)arg;
    if (!ev) return;
    if (ev->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_snap.dev_gone_events++;
        s_snap.last_event_ts_ms = now_ms();
        xSemaphoreGive(s_lock);
        ESP_LOGW(TAG, "DEV_GONE: detach (count=%lu)", (unsigned long)s_snap.dev_gone_events);
    }
}

static void refresh_bus(void)
{
    uint8_t addrs[USB_MAX_DEVICES] = {0};
    int n = 0;
    if (usb_host_device_addr_list_fill(sizeof(addrs), addrs, &n) != ESP_OK) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_snap.bus_dev_count = (uint8_t)n;
    for (int i = 0; i < n && i < USB_MAX_DEVICES; i++) {
        usb_device_handle_t dh = NULL;
        if (usb_host_device_open(s_client, addrs[i], &dh) == ESP_OK) {
            capture_device(dh, addrs[i], &s_snap.devs[i]);
            usb_host_device_close(s_client, dh);
        }
    }
    s_snap.uptime_ms = now_ms();
    xSemaphoreGive(s_lock);
}

static void host_lib_task(void *arg)
{
    while (1) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(pdMS_TO_TICKS(1000), &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {}
        if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) {}
    }
}

static void client_task(void *arg)
{
    while (1) {
        usb_host_client_handle_events(s_client, pdMS_TO_TICKS(1000));
        refresh_bus();
    }
}

void usb_explorer_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    memset(&s_snap, 0, sizeof(s_snap));

    usb_host_config_t host_cfg = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
        .enum_filter_cb = enum_filter_cb,
    };
    if (usb_host_install(&host_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "usb_host_install failed");
        return;
    }
    s_snap.host_installed = true;
    xTaskCreate(host_lib_task, "usb_host_lib", 4096, NULL, 7, NULL);

    usb_host_client_config_t cli_cfg = {
        .is_synchronous = false,
        .max_num_event_msg = 5,
        .async = { .client_event_callback = client_event_cb, .callback_arg = NULL },
    };
    if (usb_host_client_register(&cli_cfg, &s_client) != ESP_OK) {
        ESP_LOGE(TAG, "usb_host_client_register failed");
        return;
    }
    xTaskCreate(client_task, "usb_client", 4096, NULL, 6, NULL);
    ESP_LOGI(TAG, "usb_explorer up");
}

void usb_explorer_snapshot(usb_explorer_snapshot_t *out)
{
    if (!out || !s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(out, &s_snap, sizeof(*out));
    xSemaphoreGive(s_lock);
}

typedef struct { SemaphoreHandle_t done; int status; } ctl_ctx_t;

static void ctl_cb(usb_transfer_t *x)
{
    ctl_ctx_t *c = (ctl_ctx_t *)x->context;
    c->status = x->status;
    xSemaphoreGive(c->done);
}

int usb_explorer_control_transfer(uint8_t addr, uint8_t bmRequestType,
                                  uint8_t bRequest, uint16_t wValue,
                                  uint16_t wIndex, uint16_t wLength,
                                  uint8_t *out, size_t outsz,
                                  uint32_t timeout_ms)
{
    if (!s_client) return -1;
    usb_device_handle_t dh = NULL;
    if (usb_host_device_open(s_client, addr, &dh) != ESP_OK) return -2;
    usb_transfer_t *xfer = NULL;
    size_t data_len = wLength;
    if (usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + data_len, 0, &xfer) != ESP_OK) {
        usb_host_device_close(s_client, dh); return -3;
    }
    usb_setup_packet_t *setup = (usb_setup_packet_t *)xfer->data_buffer;
    setup->bmRequestType = bmRequestType;
    setup->bRequest = bRequest;
    setup->wValue = wValue;
    setup->wIndex = wIndex;
    setup->wLength = wLength;
    ctl_ctx_t ctx = { .done = xSemaphoreCreateBinary(), .status = -99 };
    xfer->num_bytes = sizeof(usb_setup_packet_t) + data_len;
    xfer->device_handle = dh;
    xfer->bEndpointAddress = 0;
    xfer->timeout_ms = timeout_ms ? timeout_ms : 1000;
    xfer->callback = ctl_cb;
    xfer->context = &ctx;
    esp_err_t r = usb_host_transfer_submit_control(s_client, xfer);
    int ret = 0;
    if (r != ESP_OK) {
        ret = -4;
    } else if (xSemaphoreTake(ctx.done, pdMS_TO_TICKS(xfer->timeout_ms + 200)) != pdTRUE) {
        ret = -6;
    } else if (ctx.status != USB_TRANSFER_STATUS_COMPLETED) {
        ret = -7;
    } else if (out && outsz) {
        size_t n = xfer->actual_num_bytes;
        if (n > sizeof(usb_setup_packet_t)) n -= sizeof(usb_setup_packet_t);
        if (n > outsz) n = outsz;
        memcpy(out, xfer->data_buffer + sizeof(usb_setup_packet_t), n);
        ret = (int)n;
    }
    vSemaphoreDelete(ctx.done);
    usb_host_transfer_free(xfer);
    usb_host_device_close(s_client, dh);
    return ret;
}
typedef struct { SemaphoreHandle_t done; int status; } bulk_ctx_t;

static void bulk_cb(usb_transfer_t *x)
{
    bulk_ctx_t *c = (bulk_ctx_t *)x->context;
    c->status = x->status;
    xSemaphoreGive(c->done);
}

static int bulk_xfer(uint8_t addr, uint8_t ep, uint8_t *buf, size_t len, uint32_t timeout_ms, bool is_in)
{
    if (!s_client) return -1;
    usb_device_handle_t dh = NULL;
    if (usb_host_device_open(s_client, addr, &dh) != ESP_OK) return -2;
    esp_err_t cr = usb_host_interface_claim(s_client, dh, 0, 0);
    if (cr != ESP_OK && cr != ESP_ERR_INVALID_STATE) {
        usb_host_device_close(s_client, dh);
        return -3;
    }
    usb_transfer_t *x = NULL;
    if (usb_host_transfer_alloc(len, 0, &x) != ESP_OK) {
        usb_host_interface_release(s_client, dh, 0);
        usb_host_device_close(s_client, dh);
        return -4;
    }
    bulk_ctx_t ctx = { .done = xSemaphoreCreateBinary(), .status = -99 };
    if (!is_in && buf && len) memcpy(x->data_buffer, buf, len);
    x->num_bytes = len;
    x->device_handle = dh;
    x->bEndpointAddress = ep;
    x->callback = bulk_cb;
    x->context = &ctx;
    x->timeout_ms = timeout_ms ? timeout_ms : 1000;
    int ret = 0;
    esp_err_t se = usb_host_transfer_submit(x);
    if (se != ESP_OK) {
        ESP_LOGE("bulk", "%s submit failed ep=%02x len=%u: %s(%d)",
                 is_in?"IN":"OUT", ep, (unsigned)len, esp_err_to_name(se), se);
        ret = -5;
    } else if (xSemaphoreTake(ctx.done, pdMS_TO_TICKS(x->timeout_ms + 200)) != pdTRUE) {
        ret = -6;
    } else if (ctx.status != USB_TRANSFER_STATUS_COMPLETED) {
        ESP_LOGW("bulk", "%s ep=%02x status=%d actual=%u",
                 is_in?"IN":"OUT", ep, ctx.status, (unsigned)x->actual_num_bytes);
        ret = -7;
    } else {
        ret = (int)x->actual_num_bytes;
        if (is_in && buf && ret > 0) {
            int n = ret > (int)len ? (int)len : ret;
            memcpy(buf, x->data_buffer, n);
        }
    }
    vSemaphoreDelete(ctx.done);
    usb_host_transfer_free(x);
    usb_host_interface_release(s_client, dh, 0);
    usb_host_device_close(s_client, dh);
    return ret;
}

int usb_explorer_bulk_out(uint8_t addr, uint8_t ep, const uint8_t *data, size_t len, uint32_t timeout_ms)
{
    return bulk_xfer(addr, ep, (uint8_t *)data, len, timeout_ms, false);
}

int usb_explorer_bulk_in(uint8_t addr, uint8_t ep, uint8_t *out, size_t outsz, uint32_t timeout_ms)
{
    return bulk_xfer(addr, ep, out, outsz, timeout_ms, true);
}
