#pragma once

#include <Arduino.h>
#include <MD_Parola.h>
#include <SPI.h>
#include "Font_Data.h"

// Hardware display configuration (VSPI hardware: SCK=18, MOSI=23, CS=5)
#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 4
#define CS_PIN 5

namespace detail_ui
{
  inline MD_Parola display(HARDWARE_TYPE, CS_PIN, MAX_DEVICES);
  inline char bigTextToShow[10] = "";
  inline char smallTextToShow[5] = "";
  inline char scrollBuffer[128] = "";
  inline bool scrollActive = false;
  inline uint16_t scrollRepeatsRemaining = 0;
  inline bool toastActive = false;
  inline uint32_t toastUntilMs = 0;
  inline uint8_t currentIntensity = 2;
  inline bool currentShutdown = false;
  inline bool currentInvert = false;

  inline void restorePrintZone1()
  {
    display.displayZoneText(1, bigTextToShow, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  }

  inline void sanitizeForFont(const char *src, char *dst, size_t dstSize)
  {
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && (j + 1) < dstSize; ++i)
    {
      uint8_t ch = static_cast<uint8_t>(src[i]);
      if (ch == 0xC2 && static_cast<uint8_t>(src[i + 1]) == 0xB0)
      {
        dst[j++] = '*';
        ++i;
      }
      else if (ch >= 32 && ch <= 126)
      {
        dst[j++] = static_cast<char>(ch);
      }
    }
    dst[j] = '\0';
  }
}

inline void initLedMatrix(uint8_t initialBrightness)
{
  Serial.println("[-] initLedMatrix()");
  if (initialBrightness > 15)
  {
    initialBrightness = 15;
  }
  detail_ui::currentIntensity = initialBrightness;
  detail_ui::display.begin(2);
  detail_ui::display.setInvert(false);
  detail_ui::display.setIntensity(initialBrightness);

  detail_ui::display.setZone(0, 0, 0);
  detail_ui::display.setZone(1, 1, 3);
  detail_ui::display.setFont(0, numeric7Seg);
  detail_ui::display.setFont(1, numeric7Se);

  detail_ui::display.displayZoneText(0, detail_ui::smallTextToShow, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  detail_ui::display.displayZoneText(1, detail_ui::bigTextToShow, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  Serial.println("[v] Led Matrix initialized");
}

inline void displayPrint(const char *bigText, const char *smallText, bool force = false)
{
  bool wasScrolling = detail_ui::scrollActive;
  if (wasScrolling)
  {
    detail_ui::scrollActive = false;
    detail_ui::restorePrintZone1();
    force = true;
  }

  if (!force &&
      strcmp(detail_ui::bigTextToShow, bigText) == 0 &&
      strcmp(detail_ui::smallTextToShow, smallText) == 0)
  {
    return;
  }

  strlcpy(detail_ui::bigTextToShow, bigText, sizeof(detail_ui::bigTextToShow));
  strlcpy(detail_ui::smallTextToShow, smallText, sizeof(detail_ui::smallTextToShow));
  detail_ui::display.displayReset(0);
  detail_ui::display.displayReset(1);
  detail_ui::display.displayAnimate();
}

inline void displayScroll(const char *message, const char *zone0Tag, uint16_t speedMs = 45, uint16_t repeats = 1)
{
  detail_ui::sanitizeForFont(message, detail_ui::scrollBuffer, sizeof(detail_ui::scrollBuffer));
  if (detail_ui::scrollBuffer[0] == '\0')
  {
    return;
  }

  strlcpy(detail_ui::smallTextToShow, zone0Tag, sizeof(detail_ui::smallTextToShow));
  detail_ui::scrollActive = true;
  detail_ui::scrollRepeatsRemaining = (repeats == 0) ? 1 : repeats;

  detail_ui::display.displayZoneText(0, detail_ui::smallTextToShow, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  detail_ui::display.displayZoneText(1, detail_ui::scrollBuffer, PA_LEFT, speedMs, 0, PA_SCROLL_LEFT, PA_SCROLL_LEFT);
  detail_ui::display.displayReset(0);
  detail_ui::display.displayReset(1);
  detail_ui::display.displayAnimate();
}

inline bool displayTickAnimation()
{
  if (!detail_ui::scrollActive)
  {
    return false;
  }

  detail_ui::display.displayAnimate();
  if (detail_ui::display.getZoneStatus(1))
  {
    if (detail_ui::scrollRepeatsRemaining > 1)
    {
      detail_ui::scrollRepeatsRemaining--;
      detail_ui::display.displayReset(1);
      return false;
    }

    detail_ui::scrollActive = false;
    detail_ui::scrollRepeatsRemaining = 0;
    detail_ui::restorePrintZone1();
    return true;
  }
  return false;
}

inline bool displayIsScrollActive()
{
  return detail_ui::scrollActive;
}

inline void displayToast(const char *bigText, const char *smallText, uint32_t durationMs = 650)
{
  displayPrint(bigText, smallText, true);
  detail_ui::toastActive = true;
  detail_ui::toastUntilMs = millis() + durationMs;
}

inline bool displayIsToastActive()
{
  if (detail_ui::toastActive && static_cast<int32_t>(millis() - detail_ui::toastUntilMs) >= 0)
  {
    detail_ui::toastActive = false;
  }
  return detail_ui::toastActive;
}

inline void displayClearToast()
{
  detail_ui::toastActive = false;
}

inline void displaySetAlertInvert(bool inv)
{
  if (inv != detail_ui::currentInvert)
  {
    detail_ui::currentInvert = inv;
    detail_ui::display.setInvert(inv);
  }
}

inline void displayApplyBrightness(uint8_t br, bool shutdown)
{
  if (br > 15)
  {
    br = 15;
  }
  if (shutdown != detail_ui::currentShutdown)
  {
    detail_ui::currentShutdown = shutdown;
    detail_ui::display.displayShutdown(shutdown);
    if (!shutdown)
    {
      detail_ui::currentIntensity = br;
      detail_ui::display.setIntensity(br);
      detail_ui::display.displayReset(0);
      detail_ui::display.displayReset(1);
      detail_ui::display.displayAnimate();
      return;
    }
  }
  if (!shutdown && br != detail_ui::currentIntensity)
  {
    detail_ui::currentIntensity = br;
    detail_ui::display.setIntensity(br);
  }
}
