# Библиотека эталонов USB-приборов

Каждый JSON здесь — «отпечаток» одного известного прибора, снятого через `/api/usb` на
рабочей `esp32s3-diag` плате. Служит эталоном для дифференциальной диагностики любой
проблемной платы, где USB Host не поднимает прибор.

## Формат имени

`ref<NN>_<chip>_<serial>.json`

- `NN` — порядковый (01, 02, ...).
- `chip` — USB-serial чип (ft232r / ch34x / cp210x / pl2303 / ...).
- `serial` — заводской serial-number прибора (уникален у FTDI, часто отсутствует у CH34x).

## Обязательные поля JSON

| поле | смысл |
|---|---|
| `vid`/`pid` | 4-hex, идентификатор класса |
| `bcd_device` | ревизия USB |
| `dev_class/subclass/protocol` | обычно 00/00/00 у vendor-class |
| `detected` | FTDI / CH34x / CP210x / PL2303 / VENDOR / UNKNOWN |
| `manufacturer`, `product`, `serial` | строковые дескрипторы |
| `ep_in`/`ep_out` | адреса endpoint (0x81/0x02 у FTDI R) |
| `ep_in_mps`/`ep_out_mps` | max packet size (обычно 64 у full-speed) |
| `config_raw` | сырой config descriptor (байтовый массив) — самый жёсткий эталон |

## Как сохранить новый эталон

1. Плата esp32s3-diag должна быть в STA-режиме и доступна по HTTP (mDNS `esp32s3-diag.local`
   или IP из STATUS.md).
2. Подключить прибор к порту USB Host платы, дождаться `enum_events++` в `/api/usb`.
3. Скачать снапшот:

   ```powershell
   curl.exe -s http://esp32s3-diag.local/api/usb -o "ref<NN>_<chip>_<serial>.json"
   ```

4. Проверить: `bus_dev_count = 1`, `devs[0].address = 1`, `product`/`serial` не пустые,
   `config_raw` длиной ≥ 18 байт.
5. Отредактировать имя файла под серийник прибора.
6. Приложить сюда + строку в таблицу ниже.

## Реестр эталонов

| Файл | VID:PID | Чип | Manufacturer / Product | Serial | EP-in | EP-out | Прибор |
|---|---|---|---|---|---|---|---|
| `ref01_ft232r_BK00866Q.json` | 0403:6001 | FT232R | FTDI / FT232R USB UART | BK00866Q | 0x81 (64) | 0x02 (64) | AtomSpectra #1 (оператор) |
| `ref02_ft232r_AV0KDM3P.json` | 0403:6001 | FT232R | FTDI / FT232R USB UART | AV0KDM3P | 0x81 (64) | 0x02 (64) | AtomSpectra #2 (оператор) |

## Диагностическое применение

Симптом «плата не видит прибор». Порядок сравнения с эталоном:

1. **VID:PID** — если не совпадают, прибор нестандартной ревизии. Уточнить у пользователя
   модель и год выпуска.
2. **detected** — если `UNKNOWN` при известном VID:PID → баг классификатора в `usb_explorer.c`.
3. **manufacturer/product/serial** — пусто при живом VID:PID → сбой чтения string descriptor
   (частая проблема на плохих кабелях / USB Host питании).
4. **ep_in_addr / ep_out_addr / mps** — расхождение → alt-config или другая ревизия чипа,
   нужен свой baud-init.
5. **config_raw** — байт-в-байт совпадение с эталоном = прибор ровно тот же. Расхождение
   даже в 1 байте → другая версия прошивки чипа или другой класс.

Если ни по одному эталону нет матча — снять снапшот от «плохой» платы одной командой
`curl -s http://<плохая-плата>/api/usb -o problem.json` и сравнить с эталоном через diff.