#pragma once

#include <Arduino.h>
#include "esp_timer.h"
#include "driver/gpio.h"

// Rotary encoder pins (KY-040: + connected directly to 3V3)
#define ROTARY_ENCODER_A_PIN 25
#define ROTARY_ENCODER_B_PIN 26
#define ROTARY_ENCODER_BUTTON_PIN 32

constexpr uint32_t BUTTON_DEBOUNCE_MS = 50;
constexpr uint32_t BUTTON_LONG_PRESS_MS = 700;

enum ButtonEvent : uint8_t
{
  BTN_NONE = 0,
  BTN_SHORT_PRESS,
  BTN_LONG_PRESS
};

namespace detail_enc
{
  enum StepState : uint8_t
  {
    WAIT_RELEASE = 0,
    IDLE,
    SEEN_FIRST
  };

  inline portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  inline StepState state = WAIT_RELEASE;
  inline int8_t pendingDir = 0;
  inline int8_t idleDir = 0;
  inline uint8_t idleCount = 0;
  inline uint16_t stableCount = 0;
  inline int32_t delta = 0;
  inline esp_timer_handle_t timer = nullptr;

  inline void timerCallback(void *arg)
  {
    (void)arg;
    int a = gpio_get_level(static_cast<gpio_num_t>(ROTARY_ENCODER_A_PIN));
    int b = gpio_get_level(static_cast<gpio_num_t>(ROTARY_ENCODER_B_PIN));

    switch (state)
    {
      case WAIT_RELEASE:
        if (a == 1 && b == 1)
        {
          if (++stableCount >= 16) // 4 ms stable rest
          {
            state = IDLE;
            stableCount = 0;
            pendingDir = 0;
            idleDir = 0;
            idleCount = 0;
          }
        }
        else
        {
          stableCount = 0;
        }
        break;

      case IDLE:
      {
        int8_t candidateDir = 0;
        if (a == 1 && b == 0)
        {
          candidateDir = 1;
        }
        else if (a == 0 && b == 1)
        {
          candidateDir = -1;
        }

        if (candidateDir != 0)
        {
          if (candidateDir == idleDir)
          {
            if (++idleCount >= 3) // 0.75 ms confirmed start
            {
              pendingDir = candidateDir;
              state = SEEN_FIRST;
              stableCount = 0;
              idleDir = 0;
              idleCount = 0;
            }
          }
          else
          {
            idleDir = candidateDir;
            idleCount = 1;
          }
        }
        else
        {
          idleDir = 0;
          idleCount = 0;
        }
        break;
      }

      case SEEN_FIRST:
        if (a == 0 && b == 0)
        {
          if (++stableCount >= 4) // 1.0 ms midpoint confirmed
          {
            portENTER_CRITICAL(&mux);
            delta += pendingDir;
            portEXIT_CRITICAL(&mux);
            state = WAIT_RELEASE;
            stableCount = 0;
            pendingDir = 0;
          }
        }
        else if (a == 1 && b == 1)
        {
          if (++stableCount >= 160) // 40 ms back at rest -> cancel bounce
          {
            state = IDLE;
            stableCount = 0;
            pendingDir = 0;
          }
        }
        else
        {
          stableCount = 0;
        }
        break;
    }
  }
}

inline void initEncoder()
{
  pinMode(ROTARY_ENCODER_A_PIN, INPUT_PULLUP);
  pinMode(ROTARY_ENCODER_B_PIN, INPUT_PULLUP);
  pinMode(ROTARY_ENCODER_BUTTON_PIN, INPUT_PULLUP);

  Serial.printf("[i] Encoder pins at rest: A=%d B=%d SW=%d\n",
                digitalRead(ROTARY_ENCODER_A_PIN),
                digitalRead(ROTARY_ENCODER_B_PIN),
                digitalRead(ROTARY_ENCODER_BUTTON_PIN));

  const esp_timer_create_args_t timerArgs = {
    .callback = &detail_enc::timerCallback,
    .arg = nullptr,
    .dispatch_method = ESP_TIMER_TASK,
    .name = "encoder_poll",
    .skip_unhandled_events = true
  };
  ESP_ERROR_CHECK(esp_timer_create(&timerArgs, &detail_enc::timer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(detail_enc::timer, 250));
}

inline void stopEncoderTimer()
{
  if (detail_enc::timer != nullptr)
  {
    esp_timer_stop(detail_enc::timer);
  }
}

inline void startEncoderTimer()
{
  if (detail_enc::timer != nullptr)
  {
    detail_enc::state = detail_enc::WAIT_RELEASE;
    detail_enc::stableCount = 0;
    detail_enc::pendingDir = 0;
    detail_enc::idleDir = 0;
    detail_enc::idleCount = 0;
    esp_timer_start_periodic(detail_enc::timer, 250);
  }
}

inline int32_t consumeEncoderDelta()
{
  portENTER_CRITICAL(&detail_enc::mux);
  int32_t out = detail_enc::delta;
  detail_enc::delta = 0;
  portEXIT_CRITICAL(&detail_enc::mux);
  return out;
}

inline void clearEncoderDelta()
{
  portENTER_CRITICAL(&detail_enc::mux);
  detail_enc::delta = 0;
  portEXIT_CRITICAL(&detail_enc::mux);
}

inline bool isButtonHeldAtBoot()
{
  return digitalRead(ROTARY_ENCODER_BUTTON_PIN) == LOW;
}

inline ButtonEvent pollButtonEvent()
{
  static bool lastRawState = false;
  static bool debouncedState = false;
  static uint32_t lastDebounceMs = 0;
  static uint32_t pressStartMs = 0;
  static bool longPressHandled = false;

  bool rawState = (digitalRead(ROTARY_ENCODER_BUTTON_PIN) == LOW);
  uint32_t now = millis();

  if (rawState != lastRawState)
  {
    lastDebounceMs = now;
    lastRawState = rawState;
  }

  if ((now - lastDebounceMs) < BUTTON_DEBOUNCE_MS)
  {
    return BTN_NONE;
  }

  if (rawState != debouncedState)
  {
    debouncedState = rawState;
    if (debouncedState)
    {
      pressStartMs = now;
      longPressHandled = false;
    }
    else if (!longPressHandled)
    {
      return BTN_SHORT_PRESS;
    }
  }
  else if (debouncedState && !longPressHandled && (now - pressStartMs) >= BUTTON_LONG_PRESS_MS)
  {
    longPressHandled = true;
    return BTN_LONG_PRESS;
  }

  return BTN_NONE;
}
