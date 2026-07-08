#include "diag.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "cJSON.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "web";

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

static esp_err_t root_get(httpd_req_t *r)
{
    size_t n = index_html_end - index_html_start;
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_send(r, (const char *)index_html_start, n);
    return ESP_OK;
}

static void send_json(httpd_req_t *r, cJSON *root)
{
    char *s = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_sendstr(r, s ? s : "{}");
    if (s) free(s);
    cJSON_Delete(root);
}

static const char *class_name(usb_class_id_t c)
{
    switch (c) {
    case USB_CLASS_FTDI: return "FTDI";
    case USB_CLASS_CH34X: return "CH34x";
    case USB_CLASS_CP210X: return "CP210x";
    case USB_CLASS_PL2303: return "PL2303";
    case USB_CLASS_CDC_ACM: return "CDC-ACM";
    case USB_CLASS_MSC: return "MSC";
    case USB_CLASS_HID: return "HID";
    case USB_CLASS_VENDOR: return "VENDOR";
    default: return "UNKNOWN";
    }
}

static esp_err_t api_system(httpd_req_t *r)
{
    sys_forensic_t s; system_forensic_snapshot(&s);
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "chip", s.chip_model);
    cJSON_AddNumberToObject(j, "chip_rev", s.chip_revision);
    cJSON_AddNumberToObject(j, "cores", s.cores);
    cJSON_AddNumberToObject(j, "cpu_freq_mhz", s.cpu_freq_mhz);
    cJSON_AddStringToObject(j, "idf_version", s.idf_version);
    cJSON_AddNumberToObject(j, "reset_reason", s.reset_reason);
    cJSON_AddStringToObject(j, "reset_reason_str", s.reset_reason_str);
    cJSON_AddNumberToObject(j, "free_heap", s.free_heap);
    cJSON_AddNumberToObject(j, "min_free_heap", s.min_free_heap);
    cJSON_AddNumberToObject(j, "free_dma", s.free_dma);
    cJSON_AddNumberToObject(j, "largest_free_block", s.largest_free_block);
    cJSON_AddBoolToObject(j, "psram_ok", s.psram_ok);
    cJSON_AddNumberToObject(j, "psram_size", s.psram_size);
    cJSON_AddNumberToObject(j, "psram_free", s.psram_free);
    cJSON_AddNumberToObject(j, "flash_size", s.flash_size);
    cJSON_AddStringToObject(j, "flash_jedec", s.flash_jedec);
    cJSON_AddNumberToObject(j, "uptime_ms", s.uptime_ms);
    cJSON_AddNumberToObject(j, "task_count", s.task_count);
    send_json(r, j);
    return ESP_OK;
}

static void put_dev(cJSON *arr, const usb_dev_info_t *d)
{
    if (!d->address) return;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "address", d->address);
    char hex[8];
    snprintf(hex, sizeof(hex), "%04x", d->vid); cJSON_AddStringToObject(o, "vid", hex);
    snprintf(hex, sizeof(hex), "%04x", d->pid); cJSON_AddStringToObject(o, "pid", hex);
    cJSON_AddNumberToObject(o, "bcd_device", d->bcd_device);
    cJSON_AddNumberToObject(o, "dev_class", d->dev_class);
    cJSON_AddNumberToObject(o, "dev_subclass", d->dev_subclass);
    cJSON_AddNumberToObject(o, "dev_protocol", d->dev_protocol);
    cJSON_AddStringToObject(o, "detected", class_name(d->detected));
    cJSON_AddStringToObject(o, "manufacturer", d->manufacturer);
    cJSON_AddStringToObject(o, "product", d->product);
    cJSON_AddStringToObject(o, "serial", d->serial);
    cJSON_AddNumberToObject(o, "ep_in", d->ep_in_addr);
    cJSON_AddNumberToObject(o, "ep_out", d->ep_out_addr);
    cJSON_AddNumberToObject(o, "ep_in_mps", d->ep_in_mps);
    cJSON_AddNumberToObject(o, "ep_out_mps", d->ep_out_mps);
    char *b64 = cJSON_PrintUnformatted(cJSON_CreateNull());
    if (b64) free(b64);
    cJSON *raw = cJSON_CreateArray();
    for (size_t i = 0; i < d->config_raw_len && i < sizeof(d->config_raw); i++)
        cJSON_AddItemToArray(raw, cJSON_CreateNumber(d->config_raw[i]));
    cJSON_AddItemToObject(o, "config_raw", raw);
    cJSON_AddItemToArray(arr, o);
}

