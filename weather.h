#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <math.h>
#include <stdlib.h>

inline float normalizeTempC(float tempC)
{
  return (fabsf(tempC) < 0.05f) ? 0.0f : tempC;
}

struct WeatherState
{
  bool valid = false;
  float tempC = 0.0f;
  uint32_t lastFetchMs = 0;
  uint32_t lastAttemptMs = 0;
};

inline bool fetchWeather(float lat, float lon, WeatherState &state)
{
  state.lastAttemptMs = millis();
  if (WiFi.status() != WL_CONNECTED)
  {
    return false;
  }

  char url[160];
  snprintf(url, sizeof(url),
           "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m",
           lat, lon);

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(2500);
  http.setTimeout(2500);

  if (!http.begin(client, url))
  {
    return false;
  }

  int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK)
  {
    Serial.printf("[!] Weather HTTP %d\n", httpCode);
    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  int currentIdx = payload.indexOf("\"current\"");
  if (currentIdx < 0)
  {
    return false;
  }
  int tempKeyIdx = payload.indexOf("\"temperature_2m\"", currentIdx);
  if (tempKeyIdx < 0)
  {
    return false;
  }
  int colonIdx = payload.indexOf(':', tempKeyIdx);
  if (colonIdx < 0)
  {
    return false;
  }

  int startIdx = colonIdx + 1;
  while (startIdx < static_cast<int>(payload.length()) &&
         (payload[startIdx] == ' ' || payload[startIdx] == '\t'))
  {
    ++startIdx;
  }

  const char *numPtr = payload.c_str() + startIdx;
  char *endPtr = nullptr;
  float parsed = strtof(numPtr, &endPtr);
  if (endPtr == numPtr || isnan(parsed) || parsed < -60.0f || parsed > 65.0f)
  {
    return false;
  }

  state.tempC = normalizeTempC(parsed);
  state.valid = true;
  state.lastFetchMs = millis();
  Serial.printf("[v] Weather (%.4f, %.4f): %.1f C\n", lat, lon, state.tempC);
  return true;
}
