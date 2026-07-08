#include "diag.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static const char *rr_str(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_POWERON:  return "POWERON";
        case ESP_RST_EXT:      return "EXT";
        case ESP_RST_SW:       return "SW";
        case ESP_RST_PANIC:    return "PANIC";
        case ESP_RST_INT_WDT:  return "INT_WDT";
        case ESP_RST_TASK_WDT: return "TASK_WDT";
        case ESP_RST_WDT:      return "WDT";
        case ESP_RST_DEEPSLEEP:return "DEEPSLEEP";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_SDIO:     return "SDIO";
        case ESP_RST_USB:      return "USB";
        case ESP_RST_JTAG:     return "JTAG";
        default:               return "UNKNOWN";
    }
}

void system_forensic_snapshot(sys_forensic_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    switch (chip.model) {
        case CHIP_ESP32:    strcpy(out->chip_model, "ESP32");    break;
        case CHIP_ESP32S2:  strcpy(out->chip_model, "ESP32-S2"); break;
        case CHIP_ESP32S3:  strcpy(out->chip_model, "ESP32-S3"); break;
        case CHIP_ESP32C3:  strcpy(out->chip_model, "ESP32-C3"); break;
        case CHIP_ESP32C6:  strcpy(out->chip_model, "ESP32-C6"); break;
        default:            snprintf(out->chip_model, sizeof(out->chip_model), "?%d", chip.model);
    }
    out->chip_revision = chip.revision;
    out->cores = chip.cores;
    out->cpu_freq_mhz = 240;

    strncpy(out->idf_version, esp_get_idf_version(), sizeof(out->idf_version) - 1);
    esp_reset_reason_t rr = esp_reset_reason();
    out->reset_reason = (uint32_t)rr;
    strncpy(out->reset_reason_str, rr_str(rr), sizeof(out->reset_reason_str) - 1);

    out->free_heap          = esp_get_free_heap_size();
    out->min_free_heap      = esp_get_minimum_free_heap_size();
    out->largest_free_block = heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
    out->free_dma           = heap_caps_get_free_size(MALLOC_CAP_DMA);

#ifdef CONFIG_SPIRAM
    out->psram_ok = esp_psram_is_initialized();
    if (out->psram_ok) {
        out->psram_size = esp_psram_get_size();
        out->psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    }
#endif

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);
    out->flash_size = flash_size;
    uint32_t jedec = 0;
    esp_flash_read_id(NULL, &jedec);
    snprintf(out->flash_jedec, sizeof(out->flash_jedec), "0x%06lx", (unsigned long)jedec);

    out->uptime_ms = (uint32_t)(esp_timer_get_time() / 1000);
    out->task_count = uxTaskGetNumberOfTasks();
}

int system_forensic_tasks_dump(char *out, size_t outsz)
{
    if (!out || outsz == 0) return 0;
#if configUSE_TRACE_FACILITY == 1
    UBaseType_t n = uxTaskGetNumberOfTasks();
    TaskStatus_t *arr = calloc(n, sizeof(TaskStatus_t));
    if (!arr) { out[0] = 0; return 0; }
    n = uxTaskGetSystemState(arr, n, NULL);
    size_t used = 0;
    used += snprintf(out + used, outsz - used, "name,prio,state,hwm,core\n");
    for (UBaseType_t i = 0; i < n && used + 80 < outsz; i++) {
        int core = -1;
#if configTASKLIST_INCLUDE_COREID == 1
        core = (int)arr[i].xCoreID;
#endif
        used += snprintf(out + used, outsz - used, "%s,%u,%u,%u,%d\n",
                         arr[i].pcTaskName, (unsigned)arr[i].uxCurrentPriority,
                         (unsigned)arr[i].eCurrentState, (unsigned)arr[i].usStackHighWaterMark,
                         core);
    }
    free(arr);
    return (int)used;
#else
    snprintf(out, outsz, "task tracing disabled (configUSE_TRACE_FACILITY=0)\n");
    return (int)strlen(out);
#endif
}