/* Сырые VID/PID последнего поднявшегося устройства + счётчик detach.
   Отличает «шина физически пуста» (enum_events==0) от «что-то мелькнуло,
   но не тот чип / отвал питания» (enum_events>0, last_enum_* заполнены). */
static void add_last_enum(cJSON *j, const usb_explorer_snapshot_t *s)
{
    char hex[8];
    snprintf(hex, sizeof(hex), "%04x", s->last_enum_vid);
    cJSON_AddStringToObject(j, "last_enum_vid", hex);
    snprintf(hex, sizeof(hex), "%04x", s->last_enum_pid);
    cJSON_AddStringToObject(j, "last_enum_pid", hex);
    cJSON_AddNumberToObject(j, "last_enum_class", s->last_enum_class);
    cJSON_AddNumberToObject(j, "dev_gone_events", s->dev_gone_events);
}

static esp_err_t api_usb(httpd_req_t *r)
{
    usb_explorer_snapshot_t s; usb_explorer_snapshot(&s);
    cJSON *j = cJSON_CreateObject();
    cJSON_AddBoolToObject(j, "host_installed", s.host_installed);
    cJSON_AddNumberToObject(j, "enum_events", s.enum_events);
    cJSON_AddNumberToObject(j, "bus_dev_count", s.bus_dev_count);
    cJSON_AddNumberToObject(j, "last_event_ts_ms", s.last_event_ts_ms);
    cJSON_AddNumberToObject(j, "uptime_ms", s.uptime_ms);
    add_last_enum(j, &s);
    cJSON *devs = cJSON_CreateArray();
    for (int i = 0; i < USB_MAX_DEVICES; i++) put_dev(devs, &s.devs[i]);
    cJSON_AddItemToObject(j, "devs", devs);
    send_json(r, j);
    return ESP_OK;
}

static esp_err_t api_probe_status(httpd_req_t *r)
{
    probe_status_t s; spectrometer_probe_status(&s);
    cJSON *j = cJSON_CreateObject();
    cJSON_AddNumberToObject(j, "state", s.state);
    cJSON_AddStringToObject(j, "hint", s.hint);
    cJSON_AddNumberToObject(j, "target_vid", s.target_vid);
    cJSON_AddNumberToObject(j, "target_pid", s.target_pid);
    cJSON_AddStringToObject(j, "target_class", class_name(s.target_class));
    cJSON_AddNumberToObject(j, "baud_tried", s.baud_tried);
    cJSON_AddNumberToObject(j, "updated_ms", s.updated_ms);
    send_json(r, j);
    return ESP_OK;
}

static esp_err_t api_probe_start(httpd_req_t *r)
{
    spectrometer_probe_start();
    httpd_resp_sendstr(r, "{\"ok\":true}");
    return ESP_OK;
}

static esp_err_t api_probe_stop(httpd_req_t *r)
{
    spectrometer_probe_stop();
    httpd_resp_sendstr(r, "{\"ok\":true}");
    return ESP_OK;
}

static esp_err_t api_tasks(httpd_req_t *r)
{
    char buf[4096];
    int n = system_forensic_tasks_dump(buf, sizeof(buf));
    httpd_resp_set_type(r, "text/csv; charset=utf-8");
    httpd_resp_send(r, buf, n);
    return ESP_OK;
}

