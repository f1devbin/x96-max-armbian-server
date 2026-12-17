# X96 Max (S905X2) → Armbian-сервер

> Как оживить «кирпич» X96 Max 4/32, поставить Armbian в eMMC и превратить приставку
> в headless-сервер: часовой дисплей, NTP, ZRAM, BlueZ, бэкапы.
> Всё проверено на живом устройстве; грабли и решения описаны.
>
> **Финальное состояние:** Debian 13 (trixie) 13.8, ядро `6.18.66-ophub`, aarch64,
> загрузка с eMMC, SSH `root@192.168.1.193`.

---

## Содержание

- [Железо](#железо)
- [Что было сломано](#что-было-сломано)
- [Восстановление: пошагово](#восстановление-пошагово)
- [Главные грабли](#главные-грабли)
- [Финальная конфигурация](#финальная-конфигурация)
- [Часы на передней панели (FD628/openvfd)](#часы-на-передней-панели-fd628openvfd)
- [Бэкап и восстановление](#бэкап-и-восстановление)
- [Обновление до Debian 13 (trixie)](#обновление-до-debian-13-trixie)
- [Файлы репозитория](#файлы-репозитория)
- [Релизы (образы и прошивки)](#релизы-образы-и-прошивки)
- [Полезные ссылки](#полезные-ссылки)

---

## Железо

| | |
|---|---|
| Устройство | X96 Max 4/32 (Vontar / Amediatech), Amlogic **S905X2** (`meson-g12a`) |
| RAM | 3,7 ГБ |
| eMMC | 32 ГБ (`mmcblk2`) |
| Дисплей | 7-сегментный, чип **FD628** (клон Holtek HT1628 / VK1628), 3 провода |
| Питание | **DC-гнездо не работает** — питание только через USB (зарядка 5 В / 2 А в синий порт USB3) |
| Итог | headless-сервер без монитора, клавиатуры и SD-карты |

---

## Что было сломано

Симптомы: чёрный экран, диод горит, изредка определяется как USB-устройство `1b8e:c003`.

Выяснено по шагам:

1. **DC-гнездо не подаёт питание** — диод загорается только от USB-кабеля. Питания от USB-порта ноутбука (0,5–0,9 А) не хватает на загрузку: отсюда «чёрный экран» и обрывы USB (`error -71`).
2. **eMMC (32 ГБ) жива** — запись/чтение проверены байт в байт.
3. **Убит загрузчик в eMMC** (следствие неудачных прошивок) — BootROM уходил в режим прошивки вместо загрузки системы.

---

## Восстановление: пошагово

### Шаг 1. Стоковый Android через Windows

- Windows-ПК + **Microsoft Visual C++ 2010 x86** (без него Burning Tool не запускается: «не обнаружена mfc100.dll»).
- **Amlogic USB Burning Tool v2.2.4** (не v3.2.0 — она битая, нет меню File).
- `File → Import image` → `aml_upgrade_package.img` (стоковая прошивка X96 Max S905X2).
- Галочки: **Erase flash**, **Erase bootloader**, **Reset after burn**.
- Start → подключить бокс в **синий порт USB3** (через хаб с питанием).
- Итог: бокс оживает с Android 9. Это доказывает, что eMMC и SoC целы.

### Шаг 2. Загрузить Armbian с SD-карты

```sh
dd if=Armbian_..._amlogic_s905x2_....img of=/dev/sdX bs=4M conv=fsync
```

Проверять **полный** sha256 после записи (не только первые мегабайты).

Вставить карту в слот **CARD**, питание от зарядки (USB к ПК **не** подключать).
Если не грузится — нужен рабочий загрузчик в eMMC (см. Шаг 2а).

### Шаг 2а. Запись загрузчика в eMMC из Linux (pyamlboot)

Бокс в режиме прошивки (USB к ПК + передёрг питания):

```sh
python3 -m venv venv && venv/bin/pip install pyusb
git clone https://github.com/superna9999/pyamlboot
# запись u-boot-x96max.bin (748175 байт, лежит в /boot образа Armbian)
# в раздел bootloader: download store bootloader normal <size> + writeMedia + get_status
```

После этого бокс грузит Armbian с SD-карты.

### Шаг 3. Установка Armbian в eMMC (главный шаг)

С загруженной с SD системы, по SSH или из консоли:

```sh
printf "301\n1\n" | armbian-install -m yes
```

- Модель: **301** (`X96-Max-4GB`, dtb `meson-g12a-x96-max.dtb`)
- Файловая система: **1** (ext4)
- Ключ **`-m yes` обязателен** (см. «грабли»)
- В логе должно быть: `01. Write Mainline bootloader: [ x96max-u-boot.bin.sd.bin ]`
- Дождаться: `[ SUCCESS ] Installation completed successfully.`

### Шаг 4. Проверка

```sh
poweroff      # вынуть SD, включить от зарядки
lsblk         # mmcblk2 = / и /boot, mmcblk1 нет
reboot        # система должна вернуться сама (~40 с)
```

---

## Главные грабли

> ⚠️ **`armbian-install` без `-m yes` записывает в eMMC не тот загрузчик.**
> В скрипте (строки 440–452) при `auto_mainline_uboot="no"` и пустом `BOOTLOADER_IMG`
> он делает `dd if=MYBOX_UBOOT of=eMMC ... count=8191` — возвращает резервную копию
> **старого сломанного** загрузчика. Результат — чёрный экран.
> С `-m yes` пишется `x96max-u-boot.bin.sd.bin` (mainline) — и всё работает.

- Модель в меню: **X96-Max-4GB = ID 301**. Не путать с X96-Max-2GB (302) и X96-Max+ (s905x3).
- Аппаратные разделы `mmcblk2boot0/boot1` защищены от записи (`force_ro=1`):
  ```sh
  echo 0 > /sys/block/mmcblk2boot0/force_ro
  ```
  Но для этого бокса рабочий загрузчик живёт в обычной области (сектор 0/1) — boot0 трогать не обязательно.
- **Не оставлять** самодельных скриптов/сервисов, которые пишут в eMMC при загрузке:
  у нас такой сервис перезаписывал загрузчик на каждом старте и «убивал» систему после перезагрузки. Проверять:
  ```sh
  ls /etc/systemd/system/multi-user.target.wants/
  grep -r "mmcblk2" /usr/local/bin /etc/systemd/system 2>/dev/null
  ```
- **Режим прошивки**: USB к ПК + передёрг питания. **Если вставлена SD** — BootROM сначала грузит её, и режима прошивки не будет (карту вынуть).
- `reboot` работает; после жёсткого выдёргивания питания может не подняться до передёрга — не пугаться.

---

## Финальная конфигурация

| Параметр | Значение |
|---|---|
| Система | Debian 13.8 (trixie), ядро 6.18.66-ophub, aarch64 |
| Загрузка | eMMC (`mmcblk2p1` = `/boot` 511 МБ, `mmcblk2p2` = `/` 28 ГБ) |
| Хостнейм | `x96max` |
| SSH | `root@192.168.1.193` (ключ + пароль) |
| Сети | eth0: DHCP `192.167.1.165` + постоянный `192.168.1.193` |
| Локаль | ru_RU.UTF-8, консольная раскладка `ru` |
| Время | NTP (chrony), часовой пояс `Europe/Minsk` |
| ZRAM | 1,8 ГБ сжатого swap (`armbian-zram-config.service`) |
| Bluetooth | Broadcom BCM4356 (hci0), `bluez` 5.82, служба активна |
| Часы | openvfd, контроллер TM1618, иконки выключены |
| Свободно | ~26 ГБ из 28 |

Постоянный IP добавляется NetworkManager-dispatcher-скриптом
`/etc/NetworkManager/dispatcher.d/50-static-ip`:

```sh
#!/bin/sh
if [ "$1" = "eth0" ] && [ "$2" = "up" ]; then
    /usr/sbin/ip addr add 192.168.1.193/24 dev eth0 2>/dev/null || true
fi
```

---

## Часы на передней панели (FD628/openvfd)

Симптом: после установки Armbian экранчик не горит, хотя в Android часы работали.

Причина двойная:

1. в dtb уже есть узел `spi-gpio` + `display@0` (fd628/tm1628) на пинах GPIO 64/63 и GPIOAO 10, но **драйвера fd628 в ядре нет** — узел бесполезен, а `spi-gpio` занимает пины и не даёт работать `openvfd`;
2. модуль `openvfd` — платформенный: ему нужен узел `compatible="open,vfd"` в device tree, иначе `/dev/openvfd` не создаётся.

### Решение

1. Декомпилировать dtb:
   ```sh
   dtc -I dtb -O dts -o x96.dts /boot/dtb/amlogic/meson-g12a-x96-max.dtb
   ```
2. В узле `spi-gpio` добавить `status = "disabled";`
3. В корень dtb (после свойств корня, до подузлов!) добавить:

   ```dts
   openvfd {
       compatible = "open,vfd";
       status = "okay";
       openvfd_gpio_clk = <0x15 0x40 0x00>;   /* &gpio 64 */
       openvfd_gpio_dat = <0x15 0x3f 0x00>;   /* &gpio 63 */
       openvfd_gpio_stb = <0x4c 0x0a 0x00>;   /* &gpio_ao 10 */
       openvfd_chars = <0x04 0x00 0x01 0x02 0x03>;
       openvfd_dot_bits = <0x00 0x01 0x02 0x03 0x04 0x05 0x06>;
       openvfd_display_type = <0x02 0x00 0x01 0x02>;  /* 0x02 = TM1618 */
   };
   ```

   `0x15` = phandle `&gpio`, `0x4c` = phandle `&gpio_ao` — брать из своего dts!

   **Последний байт `openvfd_display_type` — контроллер:**
   `0x00 = FD628`, `0x01 = FD620`, `0x02 = TM1618`, `0x04 = HBS658`.
   Для панели X96 Max рабочий — **TM1618 (0x02)**; с FD628 цифры выводятся «кашей».

4. Собрать и положить:
   ```sh
   dtc -I dts -O dtb -o /boot/dtb/amlogic/meson-g12a-x96-max-vfd.dtb x96-vfd.dts
   ```
5. В `/boot/uEnv.txt`: `FDT=/dtb/amlogic/meson-g12a-x96-max-vfd.dtb`
6. Автозапуск в `/etc/custom_service/start_service.sh`:
   ```sh
   openvfd_enable="yes"
   openvfd_boxid="11"      # 11 = X96 Max
   openvfd_restart="yes"
   ```
7. Перезагрузка. Проверка: `pgrep -a vfdservice`, `cat /sys/class/leds/openvfd/brightness` (=7), `ls -l /dev/openvfd`.

> Устройство называется `/dev/openvfd` (не `/dev/vfd`) — это нормально.

**Время на экранчике:** образ приезжает с `Asia/Shanghai (+08)` — отсюда «неверное время»:
```sh
timedatectl set-timezone Europe/Minsk
timedatectl set-ntp true
```

**Иконки APPS/USB/SETUP/CARD/HD/CVBS** включаются скриптом `armbian-openvfd` при старте.
Выключить: в `/usr/share/openvfd/conf/x96max.conf` поставить `functions=''`
(или вручную `echo usb > /sys/class/leds/openvfd/led_off`).

**Честный статус:** карта сегментов этой панели не совпадает с таблицей openvfd полностью —
часть цифр выводится с лишними/недостающими сегментами. Перепробованы FD628 (0x00),
TM1618 (0x02), тип 4D_7S_COL (0x05), display_type 0x01/0x02 — выбран лучший вариант.
Чип визуально подтверждён: **FD628** (клон HT1628/VK1628). Попытка управления из
userspace через gpio-cdev (`scripts/fd628_gpio.c`) дала частичный результат —
см. `docs/АНАЛИЗ_FD655_КИТА.md`.

---

## Бэкап и восстановление

### Сделать бэкап

```sh
# потоком по сети (образ сразу на ноутбук, сжатый gzip)
ssh root@192.168.1.193 "dd if=/dev/mmcblk2 bs=4M 2>/dev/null | gzip -1 -c" \
    > x96max-emmc-$(date +%F).img.gz
gzip -t x96max-emmc-$(date +%F).img.gz
sha256sum x96max-emmc-$(date +%F).img.gz
```

Размер: **1,2 ГБ** (развёрнутый 31 272 730 624 байт = весь eMMC).
Перед бэкапом полезно почистить свободное место: `fstrim -av`, затем залить нули в
свободное пространство (образ уменьшается с 9,3 ГБ до 1,2 ГБ).

### Восстановить

Из системы, загруженной с SD-карты:

```sh
gzip -dc x96max-emmc-2026-12-14.img.gz | ssh root@<IP> "dd of=/dev/mmcblk2 bs=4M conv=fsync"
# или
rsync -avP x96max-emmc-2026-12-14.img.gz root@<IP>:/root/emmc.img.gz
ssh root@<IP> "gzip -dc /root/emmc.img.gz | dd of=/dev/mmcblk2 bs=4M conv=fsync"
```

Затем `sync`, `poweroff`, вынуть SD, включить.

### Аварийное восстановление

- **Есть SD** — вставить в CARD, питание от зарядки, система поднимется с карты; из неё починить eMMC.
- **Нет SD** — режим прошивки (USB к ПК + передёрг питания) + Windows Burning Tool + стоковая прошивка,
  затем заново Шаги 2–3.
- **Крайний случай** — замыкание контактов eMMC на плате (раздел 12.3.2 документации ophub) — возврат к Android.

---

## Обновление до Debian 13 (trixie)

Сделано свежей установкой (надёжнее in-place apt-апгрейда на Armbian).

1. Образ под наш SoC (не generic!):
   `Armbian_26.11.0_amlogic_s905x2_trixie_6.18.66_server_2026.12.01.img.gz`
2. Распаковать → записать на SD → **полный** sha256.
3. Дописать на SD статический IP (без монитора): `/etc/NetworkManager/dispatcher.d/50-static-ip`.
4. Карту в CARD, питание, передёрг. Вход: `root/1234` (дефолт образа).
5. **У свежей системы новый SSH-ключ**:
   ```sh
   ssh-keygen -f ~/.ssh/known_hosts -R 192.168.1.193
   ```
6. Установка в eMMC: `printf "301\n1\n" | armbian-install -m yes`
7. `poweroff`, вынуть SD, включить — загрузка с eMMC.
8. После переустановки повторить правки: dtb для часов, uEnv, конфиг openvfd,
   `start_service.sh`, часовой пояс, пароль.

Версии стека в trixie (для LAMP):

| Пакет | Версия |
|---|---|
| apache2 | 2.4.71-1~deb13u1 |
| mariadb-server | 1:11.8.9+ds-0+deb13u1 |
| php8.4-cli | 8.4.28-1~deb13u1 |

---

## Файлы репозитория

| Путь | Что это |
|---|---|
| `docs/ИТОГИ_И_КАК_ПОВТОРИТЬ.txt` | Полный отчёт: диагноз, восстановление, часы, обновление |
| `docs/ИНСТРУКЦИЯ.txt` | Прошивка стокового Android из Windows (Burning Tool) |
| `docs/БЭКАП_И_ВОССТАНОВЛЕНИЕ.txt` | Бэкап eMMC и восстановление из него |
| `docs/АНАЛИЗ_FD655_КИТА.md` | Разбор инструкции коллеги (FD655) и применимость к FD628 |
| `scripts/backup_emmc.sh` | Бэкап eMMC (образ на боксе + rsync с докачкой) |
| `scripts/copy_chunks.sh` | Копирование образа кусками по 1 ГБ (устойчиво к обрывам) |
| `scripts/prep_vfd.py` | Генерация dts с узлом `openvfd` из штатного dtb |
| `scripts/fd628_gpio.c` | userspace-битбанг FD628 (эксперимент) |

---

## Релизы (образы и прошивки)

Тег **`v1.0`**: <https://github.com/f1devbin/x96-max-armbian-server/releases/tag/v1.0>

Большие файлы разбиты на части по 400 МБ (так надёжнее через нестабильный канал).

| Что | Файлы | Размер | sha256 |
|---|---|---|---|
| Полный бэкап eMMC (Debian 13.8 + все настройки) | `x96max-emmc-2026-12-14.img.gz.part00` … `.part02` | 1,2 ГБ | `ad0df3a2f524042ba5fd6b12da4b3068a6cf9982275c6f42ccf63fc8e4d820d7` |
| Стоковая прошивка Android (USB Burning Tool) | `aml_upgrade_package.img.part00` … `.part03` | 1,6 ГБ | см. `aml_upgrade_package.img.sha256` |
| Образ Armbian для записи на SD | `armbian-s905x2.img.gz.part00` … `.part02` | 842 МБ | — |

Склеить и проверить:

```sh
cat x96max-emmc-2026-12-14.img.gz.part* > x96max-emmc-2026-12-14.img.gz
gzip -t x96max-emmc-2026-12-14.img.gz
sha256sum x96max-emmc-2026-12-14.img.gz

cat aml_upgrade_package.img.part* > aml_upgrade_package.img
sha256sum aml_upgrade_package.img   # сверить с .sha256
```

Восстановление из бэкапа — см. [Бэкап и восстановление](#бэкап-и-восстановление).

---

## Полезные ссылки

- [ophub/amlogic-s9xxx-armbian](https://github.com/ophub/amlogic-s9xxx-armbian) — сборки Armbian
- [ophub: документация](https://github.com/ophub/amlogic-s9xxx-armbian/tree/main/documents)
- [arthur-liberman/linux_openvfd](https://github.com/arthur-liberman/linux_openvfd) — драйвер дисплея
- [vfd-configurations](https://github.com/arthur-liberman/vfd-configurations) — конфиги панелей
- [Holtek HT1628 / VK1628](https://www.holtek.com/) — даташит (FD628 — клон)
- [pyamlboot](https://github.com/superna9999/pyamlboot) — Amlogic USB-протокол
- [Amlogic USB Burning Tool](https://github.com/ophub/amlogic-s9xxx-armbian/releases) — прошивка из Windows

---

*Документация собрана по реальному восстановлению одного X96 Max 4/32.  
Пароль на устройстве изменён; перед публичным использованием отключите парольный вход по SSH и настройте ключи.*
