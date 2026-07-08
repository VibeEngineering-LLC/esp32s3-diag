#include "diag.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include <string.h>
#include <stdio.h>

static char     s_buf[RING_LOG_CAPACITY];
static uint32_t s_head;         /* следующая позиция записи (mod CAP) */
static uint32_t s_seq;          /* монотонный счётчик записанных байт */
static SemaphoreHandle_t s_lock;
static vprintf_like_t   s_prev_vprintf;

static void ring_append(const char *s, size_t n)
{
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (size_t i = 0; i < n; i++) {
        s_buf[s_head] = s[i];
        s_head = (s_head + 1) % RING_LOG_CAPACITY;
    }
    s_seq += n;
    xSemaphoreGive(s_lock);
}

static int ring_vprintf(const char *fmt, va_list ap)
{
    char tmp[256];
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    if (n < 0) return 0;
    size_t nn = (size_t)n;
    if (nn > sizeof(tmp) - 1) nn = sizeof(tmp) - 1;
    ring_append(tmp, nn);
    if (s_prev_vprintf) {
        va_list ap2;
        va_copy(ap2, ap);
        int r = s_prev_vprintf(fmt, ap2);
        va_end(ap2);
        return r;
    }
    return n;
}

void ring_log_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_head = 0;
    s_seq = 0;
    memset(s_buf, 0, sizeof(s_buf));
    s_prev_vprintf = esp_log_set_vprintf(ring_vprintf);
}

int ring_log_read(uint32_t since_seq, char *out, size_t outsz, uint32_t *next_seq)
{
    if (!s_lock || !out || outsz == 0) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint32_t cur_seq = s_seq;
    uint32_t have = (cur_seq > since_seq) ? (cur_seq - since_seq) : 0;
    if (have > RING_LOG_CAPACITY) have = RING_LOG_CAPACITY;
    if (have > outsz - 1) have = outsz - 1;
    uint32_t start = (s_head + RING_LOG_CAPACITY - have) % RING_LOG_CAPACITY;
    for (uint32_t i = 0; i < have; i++) {
        out[i] = s_buf[(start + i) % RING_LOG_CAPACITY];
    }
    out[have] = 0;
    if (next_seq) *next_seq = cur_seq;
    xSemaphoreGive(s_lock);
    return (int)have;
}