static esp_err_t api_log(httpd_req_t *r)
{
    char query[64] = {0};
    uint32_t since = 0;
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) == ESP_OK) {
        char v[32];
        if (httpd_query_key_value(query, "since", v, sizeof(v)) == ESP_OK) since = strtoul(v, NULL, 10);
    }
    static char buf[4096];
    uint32_t next = since;
    int n = ring_log_read(since, buf, sizeof(buf), &next);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    char hdr[32]; snprintf(hdr, sizeof(hdr), "%lu", (unsigned long)next);
    httpd_resp_set_hdr(r, "X-Log-Next", hdr);
    httpd_resp_send(r, buf, n);
    return ESP_OK;
}

static esp_err_t api_log_download(httpd_req_t *r)
{
    static char buf[RING_LOG_CAPACITY + 256];
    uint32_t next = 0;
    int n = ring_log_read(0, buf, sizeof(buf), &next);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Disposition", "attachment; filename=\"esp32s3-diag.log\"");
    httpd_resp_send(r, buf, n);
    return ESP_OK;
}

static void report_add_system(cJSON *root)
{
    sys_forensic_t s; system_forensic_snapshot(&s);
    cJSON *sysj = cJSON_CreateObject();
    cJSON_AddStringToObject(sysj, "chip", s.chip_model);
    cJSON_AddNumberToObject(sysj, "chip_rev", s.chip_revision);
    cJSON_AddNumberToObject(sysj, "cores", s.cores);
    cJSON_AddNumberToObject(sysj, "cpu_freq_mhz", s.cpu_freq_mhz);
    cJSON_AddStringToObject(sysj, "idf_version", s.idf_version);
    cJSON_AddStringToObject(sysj, "reset_reason_str", s.reset_reason_str);
    cJSON_AddNumberToObject(sysj, "free_heap", s.free_heap);
    cJSON_AddNumberToObject(sysj, "min_free_heap", s.min_free_heap);
    cJSON_AddNumberToObject(sysj, "free_dma", s.free_dma);
    cJSON_AddBoolToObject(sysj, "psram_ok", s.psram_ok);
    cJSON_AddNumberToObject(sysj, "psram_size", s.psram_size);
    cJSON_AddNumberToObject(sysj, "flash_size", s.flash_size);
    cJSON_AddStringToObject(sysj, "flash_jedec", s.flash_jedec);
    cJSON_AddNumberToObject(sysj, "uptime_ms", s.uptime_ms);
    cJSON_AddItemToObject(root, "system", sysj);
}

static void report_add_usb(cJSON *root)
{
    usb_explorer_snapshot_t u; usb_explorer_snapshot(&u);
    cJSON *usbj = cJSON_CreateObject();
    cJSON_AddBoolToObject(usbj, "host_installed", u.host_installed);
    cJSON_AddNumberToObject(usbj, "enum_events", u.enum_events);
    cJSON_AddNumberToObject(usbj, "bus_dev_count", u.bus_dev_count);
    cJSON_AddNumberToObject(usbj, "last_event_ts_ms", u.last_event_ts_ms);
    add_last_enum(usbj, &u);
    cJSON *devs = cJSON_CreateArray();
    for (int i = 0; i < USB_MAX_DEVICES; i++) put_dev(devs, &u.devs[i]);
    cJSON_AddItemToObject(usbj, "devs", devs);
    cJSON_AddItemToObject(root, "usb", usbj);
}

static void report_add_probe(cJSON *root)
{
    probe_status_t p; spectrometer_probe_status(&p);
    cJSON *pj = cJSON_CreateObject();
    cJSON_AddNumberToObject(pj, "state", p.state);
    cJSON_AddStringToObject(pj, "hint", p.hint);
    cJSON_AddNumberToObject(pj, "target_vid", p.target_vid);
    cJSON_AddNumberToObject(pj, "target_pid", p.target_pid);
    cJSON_AddStringToObject(pj, "target_class", class_name(p.target_class));
    cJSON_AddNumberToObject(pj, "baud_tried", p.baud_tried);
    cJSON_AddItemToObject(root, "probe", pj);
}

