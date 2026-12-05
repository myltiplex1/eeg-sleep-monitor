// EEG Sleep Monitor: single-channel EEG logger for ESP32
//
// Samples the conditioned EEG signal (AD8232 + MCP602 front end) at 256 Hz
// with the ESP32's 12-bit ADC and logs it to eegdata.csv on a microSD card in
// the format NeuroNap reads (time_ms,adc_value).
//
// Samples are kept only while both electrodes are attached (AD8232 lead-off
// pins) and the signal sits near the 1.65 V bias. They are buffered in RAM
// and written to the card every 3 seconds.
//
// LEDs:
//   Green  (GPIO25): on while the device is powered. Blinks slowly if the
//                    SD card is missing or cannot be mounted.
//   Yellow (GPIO33): blinks 5 times when the SD card is ready, then lights
//                    briefly during each write to the card.

// Pin definitions
const int adcPin = 34;         // ADC pin (GPIO34, ADC1_CHANNEL_6), MCP602 buffer output
const int loPlusPin = 26;      // AD8232 LO+ (lead-off detection)
const int loMinusPin = 27;     // AD8232 LO- (lead-off detection)
const int greenLedPin = 25;    // Green LED (system on)
const int statusLedPin = 33;   // Yellow LED (SD ready and SD writes)
const int sdCsPin = 5;         // SD card chip select (SCK 18, MISO 19, MOSI 23)

// SD card and file system libraries
#include "FS.h"
#include "SD.h"
#include <SPI.h>

// Sampling parameters
const int samplingRate = 256;                         // Sampling rate in Hz
const unsigned long samplingPeriodUs = 1000000UL / samplingRate;  // 3906 us
const int countdownSeconds = 30;                      // Settling time before recording

// Timing parameters for electrode check, status display and SD writes
const unsigned long electrodeCheckInterval = 500000; // Check electrodes every 500 ms
const unsigned long dataDisplayInterval = 1000000;   // Print status every 1 s
const unsigned long debouncePeriodUs = 100000;       // Electrodes must read connected for 100 ms
const unsigned long sdWriteInterval = 3000000;       // Write to SD card every 3 s

// Voltage validation parameters
const float expectedBiasVoltage = 1.65; // Expected bias voltage at the ADC input
const float voltageTolerance = 0.2;     // Valid range 1.45 V to 1.85 V (1 s average)

// Buffers for averaging and SD storage
const int samplesPerSecond = samplingRate;
float voltageBuffer[samplesPerSecond];      // Last second of voltages, for the bias check
const int sdBufferSize = 3 * samplingRate;  // 3 seconds of data (768 samples)
uint16_t sdAdcBuffer[sdBufferSize];         // Primary buffer for SD storage
unsigned long sdTimeStamps[sdBufferSize];   // millis() of each sample
uint16_t sdAdcBuffer2[sdBufferSize / 4];    // Secondary buffer (0.75 s) used while the primary is full
unsigned long sdTimeStamps2[sdBufferSize / 4];
int bufferIndex = 0;
int sdBufferIndex = 0;
int sdBufferIndex2 = 0;

// File path for SD card
const char fname[] = "/eegdata.csv";

// Timing variables
unsigned long lastSampleTime = 0;
unsigned long lastElectrodeCheckTime = 0;
unsigned long lastDataDisplayTime = 0;
unsigned long lastSdWriteTime = 0;
unsigned long lastConnectedTime = 0;
bool electrodesConnected = false;
bool electrodesValid = false;

