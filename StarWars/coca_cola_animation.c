#include <FastLED.h>

// ---------- STRIP CONFIG ----------
#define LED_PIN       9          // Data pin
#define LED_COUNT     20         // Your circular sign
#define LED_TYPE      WS2812B
#define COLOR_ORDER   GRB

CRGB leds[LED_COUNT];

// ---------- MASTER BRIGHTNESS ----------
uint8_t MASTER_BRIGHTNESS = 50; // 0–255. Global brightness.

// ---------- COLOR ----------
const CRGB BASE_COLOR = CRGB(0, 255, 0);  // Pure white

// ---------- TIMING ----------
const uint16_t ON_STEP_INTERVAL_MS    = 120;   // Time between "adding" next LED to the fade-up
const uint16_t FADE_UP_STEP           = 18;    // How fast each LED brightens when turning on (0–255 per frame)

const uint16_t OFF_FRAME_INTERVAL_MS  = 50;    // Time between fade-down frames
const uint16_t FADE_DOWN_STEP         = 100;    // How fast LEDs fade to black when turning off

const uint16_t GLITCH_FRAME_MS        = 40;    // Time between glitch frames
const uint16_t OFF_HOLD_MS            = 3000;  // How long to stay fully off before restarting
const uint16_t GLITCH_DURATION_MS     = 1500;  // Glitch effect length

// Breathing speed/intensity when fully on
const uint8_t  BREATH_BPM             = 6;     // Slow, subtle pulse
const uint8_t  BREATH_MIN             = 200;   // Lower brightness bound during breath
const uint8_t  BREATH_MAX             = 255;   // Upper bound

// ---------- STATE MACHINE ----------
enum State {
  STATE_STARTUP,
  STATE_POWERING_ON,
  STATE_WAIT_GLITCH,
  STATE_GLITCHING,
  STATE_WAIT_OFF,
  STATE_POWERING_OFF,
  STATE_OFF_HOLD
};

State currentState = STATE_STARTUP;

uint32_t stateStartTime = 0;      // When we entered the current state
uint32_t lastStepTime = 0;        // For step-based animations (on/off/glitch)

int currentIndex = -1;            // Used for sequencing LEDs on
uint32_t nextGlitchTime = 0;      // Absolute time for glitch to start
uint32_t nextOffTime    = 0;      // Absolute time for power-off to start

// Per-LED "intensity" (0–255) used to fade up/down smoothly
uint8_t ledLevels[LED_COUNT];

// ---------- HELPERS ----------
void applyLevelsToLeds() {
  for (int i = 0; i < LED_COUNT; i++) {
    CRGB c = BASE_COLOR;
    c.nscale8_video(ledLevels[i]); // Scale BASE_COLOR by level
    leds[i] = c;
  }
  FastLED.show();
}

void clearLevels() {
  for (int i = 0; i < LED_COUNT; i++) {
    ledLevels[i] = 0;
  }
}

void setLevelsFullOn() {
  for (int i = 0; i < LED_COUNT; i++) {
    ledLevels[i] = 255;
  }
}

void setAllOffImmediate() {
  for (int i = 0; i < LED_COUNT; i++) {
    leds[i] = CRGB::Black;
    ledLevels[i] = 0;
  }
  FastLED.show();
}

// Subtle neon breathing when "fully on"
void renderBreathingOn() {
  uint8_t breath = beatsin8(BREATH_BPM, BREATH_MIN, BREATH_MAX); // smooth brightness oscillator

  for (int i = 0; i < LED_COUNT; i++) {
    CRGB c = BASE_COLOR;
    c.nscale8_video(breath);
    leds[i] = c;
  }
  FastLED.show();
}

// ---------- ANIMATION HELPERS ----------

// Power-on sequence: LEDs join the ring one by one, each fading up smoothly
void handlePoweringOn() {
  uint32_t now = millis();

  // Every ON_STEP_INTERVAL_MS, "activate" the next LED in the circle
  if (now - lastStepTime >= ON_STEP_INTERVAL_MS && currentIndex < LED_COUNT - 1) {
    lastStepTime = now;
    currentIndex++;
  }

  bool allAtMax = true;

  // Fade up all LEDs that have been "activated" so far
  for (int i = 0; i < LED_COUNT; i++) {
    if (i <= currentIndex) {
      if (ledLevels[i] < 255) {
        uint16_t newLevel = ledLevels[i] + FADE_UP_STEP;
        if (newLevel > 255) newLevel = 255;
        ledLevels[i] = (uint8_t)newLevel;
      }
    }
    // Anyone not yet activated stays at 0

    if (ledLevels[i] < 255) {
      allAtMax = false;
    }
  }

  applyLevelsToLeds();

  // Once all LEDs have reached full brightness, move to WAIT_GLITCH
  if (allAtMax && currentIndex >= LED_COUNT - 1) {
    currentState   = STATE_WAIT_GLITCH;
    stateStartTime = now;

    nextGlitchTime = now + random(10000, 30001); // 10–30 seconds
  }
}

