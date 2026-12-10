#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include "secrets.h"

struct ClockConfig
{
  String wifiSsid = WIFI_SSID;
  String wifiPassword = WIFI_PASSWORD;
  bool tzAuto = true;
  int8_t tzHalfHours = 2; // +1.0h default
  uint8_t brightness = 2;
  bool nightModeEnabled = false;
  uint8_t nightStartHour = 23;
  uint8_t nightEndHour = 7;
  uint8_t nightBrightness = 0;
  bool nightShutdown = false;
  bool showDatePeriodic = false;
  bool showWeatherPeriodic = false;
  uint16_t countdownSeconds = 300;
  bool weatherEnabled = true;
  String weatherCity = "Madrid";
  float weatherLat = 40.4168f;
  float weatherLon = -3.7038f;
};

inline int32_t clampInt32(int32_t value, int32_t minVal, int32_t maxVal)
{
  if (value < minVal)
  {
    return minVal;
  }
  if (value > maxVal)
  {
    return maxVal;
  }
  return value;
}

inline void sanitizeConfig(ClockConfig &cfg)
{
  if (cfg.wifiSsid.length() == 0)
  {
    cfg.wifiSsid = WIFI_SSID;
    cfg.wifiPassword = WIFI_PASSWORD;
  }
  cfg.tzHalfHours = static_cast<int8_t>(clampInt32(cfg.tzHalfHours, -24, 28));
  if (cfg.brightness > 15)
  {
    cfg.brightness = 15;
  }
  if (cfg.nightStartHour > 23)
  {
    cfg.nightStartHour = 23;
  }
  if (cfg.nightEndHour > 23)
  {
    cfg.nightEndHour = 7;
  }
  if (cfg.nightBrightness > 15)
  {
    cfg.nightBrightness = 15;
  }
  cfg.countdownSeconds = static_cast<uint16_t>(clampInt32(cfg.countdownSeconds, 30, 5940));
  cfg.weatherCity.trim();
  if (cfg.weatherCity.length() > 48)
  {
    cfg.weatherCity = cfg.weatherCity.substring(0, 48);
  }
  if (isnan(cfg.weatherLat) || cfg.weatherLat < -90.0f || cfg.weatherLat > 90.0f)
  {
    cfg.weatherLat = 40.4168f;
  }
  if (isnan(cfg.weatherLon) || cfg.weatherLon < -180.0f || cfg.weatherLon > 180.0f)
  {
    cfg.weatherLon = -3.7038f;
  }
}

inline bool isNightTime(uint8_t hour, uint8_t startHour, uint8_t endHour)
{
  if (startHour == endHour)
  {
    return false;
  }
  if (startHour < endHour)
  {
    return hour >= startHour && hour < endHour;
  }
  return hour >= startHour || hour < endHour;
}

inline void loadConfig(ClockConfig &cfg)
{
  Preferences prefs;
  prefs.begin("clock", true);
  cfg.wifiSsid = prefs.getString("wifi_ssid", WIFI_SSID);
  cfg.wifiPassword = prefs.getString("wifi_password", WIFI_PASSWORD);
  cfg.tzAuto = prefs.getBool("tz_auto", true);
  if (prefs.isKey("tz_half"))
  {
    cfg.tzHalfHours = prefs.getChar("tz_half", 2);
  }
  else if (prefs.isKey("timezone"))
  {
    float oldTz = prefs.getFloat("timezone", 1.0f);
    cfg.tzHalfHours = static_cast<int8_t>(lroundf(oldTz * 2.0f));
  }
  cfg.brightness = prefs.getUChar("brightness", 2);
  cfg.nightModeEnabled = prefs.getBool("night_en", false);
  cfg.nightStartHour = prefs.getUChar("night_s", 23);
  cfg.nightEndHour = prefs.getUChar("night_e", 7);
  cfg.nightBrightness = prefs.getUChar("night_br", 0);
  cfg.nightShutdown = prefs.getBool("night_off", false);
  cfg.showDatePeriodic = prefs.getBool("rot_date", false);
  cfg.showWeatherPeriodic = prefs.getBool("rot_wx", false);
  cfg.countdownSeconds = prefs.getUShort("cd_secs", 300);
  cfg.weatherEnabled = prefs.getBool("wx_en", true);
  cfg.weatherCity = prefs.getString("wx_city", "Madrid");
  cfg.weatherLat = prefs.getFloat("wx_lat", 40.4168f);
  cfg.weatherLon = prefs.getFloat("wx_lon", -3.7038f);
  prefs.end();

  sanitizeConfig(cfg);
  Serial.printf("[v] Config: ssid=%s tzAuto=%d tz=%.1fh br=%u night=%d(%u->%u) rotDate=%d rotWx=%d city=%s\n",
                cfg.wifiSsid.c_str(), cfg.tzAuto, cfg.tzHalfHours * 0.5f,
                cfg.brightness, cfg.nightModeEnabled,
                cfg.nightStartHour, cfg.nightEndHour,
                cfg.showDatePeriodic, cfg.showWeatherPeriodic,
                cfg.weatherCity.c_str());
}

