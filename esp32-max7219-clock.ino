#include <WiFi.h>
#include <time.h>
#include <math.h>
#include "config.h"
#include "encoder.h"
#include "display_ui.h"
#include "weather.h"
#include "web_portal.h"

constexpr uint32_t WIFI_PRIMARY_TIMEOUT_MS = 10000;
constexpr uint32_t WIFI_FALLBACK_TIMEOUT_MS = 12000;
constexpr uint32_t NTP_BOOT_WAIT_MS = 4000;
constexpr uint32_t WEATHER_REFRESH_INTERVAL_MS = 20UL * 60UL * 1000UL;
constexpr uint32_t WEATHER_RETRY_INTERVAL_MS = 60UL * 1000UL;
constexpr uint32_t MENU_TIMEOUT_MS = 6000;
constexpr uint32_t NIGHT_WAKE_MS = 15000;

enum MenuOption : uint8_t
{
  MENU_CLOCK = 0,
  MENU_DATE,
  MENU_WEATHER,
  MENU_CHRONO,
  MENU_COUNTDOWN,
  MENU_POMODORO,
  MENU_TIMEZONE,
  MENU_BRIGHTNESS,
  MENU_NIGHT,
  MENU_IP,
  MENU_COUNT
};

const char *MENU_LABELS[MENU_COUNT] = {
  "CLCK",
  "DATE",
  "TEMP",
  "CHRN",
  "CTDW",
  "POMO",
  " TZ ",
  "BRIT",
  "NITE",
  " IP "
};

enum AppMode : uint8_t
{
  MODE_CLOCK = 0,
  MODE_MENU,
  MODE_DATE,
  MODE_WEATHER,
  MODE_CHRONO,
  MODE_COUNTDOWN,
  MODE_POMODORO,
  MODE_SET_TIMEZONE,
  MODE_SET_BRIGHTNESS,
  MODE_SET_NIGHT,
  MODE_SHOW_IP
};

enum CountdownState : uint8_t
{
  CD_SETUP = 0,
  CD_RUNNING,
  CD_PAUSED,
  CD_FINISHED
};

enum PomoPhase : uint8_t
{
  POMO_IDLE = 0,
  POMO_WORK,
  POMO_BREAK,
  POMO_PHASE_DONE
};

// Global app state
ClockConfig cfg;
WeatherState weather;
bool apMode = false;
bool timeSynced = false;
bool otaInProgress = false;

AppMode currentMode = MODE_CLOCK;
uint8_t menuIndex = MENU_CLOCK;
uint32_t lastMenuActivityMs = 0;

// Clock tick state
uint32_t lastClockPollMs = 0;
int lastShownSec = -1;
bool colonVisible = true;
uint32_t lastOfflineBlinkMs = 0;

// Night mode state
uint32_t nightWakeUntilMs = 0;

// Chronometer state (runs in background)
bool chronoRunning = false;
uint32_t chronoAccumulatedMs = 0;
uint32_t chronoStartMs = 0;
uint32_t lastChronoRenderMs = 0;

// Countdown state (runs in background)
CountdownState cdState = CD_SETUP;
uint32_t cdRemainingMs = 300000UL;
uint32_t cdEndMs = 0;
uint32_t lastCdRenderMs = 0;
bool cdFinishedBlink = false;

// Pomodoro state (runs in background)
PomoPhase pomoPhase = POMO_IDLE;
PomoPhase pomoNextPhase = POMO_WORK;
uint8_t pomoCycle = 1; // 1..4
bool pomoPaused = false;
uint32_t pomoRemainingMs = 25UL * 60UL * 1000UL;
uint32_t pomoEndMs = 0;
uint32_t lastPomoRenderMs = 0;
bool pomoDoneBlink = false;

// Mode editing scratch values
int8_t editTzIndex = -25; // -25 = AUTO, -24..+28 = -12.0..+14.0
uint8_t previousBrightness = 2;
bool editNightEnabled = false;

const char *getModeName(AppMode mode)
{
  switch (mode)
  {
    case MODE_CLOCK:          return "CLCK";
    case MODE_MENU:           return "MENU";
    case MODE_DATE:           return "DATE";
    case MODE_WEATHER:        return "TEMP";
    case MODE_CHRONO:         return "CHRN";
    case MODE_COUNTDOWN:      return "CTDW";
    case MODE_POMODORO:       return "POMO";
    case MODE_SET_TIMEZONE:   return "TZ";
    case MODE_SET_BRIGHTNESS: return "BRIT";
    case MODE_SET_NIGHT:      return "NITE";
    case MODE_SHOW_IP:        return "IP";
  }
  return "CLCK";
}

void wakeDisplayTemporary()
{
  nightWakeUntilMs = millis() + NIGHT_WAKE_MS;
}

bool isAnyAlertActive()
{
  return (cdState == CD_FINISHED) || (pomoPhase == POMO_PHASE_DONE);
}

void updateNightBrightness(int currentHour)
{
  uint32_t now = millis();
  bool wakeActive = static_cast<int32_t>(nightWakeUntilMs - now) > 0;
  bool keepAwake = wakeActive ||
                   isAnyAlertActive() ||
                   displayIsScrollActive() ||
                   displayIsToastActive() ||
                   (currentMode != MODE_CLOCK);

  bool nightWindow = cfg.nightModeEnabled &&
                     (currentHour >= 0) &&
                     isNightTime(static_cast<uint8_t>(currentHour), cfg.nightStartHour, cfg.nightEndHour);

  if (nightWindow && !keepAwake)
  {
    displayApplyBrightness(cfg.nightBrightness, cfg.nightShutdown);
  }
  else
  {
    uint8_t activeBr = (nightWindow && wakeActive && cfg.brightness == 0) ? 1 : cfg.brightness;
    displayApplyBrightness(activeBr, false);
  }
}