static void report_add_streams(cJSON *root)
{
    static char tbuf[4096]; static char lbuf[RING_LOG_CAPACITY + 256];
    int tn = system_forensic_tasks_dump(tbuf, sizeof(tbuf) - 1);
    if (tn < 0 || tn >= (int)sizeof(tbuf)) tn = 0;
    tbuf[tn] = 0;
    uint32_t next = 0;
    int ln = ring_log_read(0, lbuf, sizeof(lbuf) - 1, &next);
    if (ln < 0 || ln >= (int)sizeof(lbuf)) ln = 0;
    lbuf[ln] = 0;
    cJSON_AddStringToObject(root, "tasks_csv", tbuf);
    cJSON_AddStringToObject(root, "log", lbuf);
}

static esp_err_t api_report(httpd_req_t *r)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "report_format", "esp32s3-diag/v1");
    report_add_system(root);
    report_add_usb(root);
    report_add_probe(root);
    report_add_streams(root);
    char *s = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(r, "application/json; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Disposition", "attachment; filename=\"esp32s3-diag-report.json\"");
    httpd_resp_sendstr(r, s ? s : "{}");
    if (s) free(s);
    cJSON_Delete(root);
    return ESP_OK;
}

static esp_err_t api_control_xfer(httpd_req_t *r)
{
    char body[512];
    int len = httpd_req_recv(r, body, sizeof(body) - 1);
    if (len <= 0) { httpd_resp_send_500(r); return ESP_OK; }
    body[len] = 0;
    cJSON *j = cJSON_Parse(body);
    if (!j) { httpd_resp_send_500(r); return ESP_OK; }
    uint8_t addr = (uint8_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "address"));
    uint8_t bmRT = (uint8_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "bmRequestType"));
    uint8_t bReq = (uint8_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "bRequest"));
    uint16_t wVal = (uint16_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "wValue"));
    uint16_t wIdx = (uint16_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "wIndex"));
    uint16_t wLen = (uint16_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "wLength"));
    cJSON_Delete(j);
    uint8_t out[256] = {0};
    if (wLen > sizeof(out)) wLen = sizeof(out);
    int n = usb_explorer_control_transfer(addr, bmRT, bReq, wVal, wIdx, wLen, out, sizeof(out), 2000);
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddNumberToObject(resp, "result", n);
    cJSON *data = cJSON_CreateArray();
    if (n > 0) for (int i = 0; i < n; i++) cJSON_AddItemToArray(data, cJSON_CreateNumber(out[i]));
    cJSON_AddItemToObject(resp, "data", data);
    send_json(r, resp);
    return ESP_OK;
}

static esp_err_t api_bulk_out(httpd_req_t *r);
static esp_err_t api_bulk_in(httpd_req_t *r);