inline void saveConfig(const ClockConfig &rawCfg)
{
  ClockConfig cfg = rawCfg;
  sanitizeConfig(cfg);

  Preferences prefs;
  prefs.begin("clock", false);
  if (prefs.getBool("tz_auto", true) != cfg.tzAuto || !prefs.isKey("tz_auto"))
  {
    prefs.putBool("tz_auto", cfg.tzAuto);
  }
  if (prefs.getChar("tz_half", 2) != cfg.tzHalfHours || !prefs.isKey("tz_half"))
  {
    prefs.putChar("tz_half", cfg.tzHalfHours);
  }
  if (prefs.getUChar("brightness", 2) != cfg.brightness || !prefs.isKey("brightness"))
  {
    prefs.putUChar("brightness", cfg.brightness);
  }
  if (prefs.getBool("night_en", false) != cfg.nightModeEnabled || !prefs.isKey("night_en"))
  {
    prefs.putBool("night_en", cfg.nightModeEnabled);
  }
  if (prefs.getUChar("night_s", 23) != cfg.nightStartHour || !prefs.isKey("night_s"))
  {
    prefs.putUChar("night_s", cfg.nightStartHour);
  }
  if (prefs.getUChar("night_e", 7) != cfg.nightEndHour || !prefs.isKey("night_e"))
  {
    prefs.putUChar("night_e", cfg.nightEndHour);
  }
  if (prefs.getUChar("night_br", 0) != cfg.nightBrightness || !prefs.isKey("night_br"))
  {
    prefs.putUChar("night_br", cfg.nightBrightness);
  }
  if (prefs.getBool("night_off", false) != cfg.nightShutdown || !prefs.isKey("night_off"))
  {
    prefs.putBool("night_off", cfg.nightShutdown);
  }
  if (prefs.getBool("rot_date", false) != cfg.showDatePeriodic || !prefs.isKey("rot_date"))
  {
    prefs.putBool("rot_date", cfg.showDatePeriodic);
  }
  if (prefs.getBool("rot_wx", false) != cfg.showWeatherPeriodic || !prefs.isKey("rot_wx"))
  {
    prefs.putBool("rot_wx", cfg.showWeatherPeriodic);
  }
  if (prefs.getUShort("cd_secs", 300) != cfg.countdownSeconds || !prefs.isKey("cd_secs"))
  {
    prefs.putUShort("cd_secs", cfg.countdownSeconds);
  }
  if (prefs.getBool("wx_en", true) != cfg.weatherEnabled || !prefs.isKey("wx_en"))
  {
    prefs.putBool("wx_en", cfg.weatherEnabled);
  }
  if (prefs.getString("wx_city", "Madrid") != cfg.weatherCity || !prefs.isKey("wx_city"))
  {
    prefs.putString("wx_city", cfg.weatherCity);
  }
  if (fabsf(prefs.getFloat("wx_lat", 40.4168f) - cfg.weatherLat) > 0.0001f || !prefs.isKey("wx_lat"))
  {
    prefs.putFloat("wx_lat", cfg.weatherLat);
  }
  if (fabsf(prefs.getFloat("wx_lon", -3.7038f) - cfg.weatherLon) > 0.0001f || !prefs.isKey("wx_lon"))
  {
    prefs.putFloat("wx_lon", cfg.weatherLon);
  }
  prefs.end();
}

inline void saveWifiCredentials(const String &ssid, const String &password)
{
  Preferences prefs;
  prefs.begin("clock", false);
  prefs.putString("wifi_ssid", ssid);
  prefs.putString("wifi_password", password);
  prefs.end();
}