void applyTimezoneAndNtp()
{
  if (cfg.tzAuto)
  {
    configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.nist.gov");
  }
  else
  {
    long gmtOffsetSec = lroundf((cfg.tzHalfHours * 0.5f) * 3600.0f);
    configTime(gmtOffsetSec, 0, "pool.ntp.org", "time.nist.gov");
  }
}

void renderClockView(bool force = false)
{
  struct tm timeinfo;
  char bigBuf[10];
  char smallBuf[5];

  if (getLocalTime(&timeinfo, 0))
  {
    timeSynced = true;
    updateNightBrightness(timeinfo.tm_hour);

    if (cfg.showDatePeriodic && timeinfo.tm_sec >= 30 && timeinfo.tm_sec <= 32)
    {
      snprintf(bigBuf, sizeof(bigBuf), "%02d.%02d", timeinfo.tm_mday, timeinfo.tm_mon + 1);
      snprintf(smallBuf, sizeof(smallBuf), "%02d", (timeinfo.tm_year + 1900) % 100);
      displayPrint(bigBuf, smallBuf, force);
      return;
    }

    if (cfg.showWeatherPeriodic && weather.valid && timeinfo.tm_sec >= 45 && timeinfo.tm_sec <= 47)
    {
      snprintf(bigBuf, sizeof(bigBuf), "%.1f", normalizeTempC(weather.tempC));
      displayPrint(bigBuf, "*C", force);
      return;
    }

    snprintf(bigBuf, sizeof(bigBuf), "%02d%c%02d",
             timeinfo.tm_hour, colonVisible ? ':' : ' ', timeinfo.tm_min);
    snprintf(smallBuf, sizeof(smallBuf), "%02d", timeinfo.tm_sec);
    displayPrint(bigBuf, smallBuf, force);
  }
  else
  {
    timeSynced = false;
    updateNightBrightness(-1);
    snprintf(bigBuf, sizeof(bigBuf), "--%c--", colonVisible ? ':' : ' ');
    displayPrint(bigBuf, "--", force);
  }
}

void renderDateView(bool force = false)
{
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 0))
  {
    char bigBuf[10];
    char smallBuf[5];
    snprintf(bigBuf, sizeof(bigBuf), "%02d.%02d", timeinfo.tm_mday, timeinfo.tm_mon + 1);
    snprintf(smallBuf, sizeof(smallBuf), "%02d", (timeinfo.tm_year + 1900) % 100);
    displayPrint(bigBuf, smallBuf, force);
  }
  else
  {
    displayPrint("--.--", "--", force);
  }
}

void renderWeatherView(bool force = false)
{
  if (weather.valid)
  {
    char bigBuf[10];
    snprintf(bigBuf, sizeof(bigBuf), "%.1f", normalizeTempC(weather.tempC));
    displayPrint(bigBuf, "*C", force);
  }
  else
  {
    displayPrint("--.-", "*C", force);
  }
}

void renderChronoView(bool force = false)
{
  uint32_t elapsed = chronoRunning ? (chronoAccumulatedMs + (millis() - chronoStartMs)) : chronoAccumulatedMs;
  uint32_t totalSec = elapsed / 1000;
  uint32_t mins = (totalSec / 60) % 100;
  uint32_t secs = totalSec % 60;
  uint32_t centis = (elapsed % 1000) / 10;

  char bigBuf[10];
  char smallBuf[5];
  snprintf(bigBuf, sizeof(bigBuf), "%02lu:%02lu",
           static_cast<unsigned long>(mins),
           static_cast<unsigned long>(secs));
  if (chronoRunning)
  {
    snprintf(smallBuf, sizeof(smallBuf), "%02lu", static_cast<unsigned long>(centis));
  }
  else
  {
    strlcpy(smallBuf, (elapsed == 0) ? "00" : "||", sizeof(smallBuf));
  }
  displayPrint(bigBuf, smallBuf, force);
}

uint32_t getCountdownRemainingMs(uint32_t now)
{
  if (cdState != CD_RUNNING)
  {
    return cdRemainingMs;
  }
  int32_t diff = static_cast<int32_t>(cdEndMs - now);
  return (diff > 0) ? static_cast<uint32_t>(diff) : 0;
}

void renderCountdownView(bool force = false)
{
  char bigBuf[10];
  char smallBuf[5] = "";
  uint32_t now = millis();

  switch (cdState)
  {
    case CD_SETUP:
    {
      uint16_t mins = cfg.countdownSeconds / 60;
      uint16_t secs = cfg.countdownSeconds % 60;
      snprintf(bigBuf, sizeof(bigBuf), "%02u:%02u", mins, secs);
      break;
    }

    case CD_RUNNING:
    case CD_PAUSED:
    {
      uint32_t remMs = getCountdownRemainingMs(now);
      uint32_t totalSec = (remMs + 999) / 1000;
      uint32_t mins = totalSec / 60;
      uint32_t secs = totalSec % 60;
      snprintf(bigBuf, sizeof(bigBuf), "%02lu:%02lu",
               static_cast<unsigned long>(mins),
               static_cast<unsigned long>(secs));
      if (cdState == CD_PAUSED)
      {
        strlcpy(smallBuf, "||", sizeof(smallBuf));
      }
      break;
    }

    case CD_FINISHED:
      strlcpy(bigBuf, cdFinishedBlink ? "DONE" : "00:00", sizeof(bigBuf));
      break;
  }

  displayPrint(bigBuf, smallBuf, force);
}