void web_server_init(void)
{
    if (wifi_mgr_is_ap_mode()) {
        ESP_LOGI(TAG, "AP mode: skipping main web server (captive portal owns :80)");
        return;
    }
    httpd_handle_t h = NULL;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 16;
    cfg.stack_size = 8192;
    cfg.lru_purge_enable = true;
    if (httpd_start(&h, &cfg) != ESP_OK) { ESP_LOGE(TAG, "httpd_start failed"); return; }

    httpd_uri_t u_root = { .uri = "/", .method = HTTP_GET, .handler = root_get };
    httpd_uri_t u_sys  = { .uri = "/api/system", .method = HTTP_GET, .handler = api_system };
    httpd_uri_t u_usb  = { .uri = "/api/usb", .method = HTTP_GET, .handler = api_usb };
    httpd_uri_t u_pst  = { .uri = "/api/probe/status", .method = HTTP_GET, .handler = api_probe_status };
    httpd_uri_t u_pst2 = { .uri = "/api/probe/start", .method = HTTP_POST, .handler = api_probe_start };
    httpd_uri_t u_psp  = { .uri = "/api/probe/stop", .method = HTTP_POST, .handler = api_probe_stop };
    httpd_uri_t u_tsk  = { .uri = "/api/tasks", .method = HTTP_GET, .handler = api_tasks };
    httpd_uri_t u_log  = { .uri = "/api/log", .method = HTTP_GET, .handler = api_log };
    httpd_uri_t u_ctl  = { .uri = "/api/control-transfer", .method = HTTP_POST, .handler = api_control_xfer };
    httpd_uri_t u_ldl  = { .uri = "/api/log/download", .method = HTTP_GET, .handler = api_log_download };
    httpd_uri_t u_rep  = { .uri = "/api/report", .method = HTTP_GET, .handler = api_report };
    httpd_uri_t u_bo   = { .uri = "/api/bulk-out", .method = HTTP_POST, .handler = api_bulk_out };
    httpd_uri_t u_bi   = { .uri = "/api/bulk-in", .method = HTTP_GET, .handler = api_bulk_in };
    httpd_register_uri_handler(h, &u_root);
    httpd_register_uri_handler(h, &u_sys);
    httpd_register_uri_handler(h, &u_usb);
    httpd_register_uri_handler(h, &u_pst);
    httpd_register_uri_handler(h, &u_pst2);
    httpd_register_uri_handler(h, &u_psp);
    httpd_register_uri_handler(h, &u_tsk);
    httpd_register_uri_handler(h, &u_log);
    httpd_register_uri_handler(h, &u_ctl);
    httpd_register_uri_handler(h, &u_ldl);
    httpd_register_uri_handler(h, &u_rep);
    httpd_register_uri_handler(h, &u_bo);
    httpd_register_uri_handler(h, &u_bi);
    ESP_LOGI(TAG, "web up");
}
static esp_err_t api_bulk_out(httpd_req_t *r)
{
    char body[1024];
    int len = httpd_req_recv(r, body, sizeof(body) - 1);
    if (len <= 0) { httpd_resp_send_500(r); return ESP_OK; }
    body[len] = 0;
    cJSON *j = cJSON_Parse(body);
    if (!j) { httpd_resp_send_500(r); return ESP_OK; }
    uint8_t addr = (uint8_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "addr"));
    uint8_t ep   = (uint8_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "ep"));
    uint32_t to  = (uint32_t)cJSON_GetNumberValue(cJSON_GetObjectItem(j, "timeout"));
    cJSON *arr = cJSON_GetObjectItem(j, "data");
    static uint8_t buf[512];
    int n = 0;
    if (cJSON_IsArray(arr)) {
        int sz = cJSON_GetArraySize(arr);
        if (sz > (int)sizeof(buf)) sz = (int)sizeof(buf);
        for (int i = 0; i < sz; i++) buf[n++] = (uint8_t)cJSON_GetNumberValue(cJSON_GetArrayItem(arr, i));
    }
    cJSON_Delete(j);
    int rc = usb_explorer_bulk_out(addr, ep, buf, n, to ? to : 1000);
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddNumberToObject(resp, "result", rc);
    cJSON_AddNumberToObject(resp, "sent", n);
    send_json(r, resp);
    return ESP_OK;
}

static esp_err_t api_bulk_in(httpd_req_t *r)
{
    char q[128] = {0};
    uint8_t addr = 0, ep = 0x81;
    uint32_t len = 64, to = 1000;
    if (httpd_req_get_url_query_str(r, q, sizeof(q)) == ESP_OK) {
        char v[16];
        if (httpd_query_key_value(q, "addr", v, sizeof(v)) == ESP_OK) addr = (uint8_t)strtoul(v, NULL, 0);
        if (httpd_query_key_value(q, "ep",   v, sizeof(v)) == ESP_OK) ep   = (uint8_t)strtoul(v, NULL, 0);
        if (httpd_query_key_value(q, "len",  v, sizeof(v)) == ESP_OK) len  = strtoul(v, NULL, 0);
        if (httpd_query_key_value(q, "timeout", v, sizeof(v)) == ESP_OK) to = strtoul(v, NULL, 0);
    }
    if (len > 512) len = 512;
    static uint8_t buf[512];
    int rc = usb_explorer_bulk_in(addr, ep, buf, len, to);
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddNumberToObject(resp, "result", rc);
    cJSON *data = cJSON_CreateArray();
    if (rc > 0) for (int i = 0; i < rc; i++) cJSON_AddItemToArray(data, cJSON_CreateNumber(buf[i]));
    cJSON_AddItemToObject(resp, "data", data);
    send_json(r, resp);
    return ESP_OK;
}
