#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

const int oledScl = 23;
const int oledSda = 22;

const int redPin = 21;
const int greenPin = 19;
const int bluePin = 18;
const int buzzerPin = 5;

const int screenWidth = 128;
const int screenHeight = 64;
const int oledReset = -1;
const int oledAddress = 0x3C;
const int sensorAddress = 0x68;

const bool commonAnode = false;

const int rgbFrequency = 12000;
const int rgbResolution = 8;
const int buzzerResolution = 8;

const int symbolCount = 5;
const int jackpotChance = 20;

const int rollingToneFrequency = 720;

const long shakeThreshold = 6500;

const unsigned long motionInterval = 20;
const unsigned long rainbowInterval = 22;
const unsigned long displayInterval = 35;
const unsigned long animationInterval = 70;
const unsigned long shakeStopDelay = 900;
const unsigned long minimumSpinTime = 650;
const unsigned long winResultDuration = 3500;
const unsigned long loseResultDuration = 2200;

const int rainbowBrightness = 75;

Adafruit_SSD1306 display(screenWidth, screenHeight, &Wire, oledReset);

enum SlotMode {
  idleMode, spinningMode, stoppingMode, resultMode
};

SlotMode slotMode = idleMode;

bool sensorFound = false;
bool motionReady = false;
bool temporaryToneActive = false;
bool jackpot = false;

int16_t accelX = 0;
int16_t accelY = 0;
int16_t accelZ = 0;

int16_t previousAccelX = 0;
int16_t previousAccelY = 0;
int16_t previousAccelZ = 0;

int shakeHits = 0;
int animationFrame = 0;
int songIndex = 0;

int reelSymbol[3] = {0, 1, 2};
int finalSymbol[3] = {0, 0, 0};

bool reelStopped[3] = {true, true, true};

unsigned long reelLastUpdate[3] = {0, 0, 0};
unsigned long reelStopTime[3] = {0, 0, 0};

unsigned long lastMotionTime = 0;
unsigned long lastShakeTime = 0;
unsigned long spinStartTime = 0;
unsigned long resultStartTime = 0;
unsigned long lastSpinEndTime = 0;
unsigned long lastAnimationTime = 0;
unsigned long lastRainbowTime = 0;
unsigned long lastDisplayTime = 0;
unsigned long temporaryToneEndTime = 0;
unsigned long nextSongTime = 0;

uint8_t rainbowHue = 0;

const int reelUpdateIntervals[3] = {65, 75, 85};
const int stoppingIntervals[3] = {85, 105, 125};
const int verticalShiftPattern[8] = {-7, -4, 0, 4, 7, 4, 0, -4};
const int horizontalShiftPattern[4] = {-2, 0, 2, 0};

const int winSongNotes[] = {659, 784, 988, 1047, 1175, 1319, 1568};
const int winSongDurations[] = {110, 110, 110, 150, 150, 190, 320};
const int winSongLength = sizeof(winSongNotes) / sizeof(winSongNotes[0]);

bool initializeSensor() {
  Wire.beginTransmission(sensorAddress);
  Wire.write(0x6B);
  Wire.write(0x00);

  if (Wire.endTransmission() != 0) {
    return false;
  }

  delay(50);

  Wire.beginTransmission(sensorAddress);
  Wire.write(0x1A);
  Wire.write(0x03);
  Wire.endTransmission();

  Wire.beginTransmission(sensorAddress);
  Wire.write(0x1C);
  Wire.write(0x08);
  Wire.endTransmission();

  return true;
}

bool readAcceleration() {
  Wire.beginTransmission(sensorAddress);
  Wire.write(0x3B);

  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  Wire.requestFrom(sensorAddress, 6, true);

  if (Wire.available() < 6) {
    return false;
  }

  accelX = Wire.read() << 8 | Wire.read();
  accelY = Wire.read() << 8 | Wire.read();
  accelZ = Wire.read() << 8 | Wire.read();

  return true;
}

void setRgb(uint8_t red, uint8_t green, uint8_t blue) {
  if (commonAnode) {
    red = 255 - red;
    green = 255 - green;
    blue = 255 - blue;
  }

  ledcWrite(redPin, red);
  ledcWrite(greenPin, green);
  ledcWrite(bluePin, blue);
}

