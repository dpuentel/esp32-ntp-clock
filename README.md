# ESP32 MAX7219 NTP Clock

Reloj inteligente basado en **ESP32-WROOM-32** con matriz LED **32×8 (MAX7219 FC-16 4-en-1)**, control mediante **encoder rotativo KY-040**, sincronización **NTP con DST automático**, **clima Open-Meteo**, **modo noche**, **portal web**, **portal cautivo AP** y **actualización Web OTA**.

---

## Modos disponibles

| Modo | Etiqueta | Descripción |
| :--- | :---: | :--- |
| Reloj | `CLCK` | Hora `HH:MM:SS` sincronizada al segundo real, con alternancia opcional de fecha (`:30`) y temperatura (`:45`). |
| Fecha | `DATE` | Muestra `DD.MM` en Zona 1 y año `YY` en Zona 0. |
| Temperatura | `TEMP` | Temperatura exterior en `°C` (Open-Meteo). Pulsación corta fuerza refresco. |
| Cronómetro | `CHRN` | `MM:SS` + centésimas (`00`–`99` o `||` en pausa). Sigue corriendo en segundo plano al volver al reloj. |
| Cuenta atrás | `CTDW` | Ajuste en pasos de `30 s` (< 5 min) y `1 min` (5–99 min). Guarda última duración en NVS, corre en segundo plano y alerta invirtiendo la pantalla (`DONE` / `00:00`). |
| Pomodoro | `POMO` | Ciclos de trabajo `25:00` (`P1`–`P4`), descanso corto `05:00` (`R1`–`R3`) y descanso largo `15:00` (`R4`). Corre en segundo plano con alerta invertida (`WORK` / `REST`). |
| Zona horaria | ` TZ ` | `AUTO` (`CET-1CEST,M3.5.0,M10.5.0/3`, cambio invierno/verano automático) o offset manual `-12.0` a `+14.0` en pasos de `0.5`. |
| Brillo | `BRIT` | Intensidad `00`–`15` con vista previa en vivo y guardado en NVS. |
| Modo Noche | `NITE` | Activación rápida `ON` / `OFF` (horario, brillo nocturno y apagado configurables en la web). |
| Dirección IP | ` IP ` | Muestra en scroll la IP asignada y `RELOJ.LOCAL`. |

---

## Hardware y pinout actual

* **Placa**: AZ-Delivery ESP32-WROOM-32 DevKitC (38 pines) — [foto](docs/hardware/esp32-devkitc.jpg)
* **Display**: Matriz LED 4-en-1 MAX7219 (`FC16_HW`, 32×8 px, SPI hardware VSPI) — [foto](docs/hardware/max7219-matrix-back.jpg)
* **Control**: Encoder rotativo KY-040 con pulsador — [foto](docs/hardware/rotary-encoder-ky040.jpg)
* **Condensador**: Electrolítico `10 µF / 25 V` en `EN`–`GND` (negativo a `GND`) para auto-flasheo — [foto](docs/hardware/capacitor-10uf.jpg)

| Componente | Pin módulo | Pin ESP32 | Notas |
| :--- | :---: | :---: | :--- |
| MAX7219 | `DIN` | `GPIO 23` | VSPI MOSI |
| MAX7219 | `CS` | `GPIO 5` | VSPI SS |
| MAX7219 | `CLK` | `GPIO 18` | VSPI SCK |
| MAX7219 | `VCC` / `GND` | `5V` / `GND` | Alimentación matriz |
| KY-040 | `CLK` (A) | `GPIO 25` | `INPUT_PULLUP` interno |
| KY-040 | `DT` (B) | `GPIO 26` | `INPUT_PULLUP` interno |
| KY-040 | `SW` (Botón) | `GPIO 32` | `INPUT_PULLUP` interno |
| KY-040 | `+` / `GND` | `3V3` / `GND` | `GPIO 33` libre |

---

## Controles del encoder

* **Desde `CLCK`**: girar o pulsación corta abre el menú (vuelve solo tras 6 s de inactividad).
* **En menú**: girar recorre opciones; pulsación corta entra al modo; pulsación larga (`>= 700 ms`) vuelve al reloj.
* **Dentro de un modo**:
  * Pulsación corta confirma, inicia/pausa o cambia de fase (en `POMO` / `CTDW` / `CHRN`).
  * Pulsación larga vuelve a `CLCK` (dejando `CHRN`, `CTDW` y `POMO` corriendo en segundo plano, o cancelando edición en `TZ`/`BRIT`/`NITE`).
  * Mantener pulsado el botón **durante el arranque** fuerza el portal cautivo AP (`ESP32-Clock-Setup`, `192.168.4.1`).

---

## Interfaz Web, API REST y Web OTA

Cuando el reloj está conectado al WiFi, sirve en puerto `80` (accesible por su IP o por `http://reloj.local`):

* `GET /` — Panel web local (reloj en vivo, modos, cronómetro, cuenta atrás, Pomodoro, mensajes en scroll, modo noche, clima Open-Meteo, WiFi y Web OTA).
* `GET /api/status` — Estado y configuración en JSON.
* `POST /api/config` — Actualiza y persiste ajustes en NVS (`form-urlencoded`).
* `POST /api/action` — Ejecuta acciones remotas (`mode`, `chrono_toggle`, `chrono_reset`, `countdown_start`, `countdown_toggle`, `pomo_start`, `pomo_toggle`, `weather_refresh`, `reboot`).
* `POST /api/message` — Envía texto en scroll a la matriz (`text`, `repeats`).
* `POST /api/wifi` — Guarda nuevo SSID/contraseña en NVS y reinicia.
* `POST /update` — Subida de firmware compilado `.bin` por **Web OTA**.

### Subir actualización por Web OTA desde terminal
Tras compilar en `./output`:

```bash
curl -F "update=@output/esp32-max7219-clock.ino.bin" http://reloj.local/update
```

*(También puede subirse directamente el archivo `.bin` desde la pestaña **Web OTA** en `http://reloj.local`).*

---

## Dependencias y compilación

* **Core Arduino**: `esp32:esp32` (probado con `3.3.12`, placa `esp32:esp32:esp32`).
* **Librerías Arduino externas**: `MD_Parola` y `MD_MAX72XX` (el resto de librerías son parte del core ESP32).

### Configuración inicial
Copia `secrets.example.h` a `secrets.h` y rellena tus credenciales WiFi (`secrets.h` está ignorado en `.gitignore`):

```cpp
#pragma once

static constexpr const char *WIFI_SSID = "TU_SSID";
static constexpr const char *WIFI_PASSWORD = "TU_PASSWORD";
static constexpr const char *WIFI_FALLBACK_SSID = "";
static constexpr const char *WIFI_FALLBACK_PASSWORD = "";
```

### Compilar con `arduino-cli`

```bash
arduino-cli compile --fqbn esp32:esp32:esp32 --output-dir ./output --warnings default .
```
