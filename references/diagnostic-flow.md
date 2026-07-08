# Этапы диагностики платы (esp32s3-diag)

Плата esp32s3-diag работает как «рентген» USB-стека ESP32-S3. Даёт визуальные ответы на
цепочку из 6 этапов — на каком именно шаге сломалась чужая (диагностируемая) прошивка.

Один этап = один блок в UI (`/`). Красный блок = сломано, зелёный = ок, серый = не запущено.

---

## Этап 1 — Boot (загрузка контроллера)

**Что проверяем.** Плата вообще жива, PSRAM инициализирована, ESP-IDF доехал до `app_main`,
`reset_reason != panic/wdt`.

**Endpoint.** `GET /api/system`.

**Зелёные критерии.**
- `chip = "ESP32-S3"`, `cores = 2`.
- `psram_ok = true`, `psram_size ≥ 8 388 608` (8 МБ+).
- `reset_reason_str` = `POWERON` / `SW` / `USB` — но НЕ `BROWNOUT` / `TASK_WDT` / `PANIC`.
- `free_heap > 200 000` в первые 30 сек после старта.

**Красное — что делать.**
- `BROWNOUT` → плохое питание USB или недостаточный ток БП (>500 мА нужно).
- `TASK_WDT` → зависла задача, снять `/api/tasks` и посмотреть какая.
- `psram_ok = false` → OCT-PSRAM не сконфигурена в sdkconfig, либо чип без PSRAM.

## Этап 2 — WiFi (сеть управления)

**Что проверяем.** Плата поднялась в STA, доступна по IP + mDNS.

**Endpoint.** факт того что UI открывается (`GET /`).

**Зелёные критерии.**
- Плата отвечает на `/api/system` < 100 мс.
- mDNS `esp32s3-diag.local` резолвится.

**Красное.** Плата не выходит из captive-portal `esp32s3-diag-Setup`. → NVS namespace `wifi`
не залит; заново через `/api/connect` или `scripts/nvs_wifi.bin`.

## Этап 3 — USB Host installed

**Что проверяем.** Драйвер `usb_host_install` отработал без ошибок, `enum_filter_cb`
зарегистрирован.

**Endpoint.** `GET /api/usb` → `host_installed`.

**Зелёные.** `host_installed = true`.

**Красное.** `host_installed = false` → провал `usb_host_install` (обычно OTG клок не поднят
или конфликт с USB-JTAG). Снять лог `/api/log`.

## Этап 4 — Enum (обнаружение подключённого прибора)

**Что проверяем.** При подключении прибора счётчик `enum_events` инкрементится, шина
регистрирует новое устройство.

**Endpoint.** `GET /api/usb` → `enum_events`, `bus_dev_count`, `devs[]`, а также
`last_enum_vid`/`last_enum_pid`/`last_enum_class` (сырые VID:PID/класс ЛЮБОГО поднявшегося
устройства — латчатся в `enum_filter_cb` ещё до `usb_host_device_open`, поэтому переживают
устройство, которое enum-нулось и сразу отвалилось) и `dev_gone_events` (счётчик отключений
`DEV_GONE`).

**Зелёные.** После подключения прибора: `enum_events += 1`, `bus_dev_count = 1`, `devs[0]`
содержит корректные VID/PID.

**Красное.**
- Прибор подключён, а `enum_events` не растёт (`last_enum_vid = 0000`) → **шина физически
  пуста**: проблема с VBUS / D+/D-. Проверить подключение USB-Host mux к USB1 (не USB0). Другой кабель.
- `enum_events` растёт, но `devs[]` пуст, а `last_enum_vid/pid` заполнены → устройство
  поднялось, но `usb_host_device_open` не удался. Смотреть сырые `last_enum_vid:pid` — это
  **опознание чипа**: если VID:PID не совпадает с эталоном → подключён не тот конвертер
  (не FTDI/CH34x/CP210x целевого прибора); если совпадает → отвал питания на open.
- `enum_events` растёт непрерывно + `dev_gone_events` растёт → прибор enum-ится и сразу
  отключается → over-current protection ESP32-S3 срабатывает. USB Host питание слабое.

## Этап 5 — Detect (классификация USB-serial чипа)

**Что проверяем.** Плата опознала чип: FTDI / CH34x / CP210x / PL2303.

**Endpoint.** `GET /api/usb` → `devs[0].detected`, сравнение с эталоном из
`references/known-devices/`.

**Зелёные.** `detected` совпадает с классом эталонного прибора по VID:PID.

**Красное.** `detected = UNKNOWN` при живом VID:PID → расширить classifier в
`usb_explorer.c`. Прибор с неизвестным VID — уточнить у пользователя модель. Если `devs[]`
пуст, но `last_enum_vid/pid` заполнены (open не удался) — классификация идёт по сырым
`last_enum_*`: чужой VID:PID = не тот чип конвертера.

**Diff с эталоном.** UI кнопка «Сравнить с эталоном» — грузит подходящий `refNN_*.json` из
`references/known-devices/` и делает поле-в-поле diff. Расхождение config_raw = разная
ревизия чипа или другая прошивка.

## Этап 6 — Handshake (диалог с прибором)

**Что проверяем.** Плата умеет говорить с прибором его же протоколом — FTDI vendor init
(SIO_RESET / SET_BAUDRATE / SET_DATA / SET_FLOW) + прикладной handshake (SHPROTO `-inf`).

**Endpoint.** `POST /api/probe/start` → `GET /api/probe/status` пока `state = TALK`.

**Зелёные.** `state = FOUND`, `hint` содержит распарсенное поле `-inf` (серийник прибора).

**Красное.**
- `state = NOT_FOUND` после полного обхода бодов → прибор глух, либо кабель, либо
  прошивка прибора не в SHPROTO-режиме.
- `state = BAUD_SWEEP` подвис → control-transfer FTDI фейлится. Снять raw через
  `POST /api/control-transfer` (см. вкладку «Control-transfer») и проверить bmRequestType.

## Сохранение отчёта для пересылки

- `GET /api/log/download` → `esp32s3-diag.log` (весь ring-buffer как текст).
- `GET /api/report` → `esp32s3-diag-report.json` (system + usb + probe + tasks + log).

Оба открываются в браузере одной кнопкой во вкладке «Лог». Файл прикладывается к обращению
за диагнозом.