void hueToRgb(uint8_t hue, uint8_t &red, uint8_t &green, uint8_t &blue) {
  if (hue < 85) {
    red = 255 - hue * 3;
    green = hue * 3;
    blue = 0;
  } else if (hue < 170) {
    hue -= 85;

    red = 0;
    green = 255 - hue * 3;
    blue = hue * 3;
  } else {
    hue -= 170;

    red = hue * 3;
    green = 0;
    blue = 255 - hue * 3;
  }

  red = ((uint16_t)red * rainbowBrightness) / 255;
  green = ((uint16_t)green * rainbowBrightness) / 255;
  blue = ((uint16_t)blue * rainbowBrightness) / 255;
}

void updateRainbow(unsigned long currentTime) {
  if (currentTime - lastRainbowTime < rainbowInterval) {
    return;
  }

  lastRainbowTime = currentTime;
  rainbowHue++;

  uint8_t red;
  uint8_t green;
  uint8_t blue;

  hueToRgb(rainbowHue, red, green, blue);
  setRgb(red, green, blue);
}

bool reelsAreMoving() {
  if (slotMode == spinningMode) {
    return true;
  }

  if (slotMode == stoppingMode &&
      (!reelStopped[0] || !reelStopped[1] || !reelStopped[2])) {
    return true;
  }

  return false;
}

void startRollingTone() {
  if (!temporaryToneActive) {
    ledcWriteTone(buzzerPin, rollingToneFrequency);
  }
}

void stopAllTones() {
  ledcWriteTone(buzzerPin, 0);
  temporaryToneActive = false;
}

void playTemporaryTone(int frequency, unsigned long duration) {
  ledcWriteTone(buzzerPin, frequency);

  temporaryToneEndTime = millis() + duration;
  temporaryToneActive = true;
}

void updateSound(unsigned long currentTime) {
  if (!temporaryToneActive || currentTime < temporaryToneEndTime) {
    return;
  }

  temporaryToneActive = false;

  if (reelsAreMoving()) {
    ledcWriteTone(buzzerPin, rollingToneFrequency);
  } else {
    ledcWriteTone(buzzerPin, 0);
  }
}

void prepareFinalSymbols() {
  bool plannedJackpot = random(100) < jackpotChance;

  if (plannedJackpot) {
    int winningSymbol = random(symbolCount);

    finalSymbol[0] = winningSymbol;
    finalSymbol[1] = winningSymbol;
    finalSymbol[2] = winningSymbol;
  } else {
    finalSymbol[0] = random(symbolCount);
    finalSymbol[1] = random(symbolCount);
    finalSymbol[2] = random(symbolCount);

    if (finalSymbol[0] == finalSymbol[1] &&
        finalSymbol[1] == finalSymbol[2]) {
      finalSymbol[2] = (finalSymbol[2] + 1) % symbolCount;
    }
  }
}

void startSpin() {
  unsigned long currentTime = millis();

  stopAllTones();

  slotMode = spinningMode;
  spinStartTime = currentTime;
  lastShakeTime = currentTime;
  lastAnimationTime = currentTime;
  animationFrame = 0;
  shakeHits = 0;

  prepareFinalSymbols();

  for (int reel = 0; reel < 3; reel++) {
    reelStopped[reel] = false;
    reelLastUpdate[reel] = currentTime;
    reelSymbol[reel] = random(symbolCount);
  }

  startRollingTone();
}

void beginStopping() {
  unsigned long currentTime = millis();

  slotMode = stoppingMode;

  reelStopTime[0] = currentTime + 400;
  reelStopTime[1] = currentTime + 850;
  reelStopTime[2] = currentTime + 1350;
}

void beginResult() {
  jackpot = reelSymbol[0] == reelSymbol[1] &&
            reelSymbol[1] == reelSymbol[2];

  slotMode = resultMode;
  resultStartTime = millis();
  shakeHits = 0;

  stopAllTones();

  if (jackpot) {
    songIndex = 0;
    nextSongTime = resultStartTime;
  } else {
    playTemporaryTone(260, 220);
  }
}

void resetToIdle(unsigned long currentTime) {
  stopAllTones();

  slotMode = idleMode;
  lastSpinEndTime = currentTime;
  shakeHits = 0;
  songIndex = 0;
}

