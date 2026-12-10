# Contexto técnico para Antigravity (Portátil)

Este documento resume las decisiones técnicas, hallazgos de hardware/software y estado actual del proyecto para continuar el desarrollo en otro equipo conectado a la red WiFi del reloj.

---

## 1. Decisiones críticas de hardware y encoder (`encoder.h`)

* **Pines `GPIO 25` y `GPIO 26` con `INPUT_PULLUP` (y `+` en `3V3`)**:
  * Originalmente el encoder usaba `GPIO 34` y `35`, pero en el ESP32 esos pines son solo entrada y **no tienen resistencias pull-up internas**, provocando lecturas flotantes/ruido masivo cuando faltaba o fallaba el pull-up externo.
  * Al mover `CLK -> GPIO 25` y `DT -> GPIO 26` con `INPUT_PULLUP` y conectar `+` directamente a `3V3`, el estado en reposo quedó limpio (`A=1 B=1 SW=1`).
  * `GPIO 33` queda libre para futuras ampliaciones (por ejemplo, un buzzer).
* **Por qué se usa un decodificador de punto medio a 4 kHz (`esp_timer` cada `250 µs`)**:
  * Se descartó `AiEsp32RotaryEncoder` por oscilaciones en el límite de división entera (`correctionOffset`) y saltos por aceleración en `NumberSelector`.
  * Se descartó el periférico hardware `PCNT` x4 porque las capturas serie demostraron que este módulo KY-040 concreto genera **15–26 conmutaciones de rebote mecánico de varios milisegundos por clic** (muy superior al filtro máximo de ~10–12 µs del PCNT). Ese rebote hacía retroceder el conteo x4 en la segunda mitad del clic y anulaba pasos.
  * La solución estable en `encoder.h` es una máquina de 3 estados (`WAIT_RELEASE` -> `IDLE` -> `SEEN_FIRST`):
    * Exige `0.75 ms` (`3` muestras) estables en `(1,0)` o `(0,1)` para fijar la dirección.
    * Exige `1.0 ms` (`4` muestras) estables en `(0,0)` en el punto medio para emitir `+1` o `-1`.
    * Bloquea rebotes de salida en `WAIT_RELEASE` hasta ver `(1,1)` estable `4 ms` (`16` muestras).
    * Botón `SW` en `GPIO 32` con debounce de `50 ms` y pulsación larga de `700 ms`.
  * **No reemplazar** este decodificador por `AiEsp32RotaryEncoder` ni PCNT salvo que se cambie el encoder físico o se añada filtrado RC hardware.

---

## 2. Red actual, OTA y NVS

* **Red WiFi (2.4 GHz)**: el reloj se conecta a una red WiFi de **2.4 GHz** configurada en `secrets.h` (ignorado por Git), y es accesible desde cualquier equipo en esa misma red local mediante mDNS en **`http://reloj.local`** o por su IP asignada.
* **Limitación de banda**: el **ESP32-WROOM-32 solo soporta WiFi de 2.4 GHz** (no detecta redes exclusivas de 5 GHz).
* **Web OTA**: desde cualquier equipo conectado a la misma red local 2.4 GHz ya se puede compilar y flashear por WiFi sin cable USB ni problemas de puertos COM ocupados:
  * Desde el navegador en `http://reloj.local` (sección *Actualización Firmware (Web OTA)*).
  * O por terminal con `curl -F "update=@output/esp32-max7219-clock.ino.bin" http://reloj.local/update`.
  * Durante la subida OTA, `hookOtaStart()` detiene temporalmente el `esp_timer` del encoder y muestra `"OTA"` en pantalla.
* **Estado conocido de la memoria NVS (`Preferences`, namespace `"clock"`)**:
  * En pruebas anteriores en la placa física quedaron guardadas en NVS claves como `rot_date=1`, `rot_wx=1` y `night_en=1`.
  * Los valores por defecto para placas nuevas en `config.h` ya tienen `showDatePeriodic = false`, `showWeatherPeriodic = false` y `nightModeEnabled = false`. En el reloj actual basta desactivar esas casillas una vez desde `http://reloj.local` -> **Guardar Ajustes**.
  * Si en algún momento se cambia `WIFI_SSID` en `secrets.h` y ya existiera `wifi_ssid` guardado en NVS vía `/api/wifi`, la clave NVS tiene prioridad sobre `secrets.h`.

---

## 3. Estructura de archivos del proyecto

* `esp32-max7219-clock.ino`: máquina de estados de modos (`CLCK`, `DATE`, `TEMP`, `CHRN`, `CTDW`, `POMO`, `TZ`, `BRIT`, `NITE`, `IP`), temporizadores en segundo plano y enlace con el portal web.
* `config.h`: `ClockConfig` y persistencia incremental en `Preferences`.
* `encoder.h`: decodificador a 4 kHz y lectura de botón corta/larga/arranque AP.
* `display_ui.h`: wrapper sobre `MD_Parola` (2 zonas, scroll horizontal, toasts no bloqueantes, invertido de alerta y brillo/apagado nocturno).
* `weather.h`: consulta HTTP ligera a Open-Meteo sin dependencias JSON externas.
* `web_portal.h`: `WebServer` puerto 80, `DNSServer` para portal cautivo AP, `ESPmDNS` (`reloj.local`), API REST y Web OTA (`Update.h`).
* `Font_Data.h`: fuentes `numeric7Seg` (Zona 0, 8×8) y `numeric7Se` (Zona 1, 24×8) ampliadas con `°` (`*`), `!`, `/`, `?`, minúsculas `g`–`z` y letras pequeñas `I`, `N`, `O`, `P`, `R`, `S`.

---

## 4. Mejoras opcionales de hardware pendientes (siguientes pasos)

1. **Buzzer pasivo/activo en `GPIO 33`** (ahora libre): avisos sonoros al terminar `CTDW` o fases de `POMO`, y posible alarma despertador configurada desde la web.
2. **Sensor de luz ambiental (LDR + divisor en pin ADC o BH1750 por I2C)**: ajuste automático real del brillo de la matriz según la iluminación de la sala.
3. **Filtrado RC y desacoplo físico**:
   * Dos condensadores cerámicos de `100 nF` entre `CLK`–`GND` y `DT`–`GND` para suavizar el rebote mecánico del KY-040.
   * Condensador electrolítico de `100–470 µF` en `5V`–`GND` junto a la matriz MAX7219 para evitar caídas de tensión si se sube el brillo al máximo.
   * Mantener el condensador actual de `10 µF` en `EN`–`GND` (negativo a `GND`) para auto-flasheo por USB.
