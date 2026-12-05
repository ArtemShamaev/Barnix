# Сторонние компоненты

Код Barnix распространяется по лицензии MIT (файл `LICENSE`). Ниже — чужие
части, которые лежат в репозитории или попадают в образы. У каждой своя лицензия.

## В репозитории

| Что | Где | Лицензия |
| --- | --- | --- |
| QuickJS (JavaScript в браузере Gouse) | `apps/gouse/vendor/quickjs/` | MIT, `LICENSE` рядом |
| musl 1.2.5 (часть библиотеки C для QuickJS, собирается из архива) | `apps/gouse/vendor/musl-1.2.5.tar.gz` | MIT |
| XZ Embedded (распаковка `.xz` в `brm`) | `apps/xz/` | 0BSD, `COPYING` рядом |
| three.js (пример для браузера) | `apps/gouse/examples/` | MIT, `THREE-LICENSE.txt` |
| Звуки Kenney (Impact, Interface, Digital Audio, Sci-Fi Sounds) | `sounds/` | CC0, см. `sounds/LICENSE.txt` |
| Текстуры NoCubeCraft (уменьшенные текстуры ambientCG, https://ambientcg.com) | `apps/ncc_atlas.bin`, собран `scripts/ncc_atlas.py` | CC0 |
| Корневые сертификаты Mozilla (открытые ключи) | `certs/roots.bin`, собран `scripts/make_roots.py` | MPL 2.0 |
| Драйвер Wi-Fi Intel, написан по Linux iwlwifi (Intel) | `drivers/net/wifi_iwl.c` | GPL-2.0 OR BSD-3-Clause, Barnix берёт BSD-3-Clause |
| Драйвер и таблицы Realtek RTL8821CE, по Linux rtw88 (Realtek) | `drivers/net/wifi_rtw8821ce.*`, `drivers/net/rtw8821c_tables.c`, `scripts/rtw8821c_tables.py` | GPL-2.0 OR BSD-3-Clause, Barnix берёт BSD-3-Clause |

## Берётся с компьютера, где собирают образ

- **Liberation Fonts** (Sans, Serif, Mono): из них `scripts/web_font.py` рисует
  растровый шрифт браузера `apps/gouse/web.bwf`. Лицензия SIL OFL 1.1.
- **Прошивки Wi-Fi** (`scripts/install_firmware.py`, пакет linux-firmware):
  `iwlwifi-so-a0-hr-b0-89.ucode` (Intel, лицензия `LICENCE.iwlwifi_firmware`) и
  `rtw8821c_fw.bin` (Realtek, `LICENCE.rtlwifi_firmware.txt`). Прошивки
  распространяются без изменений вместе с текстом лицензии. Скрипт кладёт файл
  лицензии в `/lib/firmware` рядом с прошивкой (Realtek: `LICENCE.rtw88`) и
  пропускает прошивку, если лицензии на компьютере нет. Если прошивок на
  компьютере нет (например, в CI на Ubuntu), в образ они не попадают.
  Сборка без прошивок: `BARNIX_NO_FIRMWARE=1`.
- **GRUB 2** (`grub-mkrescue`) входит в ISO как загрузчик. GPL-3.0-or-later.
- **Python 3.9.25** (`tools/python/build.sh`, скачивается с python.org, проверяется
  по SHA-256) попадает в систему, если его собрали. Лицензия PSF-2.0.
- **GCC 16.2 и binutils** (`scripts/install_gcc_toolchain.py`) входят только в
  образы с GCC (`barnix-gcc.iso`, `barnix-setup-gcc.iso`), не в релиз.
  GPL-3.0-or-later с исключением для библиотек времени выполнения.
- **JDK** нужен только при сборке (язык Nova, библиотека Java-машины), в образы
  не входит.

## Пакеты Debian и Mesa

Образы Barnix Debian-пакетов не содержат. `brm` скачивает их с deb.debian.org
по запросу пользователя (`sudo brm -S debian/ltris`): bash, fish, Python 3.13,
coreutils, Xorg, SDL, GTK, Mesa (llvmpipe) и другие. Лицензии у них свои, текст
каждой лежит в `/usr/share/doc/ИМЯ/copyright` после установки.

## Не распространяется

- **Minecraft** принадлежит Mojang. `scripts/install_minecraft.py` кладёт в образ
  клиент из локальной установки владельца (`/mc`). Такой образ только для личного
  использования, публиковать его нельзя. Образы для публикации собирайте с `BARNIX_NO_MINECRAFT=1`
  или в CI (там клиента нет).