uint32_t getPomoRemainingMs(uint32_t now)
{
  if ((pomoPhase != POMO_WORK && pomoPhase != POMO_BREAK) || pomoPaused)
  {
    return pomoRemainingMs;
  }
  int32_t diff = static_cast<int32_t>(pomoEndMs - now);
  return (diff > 0) ? static_cast<uint32_t>(diff) : 0;
}

void renderPomodoroView(bool force = false)
{
  char bigBuf[10];
  char smallBuf[5];
  uint32_t now = millis();

  if (pomoPhase == POMO_IDLE)
  {
    displayPrint("25:00", "P1", force);
    return;
  }

  if (pomoPhase == POMO_PHASE_DONE)
  {
    const char *label = (pomoNextPhase == POMO_BREAK) ? "REST" : "WORK";
    strlcpy(bigBuf, pomoDoneBlink ? label : "00:00", sizeof(bigBuf));
    snprintf(smallBuf, sizeof(smallBuf), "%c%u",
             (pomoNextPhase == POMO_BREAK) ? 'R' : 'P',
             pomoCycle);
    displayPrint(bigBuf, smallBuf, force);
    return;
  }

  uint32_t remMs = getPomoRemainingMs(now);
  uint32_t totalSec = (remMs + 999) / 1000;
  uint32_t mins = totalSec / 60;
  uint32_t secs = totalSec % 60;
  snprintf(bigBuf, sizeof(bigBuf), "%02lu:%02lu",
           static_cast<unsigned long>(mins),
           static_cast<unsigned long>(secs));

  if (pomoPaused)
  {
    strlcpy(smallBuf, "||", sizeof(smallBuf));
  }
  else
  {
    snprintf(smallBuf, sizeof(smallBuf), "%c%u",
             (pomoPhase == POMO_WORK) ? 'P' : 'R',
             pomoCycle);
  }
  displayPrint(bigBuf, smallBuf, force);
}

void renderTimezoneView(int8_t tzIdx, bool force = false)
{
  if (tzIdx <= -25)
  {
    displayPrint("AUTO", "TZ", force);
  }
  else
  {
    char tzBuf[10];
    snprintf(tzBuf, sizeof(tzBuf), "%+.1f", tzIdx * 0.5f);
    displayPrint(tzBuf, "TZ", force);
  }
}

void renderBrightnessView(uint8_t br, bool force = false)
{
  char smallBuf[5];
  snprintf(smallBuf, sizeof(smallBuf), "%02u", br);
  displayPrint("BRIT", smallBuf, force);
}

void renderNightView(bool enabled, bool force = false)
{
  displayPrint(enabled ? "ON" : "OFF", "NT", force);
}

void renderActiveModeView(bool force = false)
{
  switch (currentMode)
  {
    case MODE_CLOCK:          renderClockView(force); break;
    case MODE_MENU:           displayPrint(MENU_LABELS[menuIndex], "", force); break;
    case MODE_DATE:           renderDateView(force); break;
    case MODE_WEATHER:        renderWeatherView(force); break;
    case MODE_CHRONO:         renderChronoView(force); break;
    case MODE_COUNTDOWN:      renderCountdownView(force); break;
    case MODE_POMODORO:       renderPomodoroView(force); break;
    case MODE_SET_TIMEZONE:   renderTimezoneView(editTzIndex, force); break;
    case MODE_SET_BRIGHTNESS: renderBrightnessView(cfg.brightness, force); break;
    case MODE_SET_NIGHT:      renderNightView(editNightEnabled, force); break;
    case MODE_SHOW_IP:        break;
  }
}

void enterMode(AppMode newMode)
{
  if (currentMode == MODE_COUNTDOWN && cdState == CD_FINISHED)
  {
    displaySetAlertInvert(false);
  }
  if (currentMode == MODE_POMODORO && pomoPhase == POMO_PHASE_DONE)
  {
    displaySetAlertInvert(false);
  }

  currentMode = newMode;
  clearEncoderDelta();
  displayClearToast();
  wakeDisplayTemporary();
  Serial.printf("[i] Mode -> %s\n", getModeName(newMode));

  switch (newMode)
  {
    case MODE_CLOCK:
      lastShownSec = -1;
      lastClockPollMs = 0;
      renderClockView(true);
      break;

    case MODE_MENU:
      menuIndex = MENU_CLOCK;
      lastMenuActivityMs = millis();
      displayPrint(MENU_LABELS[menuIndex], "", true);
      break;

    case MODE_DATE:
      renderDateView(true);
      break;

    case MODE_WEATHER:
      renderWeatherView(true);
      break;

    case MODE_CHRONO:
      lastChronoRenderMs = 0;
      renderChronoView(true);
      break;

    case MODE_COUNTDOWN:
      lastCdRenderMs = 0;
      if (cdState == CD_FINISHED)
      {
        displaySetAlertInvert(cdFinishedBlink);
      }
      renderCountdownView(true);
      break;

    case MODE_POMODORO:
      lastPomoRenderMs = 0;
      if (pomoPhase == POMO_PHASE_DONE)
      {
        displaySetAlertInvert(pomoDoneBlink);
      }
      renderPomodoroView(true);
      break;

    case MODE_SET_TIMEZONE:
      editTzIndex = cfg.tzAuto ? -25 : cfg.tzHalfHours;
      renderTimezoneView(editTzIndex, true);
      break;

    case MODE_SET_BRIGHTNESS:
      previousBrightness = cfg.brightness;
      renderBrightnessView(cfg.brightness, true);
      break;

    case MODE_SET_NIGHT:
      editNightEnabled = cfg.nightModeEnabled;
      renderNightView(editNightEnabled, true);
      break;

    case MODE_SHOW_IP:
    {
      char ipMsg[64];
      String ipStr = apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
      if (apMode)
      {
        snprintf(ipMsg, sizeof(ipMsg), "AP %s", ipStr.c_str());
      }
      else
      {
        snprintf(ipMsg, sizeof(ipMsg), "%s  RELOJ.LOCAL", ipStr.c_str());
      }
      displayScroll(ipMsg, "IP", 45, 2);
      break;
    }
  }
}