void updateWinSong(unsigned long currentTime) {
  if (!jackpot ||
      songIndex >= winSongLength ||
      currentTime < nextSongTime) {
    return;
  }

  playTemporaryTone(winSongNotes[songIndex], winSongDurations[songIndex]);

  nextSongTime =
    currentTime +
    winSongDurations[songIndex] +
    45;

  songIndex++;
}

void updateMotion(unsigned long currentTime) {
  if (!sensorFound ||
      currentTime - lastMotionTime < motionInterval) {
    return;
  }

  lastMotionTime = currentTime;

  if (!readAcceleration()) {
    return;
  }

  if (!motionReady) {
    previousAccelX = accelX;
    previousAccelY = accelY;
    previousAccelZ = accelZ;
    motionReady = true;

    return;
  }

  long motionChange =
    labs((long)accelX - previousAccelX) +
    labs((long)accelY - previousAccelY) +
    labs((long)accelZ - previousAccelZ);

  previousAccelX = accelX;
  previousAccelY = accelY;
  previousAccelZ = accelZ;

  if (motionChange > shakeThreshold) {
    if (shakeHits < 5) {
      shakeHits++;
    }

    lastShakeTime = currentTime;
  } else if (shakeHits > 0) {
    shakeHits--;
  }

  if (slotMode == resultMode && shakeHits >= 2) {
    startSpin();
  } else if (
    slotMode == idleMode &&
    shakeHits >= 2 &&
    currentTime - lastSpinEndTime > 600
  ) {
    startSpin();
  }
}

void updateAnimationFrame(unsigned long currentTime) {
  if (slotMode != spinningMode &&
      slotMode != stoppingMode) {
    return;
  }

  if (currentTime - lastAnimationTime < animationInterval) {
    return;
  }

  lastAnimationTime = currentTime;
  animationFrame++;
}

void updateReel(int reel, unsigned long currentTime, unsigned long updateInterval) {
  if (currentTime - reelLastUpdate[reel] < updateInterval) {
    return;
  }

  reelLastUpdate[reel] = currentTime;

  int symbolChange = random(1, symbolCount);

  reelSymbol[reel] =
    (reelSymbol[reel] + symbolChange) %
    symbolCount;
}

void updateSlotMachine(unsigned long currentTime) {
  updateAnimationFrame(currentTime);

  if (slotMode == spinningMode) {
    for (int reel = 0; reel < 3; reel++) {
      updateReel(reel, currentTime, reelUpdateIntervals[reel]);
    }

    if (
      currentTime - lastShakeTime > shakeStopDelay &&
      currentTime - spinStartTime > minimumSpinTime
    ) {
      beginStopping();
    }
  }

  if (slotMode == stoppingMode) {
    for (int reel = 0; reel < 3; reel++) {
      if (reelStopped[reel]) {
        continue;
      }

      if (currentTime >= reelStopTime[reel]) {
        reelStopped[reel] = true;
        reelSymbol[reel] = finalSymbol[reel];

        playTemporaryTone(1250 + reel * 180, 110);
      } else {
        updateReel(reel, currentTime, stoppingIntervals[reel]);
      }
    }

    if (
      reelStopped[0] &&
      reelStopped[1] &&
      reelStopped[2] &&
      !temporaryToneActive
    ) {
      beginResult();
    }
  }

  if (slotMode == resultMode) {
    updateWinSong(currentTime);

    if (
      jackpot &&
      currentTime - resultStartTime >= winResultDuration
    ) {
      resetToIdle(currentTime);
    }

    if (
      !jackpot &&
      currentTime - resultStartTime >= loseResultDuration
    ) {
      resetToIdle(currentTime);
    }
  }
}

void drawSeven(int centerX, int centerY) {
  display.setTextSize(4);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(centerX - 12, centerY - 15);
  display.print("7");
}

void drawCherry(int centerX, int centerY) {
  display.fillCircle(centerX - 7, centerY + 6, 6, SSD1306_WHITE);
  display.fillCircle(centerX + 7, centerY + 6, 6, SSD1306_WHITE);
  display.drawLine(centerX - 7, centerY, centerX, centerY - 12, SSD1306_WHITE);
  display.drawLine(centerX + 7, centerY, centerX, centerY - 12, SSD1306_WHITE);
  display.drawLine(centerX, centerY - 12, centerX + 7, centerY - 14, SSD1306_WHITE);
}