void blinkForever(int pin, int periodMs) {
  while (1) {
    digitalWrite(pin, HIGH);
    delay(periodMs);
    digitalWrite(pin, LOW);
    delay(periodMs);
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(loPlusPin, INPUT);
  pinMode(loMinusPin, INPUT);
  pinMode(greenLedPin, OUTPUT);
  pinMode(statusLedPin, OUTPUT);
  digitalWrite(greenLedPin, HIGH);
  digitalWrite(statusLedPin, LOW);

  analogReadResolution(12);  // 0-4095 over the default 0-3.3 V input range

  // Initialize SD card
  if (!SD.begin(sdCsPin)) {
    Serial.println("Card Mount Failed");
    blinkForever(greenLedPin, 500);
  }
  if (SD.cardType() == CARD_NONE) {
    Serial.println("No SD card attached");
    blinkForever(greenLedPin, 500);
  }
  Serial.println("SD card initialized");

  // Create the CSV with its header, or append to an existing recording
  if (!SD.exists(fname)) {
    writeFile(SD, fname, "time_ms,adc_value\n");
  } else {
    Serial.println("eegdata.csv exists, new samples will be appended");
  }

  // Confirm the SD card is ready with 5 blinks
  for (int i = 0; i < 5; i++) {
    digitalWrite(statusLedPin, HIGH);
    delay(200);
    digitalWrite(statusLedPin, LOW);
    delay(200);
  }

  // Let the signal settle before recording
  Serial.println("Recording starts in 30 seconds. Stay still to establish a baseline.");
  for (int i = countdownSeconds; i > 0; i--) {
    Serial.print("Time left: ");
    Serial.print(i);
    Serial.println(" s");
    delay(1000);
  }
  Serial.println("Recording started");

  for (int i = 0; i < samplesPerSecond; i++) voltageBuffer[i] = 0.0;

  unsigned long now = micros();
  lastSampleTime = now;
  lastElectrodeCheckTime = now;
  lastDataDisplayTime = now;
  lastSdWriteTime = now;
}

void loop() {
  unsigned long currentTime = micros();

  // Check electrode connection every 500 ms
  if (currentTime - lastElectrodeCheckTime >= electrodeCheckInterval) {
    bool loPlusLow = (digitalRead(loPlusPin) == LOW);
    bool loMinusLow = (digitalRead(loMinusPin) == LOW);

    if (loPlusLow && loMinusLow) {
      if (lastConnectedTime == 0) {
        lastConnectedTime = currentTime;
      } else if (currentTime - lastConnectedTime >= debouncePeriodUs) {
        electrodesConnected = true;
      }
    } else {
      electrodesConnected = false;
      lastConnectedTime = 0;
    }
    lastElectrodeCheckTime = currentTime;
  }

  // Sample the ADC at 256 Hz while the electrodes are connected
  if (electrodesConnected && (currentTime - lastSampleTime >= samplingPeriodUs)) {
    int adcValue = analogRead(adcPin);
    float voltage = (adcValue / 4095.0) * 3.3;

    voltageBuffer[bufferIndex] = voltage;
    bufferIndex = (bufferIndex + 1) % samplesPerSecond;

    unsigned long timeMs = millis();
    if (sdBufferIndex < sdBufferSize) {
      sdAdcBuffer[sdBufferIndex] = adcValue;
      sdTimeStamps[sdBufferIndex] = timeMs;
      sdBufferIndex++;
    } else if (sdBufferIndex2 < sdBufferSize / 4) {
      sdAdcBuffer2[sdBufferIndex2] = adcValue;
      sdTimeStamps2[sdBufferIndex2] = timeMs;
      sdBufferIndex2++;
    }

    // Keep a steady 256 Hz grid. After a long pause (an SD write or a lead-off
    // period) restart the grid from now so samples are not taken in a burst.
    if (currentTime - lastSampleTime > 2 * samplingPeriodUs) {
      lastSampleTime = currentTime;
    } else {
      lastSampleTime += samplingPeriodUs;
    }
  }

  // Print status once per second and validate the bias level
  if (currentTime - lastDataDisplayTime >= dataDisplayInterval) {
    if (electrodesConnected) {
      float sum = 0.0;
      for (int i = 0; i < samplesPerSecond; i++) sum += voltageBuffer[i];
      float averageVoltage = sum / samplesPerSecond;

      electrodesValid = (averageVoltage >= expectedBiasVoltage - voltageTolerance &&
                         averageVoltage <= expectedBiasVoltage + voltageTolerance);
      Serial.print(electrodesValid ? "Average voltage (last 1 s): "
                                   : "Electrodes floating or not properly connected. Average voltage: ");
      Serial.print(averageVoltage, 4);
      Serial.print(" V, samples buffered: ");
      Serial.println(sdBufferIndex);
    } else {
      electrodesValid = false;
      Serial.println("No electrode connected");
    }
    lastDataDisplayTime = currentTime;
  }

  // Write to the SD card every 3 seconds
  if (currentTime - lastSdWriteTime >= sdWriteInterval) {
    if (electrodesValid) {
      digitalWrite(statusLedPin, HIGH);

      File eegFile = SD.open(fname, FILE_APPEND);
      if (!eegFile) {
        Serial.println("Failed to open file for appending");
      } else {
        for (int i = 0; i < sdBufferIndex; i++) {
          eegFile.print(sdTimeStamps[i]);
          eegFile.print(',');
          eegFile.println(sdAdcBuffer[i]);
        }
        for (int i = 0; i < sdBufferIndex2; i++) {
          eegFile.print(sdTimeStamps2[i]);
          eegFile.print(',');
          eegFile.println(sdAdcBuffer2[i]);
        }
        eegFile.close();
        Serial.print("Data saved to SD card: ");
        Serial.print(sdBufferIndex + sdBufferIndex2);
        Serial.println(" samples");
      }
      digitalWrite(statusLedPin, LOW);
    } else {
      Serial.println("SD write skipped: electrodes not valid, buffered samples discarded");
    }

    // Start the next 3-second block with empty buffers
    sdBufferIndex = 0;
    sdBufferIndex2 = 0;
    lastSdWriteTime = currentTime;
  }
}

void writeFile(fs::FS &fs, const char *path, const char *message) {
  Serial.printf("Writing file: %s\n", path);
  File file = fs.open(path, FILE_WRITE);
  if (!file) {
    Serial.println("Failed to open file for writing");
    return;
  }
  if (file.print(message)) {
    Serial.println("File written");
  } else {
    Serial.println("Write failed");
  }
  file.close();
}