void startPomodoroWork(uint8_t cycle)
{
  pomoCycle = cycle;
  pomoPhase = POMO_WORK;
  pomoPaused = false;
  pomoRemainingMs = 25UL * 60UL * 1000UL;
  pomoEndMs = millis() + pomoRemainingMs;
  lastPomoRenderMs = 0;
}

void startPomodoroBreak(uint8_t cycle)
{
  pomoCycle = cycle;
  pomoPhase = POMO_BREAK;
  pomoPaused = false;
  uint32_t breakMins = (cycle >= 4) ? 15UL : 5UL;
  pomoRemainingMs = breakMins * 60UL * 1000UL;
  pomoEndMs = millis() + pomoRemainingMs;
  lastPomoRenderMs = 0;
}

void handleEncoderRotation()
{
  int32_t delta = consumeEncoderDelta();
  if (delta == 0)
  {
    return;
  }

  Serial.printf("[i] Enc delta=%ld\n", static_cast<long>(delta));
  wakeDisplayTemporary();
  if (displayIsToastActive())
  {
    displayClearToast();
  }
  if (displayIsScrollActive())
  {
    displayPrint("", "", true);
    if (currentMode == MODE_SHOW_IP)
    {
      enterMode(MODE_CLOCK);
      return;
    }
    renderActiveModeView(true);
    return;
  }

  switch (currentMode)
  {
    case MODE_CLOCK:
    {
      currentMode = MODE_MENU;
      int32_t nextIdx = (static_cast<int32_t>(MENU_CLOCK) + (delta % MENU_COUNT) + MENU_COUNT) % MENU_COUNT;
      menuIndex = static_cast<uint8_t>(nextIdx);
      lastMenuActivityMs = millis();
      displayPrint(MENU_LABELS[menuIndex], "", true);
      break;
    }

    case MODE_MENU:
    {
      lastMenuActivityMs = millis();
      int32_t nextIdx = (static_cast<int32_t>(menuIndex) + (delta % MENU_COUNT) + MENU_COUNT) % MENU_COUNT;
      menuIndex = static_cast<uint8_t>(nextIdx);
      displayPrint(MENU_LABELS[menuIndex], "", true);
      break;
    }

    case MODE_DATE:
    case MODE_WEATHER:
      enterMode(MODE_CLOCK);
      break;

    case MODE_CHRONO:
      if (!chronoRunning && chronoAccumulatedMs > 0)
      {
        chronoAccumulatedMs = 0;
        renderChronoView(true);
      }
      break;

    case MODE_COUNTDOWN:
      if (cdState == CD_SETUP)
      {
        int32_t secs = static_cast<int32_t>(cfg.countdownSeconds);
        int32_t step = (secs < 300 || (secs == 300 && delta < 0)) ? 30 : 60;
        secs = clampInt32(secs + (delta * step), 30, 5940);
        cfg.countdownSeconds = static_cast<uint16_t>(secs);
        renderCountdownView(true);
      }
      else if (cdState == CD_PAUSED)
      {
        cdState = CD_SETUP;
        renderCountdownView(true);
      }
      else if (cdState == CD_FINISHED)
      {
        displaySetAlertInvert(false);
        cdState = CD_SETUP;
        renderCountdownView(true);
      }
      break;

    case MODE_POMODORO:
      if (pomoPhase == POMO_IDLE || pomoPaused)
      {
        pomoPhase = POMO_IDLE;
        pomoCycle = 1;
        pomoPaused = false;
        renderPomodoroView(true);
      }
      break;

    case MODE_SET_TIMEZONE:
    {
      constexpr int32_t TZ_MIN = -25;
      constexpr int32_t TZ_MAX = 28;
      constexpr int32_t TZ_SPAN = TZ_MAX - TZ_MIN + 1;
      int32_t offset = static_cast<int32_t>(editTzIndex) - TZ_MIN;
      offset = ((offset + (delta % TZ_SPAN)) + TZ_SPAN) % TZ_SPAN;
      editTzIndex = static_cast<int8_t>(TZ_MIN + offset);
      renderTimezoneView(editTzIndex, true);
      break;
    }

    case MODE_SET_BRIGHTNESS:
      cfg.brightness = static_cast<uint8_t>(clampInt32(static_cast<int32_t>(cfg.brightness) + delta, 0, 15));
      displayApplyBrightness(cfg.brightness, false);
      renderBrightnessView(cfg.brightness, true);
      break;

    case MODE_SET_NIGHT:
      if ((delta & 1) != 0)
      {
        editNightEnabled = !editNightEnabled;
      }
      renderNightView(editNightEnabled, true);
      break;

    case MODE_SHOW_IP:
      enterMode(MODE_CLOCK);
      break;
  }
}

