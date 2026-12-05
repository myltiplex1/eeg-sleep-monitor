// Signal check: streams the EEG input to the Arduino Serial Plotter at 256 Hz.
// Use it to confirm the electrodes and front end are working before recording.

const int EEG_PIN = 34;  // MCP602 buffer output
const uint32_t SAMPLE_PERIOD_US = 1000000UL / 256;

uint32_t nextSampleUs = 0;

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  delay(1000);
  nextSampleUs = micros();
}

void loop() {
  if ((int32_t)(micros() - nextSampleUs) < 0) return;
  nextSampleUs += SAMPLE_PERIOD_US;
  Serial.println(analogRead(EEG_PIN));  // 0-4095; about 2048 when centred at 1.65 V
}