// Power-off: smooth global fade down to black
void handlePoweringOff() {
  uint32_t now = millis();

  if (now - lastStepTime >= OFF_FRAME_INTERVAL_MS) {
    lastStepTime = now;
    bool allZero = true;

    for (int i = 0; i < LED_COUNT; i++) {
      if (ledLevels[i] > 0) {
        if (ledLevels[i] > FADE_DOWN_STEP) {
          ledLevels[i] -= FADE_DOWN_STEP;
        } else {
          ledLevels[i] = 0;
        }
      }

      if (ledLevels[i] != 0) {
        allZero = false;
      }
    }

    applyLevelsToLeds();

    if (allZero) {
      // Fully off, hold in darkness a bit
      currentState   = STATE_OFF_HOLD;
      stateStartTime = now;
    }
  }
}

// Glitch: more neon/CRT style
void handleGlitching() {
  uint32_t now = millis();

  // End glitch after GLITCH_DURATION_MS
  if (now - stateStartTime >= GLITCH_DURATION_MS) {
    // Restore to "fully on" state (no breathing yet; WAIT state will handle that)
    setLevelsFullOn();
    applyLevelsToLeds();

    nextOffTime    = now + random(10000, 30001); // 10–30 seconds before power-off
    currentState   = STATE_WAIT_OFF;
    stateStartTime = now;
    return;
  }

  // Time for next glitch "frame"?
  if (now - lastStepTime >= GLITCH_FRAME_MS) {
    lastStepTime = now;

    for (int i = 0; i < LED_COUNT; i++) {
      uint8_t r = random8();

      // Base is full white, then we deform it
      CRGB c = BASE_COLOR;

      if (r < 15) {
        // Brief dropout: tube goes dark
        c = CRGB::Black;
      } else if (r < 55) {
        // Dim sputter: very reduced brightness
        c.fadeToBlackBy(random8(150, 230));  // quite dim
      } else if (r < 170) {
        // Slight jitter: mostly on, but unstable
        c.fadeToBlackBy(random8(10, 70));
      } else if (r < 220) {
        // Quick bright pop: almost full white
        // (BASE_COLOR already bright, maybe very slight dim)
        c.fadeToBlackBy(random8(0, 20));
      } else {
        // Leave as-is: mild stability (no change from previous frame look)
        // But since we always rewrite, we just use BASE_COLOR with tiny variation
        c.fadeToBlackBy(random8(5, 15));
      }

      leds[i] = c;
    }

    FastLED.show();
  }
}

// ---------- SETUP & LOOP ----------

void setup() {
  delay(1000); // Power-up safety delay

  FastLED.addLeds<LED_TYPE, LED_PIN, COLOR_ORDER>(leds, LED_COUNT);
  FastLED.setBrightness(MASTER_BRIGHTNESS);

  setAllOffImmediate();

  // Initialize random seed from floating analog pin (if available)
  randomSeed(analogRead(A0));

  clearLevels();
  currentIndex   = -1;
  currentState   = STATE_POWERING_ON;
  stateStartTime = millis();
  lastStepTime   = millis();
}

void loop() {
  uint32_t now = millis();

  switch (currentState) {

    case STATE_POWERING_ON:
      handlePoweringOn();
      break;

    case STATE_WAIT_GLITCH:
      // Fully on, but with subtle breathing neon effect
      renderBreathingOn();

      if (now >= nextGlitchTime) {
        currentState   = STATE_GLITCHING;
        stateStartTime = now;
        lastStepTime   = now;
      }
      break;

    case STATE_GLITCHING:
      handleGlitching();
      break;

    case STATE_WAIT_OFF:
      // Fully on again (but breathing) until it's time to fade off
      renderBreathingOn();

      if (now >= nextOffTime) {
        currentState   = STATE_POWERING_OFF;
        stateStartTime = now;
        lastStepTime   = now;

        // Start fading from fully on
        setLevelsFullOn();
      }
      break;

    case STATE_POWERING_OFF:
      handlePoweringOff();
      break;

    case STATE_OFF_HOLD:
      // Completely off for OFF_HOLD_MS, then restart sequence
      if (now - stateStartTime >= OFF_HOLD_MS) {
        clearLevels();
        currentIndex   = -1;
        currentState   = STATE_POWERING_ON;
        stateStartTime = now;
        lastStepTime   = now;
      }
      break;

    case STATE_STARTUP:
    default:
      // Safety: jump into powering on
      clearLevels();
      currentIndex   = -1;
      currentState   = STATE_POWERING_ON;
      stateStartTime = now;
      lastStepTime   = now;
      break;
  }
}