void handleButtonEvent(ButtonEvent event)
{
  if (event == BTN_NONE)
  {
    return;
  }

  Serial.printf("[i] Btn event=%u\n", static_cast<unsigned>(event));
  wakeDisplayTemporary();
  if (displayIsToastActive())
  {
    displayClearToast();
  }
  if (displayIsScrollActive())
  {
    displayPrint("", "", true);
    if (currentMode == MODE_SHOW_IP)
    {
      enterMode(MODE_CLOCK);
      return;
    }
    renderActiveModeView(true);
    return;
  }

  if (event == BTN_LONG_PRESS && currentMode != MODE_CLOCK)
  {
    if (currentMode == MODE_SET_BRIGHTNESS)
    {
      cfg.brightness = previousBrightness;
      displayApplyBrightness(cfg.brightness, false);
    }
    if (cdState == CD_FINISHED)
    {
      displaySetAlertInvert(false);
      cdState = CD_SETUP;
    }
    if (pomoPhase == POMO_PHASE_DONE)
    {
      displaySetAlertInvert(false);
      pomoPhase = POMO_IDLE;
    }
    enterMode(MODE_CLOCK);
    return;
  }

  if (event != BTN_SHORT_PRESS)
  {
    return;
  }

  switch (currentMode)
  {
    case MODE_CLOCK:
      enterMode(MODE_MENU);
      break;

    case MODE_MENU:
      switch (static_cast<MenuOption>(menuIndex))
      {
        case MENU_CLOCK:      enterMode(MODE_CLOCK); break;
        case MENU_DATE:       enterMode(MODE_DATE); break;
        case MENU_WEATHER:    enterMode(MODE_WEATHER); break;
        case MENU_CHRONO:     enterMode(MODE_CHRONO); break;
        case MENU_COUNTDOWN:  enterMode(MODE_COUNTDOWN); break;
        case MENU_POMODORO:   enterMode(MODE_POMODORO); break;
        case MENU_TIMEZONE:   enterMode(MODE_SET_TIMEZONE); break;
        case MENU_BRIGHTNESS: enterMode(MODE_SET_BRIGHTNESS); break;
        case MENU_NIGHT:      enterMode(MODE_SET_NIGHT); break;
        case MENU_IP:         enterMode(MODE_SHOW_IP); break;
        default:              enterMode(MODE_CLOCK); break;
      }
      break;

    case MODE_DATE:
      enterMode(MODE_CLOCK);
      break;

    case MODE_WEATHER:
      if (!apMode && cfg.weatherEnabled)
      {
        displayPrint("SYNC", "*C", true);
        fetchWeather(cfg.weatherLat, cfg.weatherLon, weather);
        renderWeatherView(true);
      }
      else
      {
        enterMode(MODE_CLOCK);
      }
      break;

    case MODE_CHRONO:
      if (chronoRunning)
      {
        chronoAccumulatedMs += millis() - chronoStartMs;
        chronoRunning = false;
        renderChronoView(true);
      }
      else
      {
        chronoStartMs = millis();
        chronoRunning = true;
        lastChronoRenderMs = 0;
        renderChronoView(true);
      }
      break;

    case MODE_COUNTDOWN:
      switch (cdState)
      {
        case CD_SETUP:
          saveConfig(cfg);
          cdRemainingMs = static_cast<uint32_t>(cfg.countdownSeconds) * 1000UL;
          cdEndMs = millis() + cdRemainingMs;
          cdState = CD_RUNNING;
          lastCdRenderMs = 0;
          renderCountdownView(true);
          break;

        case CD_RUNNING:
          cdRemainingMs = getCountdownRemainingMs(millis());
          cdState = CD_PAUSED;
          renderCountdownView(true);
          break;

        case CD_PAUSED:
          cdEndMs = millis() + cdRemainingMs;
          cdState = CD_RUNNING;
          lastCdRenderMs = 0;
          renderCountdownView(true);
          break;

        case CD_FINISHED:
          displaySetAlertInvert(false);
          cdState = CD_SETUP;
          renderCountdownView(true);
          break;
      }
      break;

    case MODE_POMODORO:
      switch (pomoPhase)
      {
        case POMO_IDLE:
          startPomodoroWork(1);
          renderPomodoroView(true);
          break;

        case POMO_WORK:
        case POMO_BREAK:
          if (pomoPaused)
          {
            pomoEndMs = millis() + pomoRemainingMs;
            pomoPaused = false;
          }
          else
          {
            pomoRemainingMs = getPomoRemainingMs(millis());
            pomoPaused = true;
          }
          lastPomoRenderMs = 0;
          renderPomodoroView(true);
          break;

        case POMO_PHASE_DONE:
          displaySetAlertInvert(false);
          if (pomoNextPhase == POMO_BREAK)
          {
            startPomodoroBreak(pomoCycle);
          }
          else
          {
            uint8_t nextCycle = (pomoCycle >= 4) ? 1 : (pomoCycle + 1);
            startPomodoroWork(nextCycle);
          }
          renderPomodoroView(true);
          break;
      }
      break;

    case MODE_SET_TIMEZONE:
      if (editTzIndex <= -25)
      {
        cfg.tzAuto = true;
      }
      else
      {
        cfg.tzAuto = false;
        cfg.tzHalfHours = editTzIndex;
      }
      saveConfig(cfg);
      applyTimezoneAndNtp();
      enterMode(MODE_CLOCK);
      displayToast("OK", "TZ", 650);
      break;

    case MODE_SET_BRIGHTNESS:
      saveConfig(cfg);
      enterMode(MODE_CLOCK);
      displayToast("OK", "BR", 650);
      break;

    case MODE_SET_NIGHT:
      cfg.nightModeEnabled = editNightEnabled;
      saveConfig(cfg);
      enterMode(MODE_CLOCK);
      displayToast("OK", cfg.nightModeEnabled ? "ON" : "OF", 650);
      break;

    case MODE_SHOW_IP:
      enterMode(MODE_CLOCK);
      break;
  }
}