void drawDiamond(int centerX, int centerY) {
  display.drawLine(centerX, centerY - 14, centerX + 14, centerY, SSD1306_WHITE);
  display.drawLine(centerX + 14, centerY, centerX, centerY + 14, SSD1306_WHITE);
  display.drawLine(centerX, centerY + 14, centerX - 14, centerY, SSD1306_WHITE);
  display.drawLine(centerX - 14, centerY, centerX, centerY - 14, SSD1306_WHITE);
  display.drawLine(centerX - 14, centerY, centerX + 14, centerY, SSD1306_WHITE);
  display.drawLine(centerX, centerY - 14, centerX, centerY + 14, SSD1306_WHITE);
}

void drawBar(int centerX, int centerY) {
  display.drawRoundRect(centerX - 16, centerY - 10, 32, 21, 3, SSD1306_WHITE);

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(centerX - 9, centerY - 3);
  display.print("BAR");
}

void drawDollar(int centerX, int centerY) {
  display.setTextSize(3);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(centerX - 9, centerY - 11);
  display.print("$");
}

void drawSymbol(int symbol, int centerX, int centerY) {
  if (symbol == 0) {
    drawSeven(centerX, centerY);
  } else if (symbol == 1) {
    drawCherry(centerX, centerY);
  } else if (symbol == 2) {
    drawDiamond(centerX, centerY);
  } else if (symbol == 3) {
    drawBar(centerX, centerY);
  } else {
    drawDollar(centerX, centerY);
  }
}

void drawMotionLines(int reelX, int frameOffset) {
  int lineShift = frameOffset % 3;

  display.drawFastHLine(reelX + 7, 21 + lineShift, 26, SSD1306_WHITE);
  display.drawFastHLine(reelX + 10, 58 - lineShift, 20, SSD1306_WHITE);
}

void drawSlotMachine(unsigned long currentTime) {
  display.clearDisplay();

  const int reelXPositions[3] = {1, 44, 87};

  for (int reel = 0; reel < 3; reel++) {
    bool reelMoving =
      slotMode == spinningMode ||
      (
        slotMode == stoppingMode &&
        !reelStopped[reel]
      );

    int verticalShift = 0;
    int horizontalShift = 0;

    if (reelMoving) {
      verticalShift =
        verticalShiftPattern[
          (animationFrame + reel * 2) % 8
        ];

      horizontalShift =
        horizontalShiftPattern[
          (animationFrame + reel) % 4
        ];
    }

    int reelX =
      reelXPositions[reel] +
      horizontalShift;

    display.drawRoundRect(reelX, 18, 40, 45, 4, SSD1306_WHITE);
    drawSymbol(reelSymbol[reel], reelX + 20, 40 + verticalShift);

    if (reelMoving) {
      drawMotionLines(reelX, animationFrame + reel);
    }
  }

  if (slotMode == resultMode && jackpot) {
    unsigned long flashTime =
      currentTime - resultStartTime;

    bool flashOn =
      flashTime < 140 ||
      (
        flashTime >= 280 &&
        flashTime < 420
      );

    if (flashOn) {
      display.fillRect(0, 16, screenWidth, screenHeight - 16, SSD1306_WHITE);
    }
  }

  display.display();
}

void setup() {
  Serial.begin(115200);

  Wire.begin(oledSda, oledScl);
  Wire.setClock(400000);

  ledcAttach(redPin, rgbFrequency, rgbResolution);
  ledcAttach(greenPin, rgbFrequency, rgbResolution);
  ledcAttach(bluePin, rgbFrequency, rgbResolution);
  ledcAttach(buzzerPin, 2000, buzzerResolution);

  setRgb(0, 0, 0);
  stopAllTones();

  if (
    !display.begin(SSD1306_SWITCHCAPVCC, oledAddress)
  ) {
    while (true) {
      delay(100);
    }
  }

  sensorFound = initializeSensor();

  if (sensorFound) {
    readAcceleration();
  } else {
    Serial.println("GY-6500 not detected");
  }

  randomSeed(analogRead(34) ^ micros());

  display.clearDisplay();
  display.display();
}

void loop() {
  unsigned long currentTime = millis();

  updateRainbow(currentTime);
  updateSound(currentTime);
  updateMotion(currentTime);
  updateSlotMachine(currentTime);

  if (
    currentTime - lastDisplayTime >=
    displayInterval
  ) {
    lastDisplayTime = currentTime;
    drawSlotMachine(currentTime);
  }
}