void updateBackgroundTimers(uint32_t now)
{
  if (cdState == CD_RUNNING && static_cast<int32_t>(cdEndMs - now) <= 0)
  {
    cdRemainingMs = 0;
    cdState = CD_FINISHED;
    cdFinishedBlink = true;
    lastCdRenderMs = now;
    wakeDisplayTemporary();
    displayClearToast();
    currentMode = MODE_COUNTDOWN;
    displaySetAlertInvert(true);
    renderCountdownView(true);
    return;
  }

  if ((pomoPhase == POMO_WORK || pomoPhase == POMO_BREAK) &&
      !pomoPaused &&
      static_cast<int32_t>(pomoEndMs - now) <= 0)
  {
    pomoRemainingMs = 0;
    pomoNextPhase = (pomoPhase == POMO_WORK) ? POMO_BREAK : POMO_WORK;
    pomoPhase = POMO_PHASE_DONE;
    pomoDoneBlink = true;
    lastPomoRenderMs = now;
    wakeDisplayTemporary();
    displayClearToast();
    currentMode = MODE_POMODORO;
    displaySetAlertInvert(true);
    renderPomodoroView(true);
  }
}

void updateActiveMode(uint32_t now)
{
  if (displayIsScrollActive())
  {
    if (displayTickAnimation())
    {
      if (currentMode == MODE_SHOW_IP)
      {
        enterMode(MODE_CLOCK);
      }
      else
      {
        renderActiveModeView(true);
      }
    }
    return;
  }

  if (displayIsToastActive())
  {
    return;
  }

  switch (currentMode)
  {
    case MODE_CLOCK:
      if ((now - lastClockPollMs) >= 100)
      {
        lastClockPollMs = now;
        struct tm timeinfo;
        if (getLocalTime(&timeinfo, 0))
        {
          if (timeinfo.tm_sec != lastShownSec)
          {
            lastShownSec = timeinfo.tm_sec;
            colonVisible = (timeinfo.tm_sec % 2) == 0;
            renderClockView();
          }
        }
        else if ((now - lastOfflineBlinkMs) >= 1000)
        {
          lastOfflineBlinkMs = now;
          colonVisible = !colonVisible;
          renderClockView();
        }
      }

      if (!apMode &&
          cfg.weatherEnabled &&
          WiFi.status() == WL_CONNECTED &&
          (now - weather.lastAttemptMs) >= (weather.valid ? WEATHER_REFRESH_INTERVAL_MS : WEATHER_RETRY_INTERVAL_MS) &&
          lastShownSec != 44 && lastShownSec != 45 && lastShownSec != 46)
      {
        fetchWeather(cfg.weatherLat, cfg.weatherLon, weather);
      }
      break;

    case MODE_MENU:
      if ((now - lastMenuActivityMs) >= MENU_TIMEOUT_MS)
      {
        enterMode(MODE_CLOCK);
      }
      break;

    case MODE_CHRONO:
      if (chronoRunning && (now - lastChronoRenderMs) >= 100)
      {
        lastChronoRenderMs = now;
        renderChronoView();
      }
      break;

    case MODE_COUNTDOWN:
      if (cdState == CD_RUNNING && (now - lastCdRenderMs) >= 200)
      {
        lastCdRenderMs = now;
        renderCountdownView();
      }
      else if (cdState == CD_FINISHED && (now - lastCdRenderMs) >= 400)
      {
        lastCdRenderMs = now;
        cdFinishedBlink = !cdFinishedBlink;
        displaySetAlertInvert(cdFinishedBlink);
        renderCountdownView(true);
      }
      break;

    case MODE_POMODORO:
      if ((pomoPhase == POMO_WORK || pomoPhase == POMO_BREAK) &&
          !pomoPaused &&
          (now - lastPomoRenderMs) >= 200)
      {
        lastPomoRenderMs = now;
        renderPomodoroView();
      }
      else if (pomoPhase == POMO_PHASE_DONE && (now - lastPomoRenderMs) >= 400)
      {
        lastPomoRenderMs = now;
        pomoDoneBlink = !pomoDoneBlink;
        displaySetAlertInvert(pomoDoneBlink);
        renderPomodoroView(true);
      }
      break;

    case MODE_DATE:
    case MODE_WEATHER:
    case MODE_SET_TIMEZONE:
    case MODE_SET_BRIGHTNESS:
    case MODE_SET_NIGHT:
    case MODE_SHOW_IP:
      break;
  }
}

// Web portal hooks
const char *hookGetModeLabel()
{
  return getModeName(currentMode);
}

void hookGetTimeStrings(char *timeBuf, size_t timeSize, char *dateBuf, size_t dateSize)
{
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 0))
  {
    timeSynced = true;
    snprintf(timeBuf, timeSize, "%02d:%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    snprintf(dateBuf, dateSize, "%02d/%02d/%04d",
             timeinfo.tm_mday, timeinfo.tm_mon + 1, timeinfo.tm_year + 1900);
  }
  else
  {
    strlcpy(timeBuf, "--:--:--", timeSize);
    strlcpy(dateBuf, "--/--/----", dateSize);
  }
}

void hookGetTimersJson(char *buf, size_t bufSize)
{
  uint32_t now = millis();
  uint32_t chronoMs = chronoRunning ? (chronoAccumulatedMs + (now - chronoStartMs)) : chronoAccumulatedMs;
  uint32_t cdRem = (cdState == CD_SETUP)
                     ? (static_cast<uint32_t>(cfg.countdownSeconds) * 1000UL)
                     : getCountdownRemainingMs(now);
  bool pomoActive = (pomoPhase != POMO_IDLE);
  const char *pomoLabel = "IDLE";
  if (pomoPhase == POMO_WORK) pomoLabel = "WORK";
  else if (pomoPhase == POMO_BREAK) pomoLabel = "REST";
  else if (pomoPhase == POMO_PHASE_DONE) pomoLabel = "DONE";

  snprintf(buf, bufSize,
           "\"chronoRunning\":%s,\"chronoMs\":%lu,"
           "\"cdState\":%u,\"cdRemainingMs\":%lu,"
           "\"pomoActive\":%s,\"pomoPhase\":\"%s\",\"pomoRemainingMs\":%lu",
           chronoRunning ? "true" : "false",
           static_cast<unsigned long>(chronoMs),
           static_cast<unsigned>(cdState),
           static_cast<unsigned long>(cdRem),
           pomoActive ? "true" : "false",
           pomoLabel,
           static_cast<unsigned long>(getPomoRemainingMs(now)));
}

void hookApplyConfigChanges(bool tzChanged, bool weatherCoordsChanged)
{
  wakeDisplayTemporary();
  if (tzChanged)
  {
    applyTimezoneAndNtp();
  }
  if (!cfg.weatherEnabled)
  {
    weather.valid = false;
  }
  else if (weatherCoordsChanged && !apMode)
  {
    weather.valid = false;
    fetchWeather(cfg.weatherLat, cfg.weatherLon, weather);
  }
  if (currentMode == MODE_CLOCK || currentMode == MODE_WEATHER)
  {
    renderActiveModeView(true);
  }
  else
  {
    displayApplyBrightness(cfg.brightness, false);
  }
}

void hookHandleAction(const String &action, int arg1, int arg2)
{
  (void)arg2;
  wakeDisplayTemporary();

  if (action == "mode")
  {
    switch (arg1)
    {
      case 0: enterMode(MODE_CLOCK); break;
      case 1: enterMode(MODE_DATE); break;
      case 2: enterMode(MODE_WEATHER); break;
      case 9: enterMode(MODE_SHOW_IP); break;
      default: enterMode(MODE_CLOCK); break;
    }
  }
  else if (action == "chrono_toggle")
  {
    if (chronoRunning)
    {
      chronoAccumulatedMs += millis() - chronoStartMs;
      chronoRunning = false;
    }
    else
    {
      chronoStartMs = millis();
      chronoRunning = true;
    }
    enterMode(MODE_CHRONO);
  }
  else if (action == "chrono_reset")
  {
    chronoRunning = false;
    chronoAccumulatedMs = 0;
    enterMode(MODE_CHRONO);
  }
  else if (action == "countdown_start")
  {
    uint16_t secs = static_cast<uint16_t>(clampInt32(arg1, 5, 5940));
    cfg.countdownSeconds = secs;
    saveConfig(cfg);
    displaySetAlertInvert(false);
    cdRemainingMs = static_cast<uint32_t>(secs) * 1000UL;
    cdEndMs = millis() + cdRemainingMs;
    cdState = CD_RUNNING;
    enterMode(MODE_COUNTDOWN);
  }
  else if (action == "countdown_toggle")
  {
    if (cdState == CD_RUNNING)
    {
      cdRemainingMs = getCountdownRemainingMs(millis());
      cdState = CD_PAUSED;
    }
    else if (cdState == CD_PAUSED)
    {
      cdEndMs = millis() + cdRemainingMs;
      cdState = CD_RUNNING;
    }
    enterMode(MODE_COUNTDOWN);
  }
  else if (action == "pomo_start")
  {
    displaySetAlertInvert(false);
    startPomodoroWork(1);
    enterMode(MODE_POMODORO);
  }
  else if (action == "pomo_toggle")
  {
    if (pomoPhase == POMO_IDLE)
    {
      startPomodoroWork(1);
    }
    else if (pomoPhase == POMO_WORK || pomoPhase == POMO_BREAK)
    {
      if (pomoPaused)
      {
        pomoEndMs = millis() + pomoRemainingMs;
        pomoPaused = false;
      }
      else
      {
        pomoRemainingMs = getPomoRemainingMs(millis());
        pomoPaused = true;
      }
    }
    enterMode(MODE_POMODORO);
  }
  else if (action == "weather_refresh")
  {
    if (!apMode && cfg.weatherEnabled)
    {
      fetchWeather(cfg.weatherLat, cfg.weatherLon, weather);
      if (currentMode == MODE_WEATHER || currentMode == MODE_CLOCK)
      {
        renderActiveModeView(true);
      }
    }
  }
  else if (action == "reboot")
  {
    displayPrint("BOOT", "", true);
    delay(250);
    ESP.restart();
  }
}

void hookShowCustomMessage(const String &text, int repeats)
{
  wakeDisplayTemporary();
  displayClearToast();
  displayScroll(text.c_str(), "", 45, static_cast<uint16_t>(clampInt32(repeats, 1, 10)));
}

void hookOtaStart()
{
  otaInProgress = true;
  stopEncoderTimer();
  displaySetAlertInvert(false);
  displayApplyBrightness(cfg.brightness, false);
  displayPrint("OTA", "", true);
}

void hookOtaEnd(bool success)
{
  if (!success)
  {
    otaInProgress = false;
    displayToast("ERR", "OT", 1200);
    startEncoderTimer();
  }
}

bool tryWifiConnect(const char *ssid, const char *password, uint32_t timeoutMs)
{
  if (ssid == nullptr || ssid[0] == '\0')
  {
    return false;
  }

  Serial.printf("[-] Connecting to WiFi: %s\n", ssid);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);

  uint32_t startMs = millis();
  uint32_t lastSec = UINT32_MAX;
  char secBuf[5];

  while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < timeoutMs)
  {
    uint32_t sec = (millis() - startMs) / 1000;
    if (sec != lastSec)
    {
      lastSec = sec;
      snprintf(secBuf, sizeof(secBuf), "%lu", static_cast<unsigned long>(sec));
      displayPrint("WIFI", secBuf);
      Serial.print(".");
    }
    delay(50);
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED)
  {
    apMode = false;
    WiFi.setSleep(false);
    Serial.print("[v] WiFi connected! IP: ");
    Serial.println(WiFi.localIP());
    return true;
  }
  return false;
}

void connectNetwork(bool forceAp)
{
  if (!forceAp)
  {
    if (tryWifiConnect(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str(), WIFI_PRIMARY_TIMEOUT_MS))
    {
      return;
    }

    Serial.println("[!] Primary WiFi failed; scanning 2.4 GHz networks...");
    WiFi.disconnect(false);
    delay(100);
    int found = WiFi.scanNetworks();
    for (int i = 0; i < found; ++i)
    {
      Serial.printf("  - %s (%d dBm, ch %d)\n",
                    WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i));
    }
    WiFi.scanDelete();

    if (WIFI_FALLBACK_SSID[0] != '\0' && cfg.wifiSsid != WIFI_FALLBACK_SSID)
    {
      if (tryWifiConnect(WIFI_FALLBACK_SSID, WIFI_FALLBACK_PASSWORD, WIFI_FALLBACK_TIMEOUT_MS))
      {
        return;
      }
    }
  }

  apMode = true;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP("ESP32-Clock-Setup");
  Serial.print("[!] Starting AP mode ESP32-Clock-Setup, IP: ");
  Serial.println(WiFi.softAPIP());
  displayToast(" AP ", "4.1", 1500);
}

void setup(void)
{
  Serial.begin(115200);
  delay(50);
  Serial.println("\n[-] Booting esp32-max7219-clock");

  loadConfig(cfg);
  initLedMatrix(cfg.brightness);
  displayPrint("BOOT", "", true);

  initEncoder();
  bool forceAp = isButtonHeldAtBoot();
  if (forceAp)
  {
    Serial.println("[i] Boot button held -> forcing AP setup portal");
  }

  connectNetwork(forceAp);

  if (!apMode)
  {
    applyTimezoneAndNtp();
    displayPrint("NTP", "", true);
    struct tm timeinfo;
    uint32_t ntpStart = millis();
    while ((millis() - ntpStart) < NTP_BOOT_WAIT_MS)
    {
      if (getLocalTime(&timeinfo, 250))
      {
        timeSynced = true;
        Serial.printf("[v] NTP synced: %02d:%02d:%02d\n",
                      timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
        break;
      }
    }
    if (cfg.weatherEnabled)
    {
      fetchWeather(cfg.weatherLat, cfg.weatherLon, weather);
    }
  }

  WebPortalHooks hooks = {
    .cfg = &cfg,
    .weather = &weather,
    .apMode = &apMode,
    .timeSynced = &timeSynced,
    .getModeLabel = hookGetModeLabel,
    .getTimeStrings = hookGetTimeStrings,
    .getTimersJson = hookGetTimersJson,
    .applyConfigChanges = hookApplyConfigChanges,
    .handleAction = hookHandleAction,
    .showCustomMessage = hookShowCustomMessage,
    .onOtaStart = hookOtaStart,
    .onOtaEnd = hookOtaEnd
  };
  initWebPortal(hooks);

  enterMode(MODE_CLOCK);
  Serial.println("[v] App setup complete");
}

void loop(void)
{
  handleWebPortal();
  if (otaInProgress)
  {
    return;
  }

  uint32_t now = millis();
  updateBackgroundTimers(now);
  handleEncoderRotation();
  handleButtonEvent(pollButtonEvent());
  updateActiveMode(now);
}
