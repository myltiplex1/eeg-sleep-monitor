# EEG Sleep Monitor

<p align="center"><img src="docs/figures/device.jpg" width="45%"></p>

A low-cost, portable single-channel EEG recorder for sleep studies. An AD8232 and an MCP602 amplify and filter the EEG signal, and an ESP32 samples it at 256 Hz and stores it on a microSD card for offline analysis. The parts cost under 60 US dollars.

This repository contains the hardware and firmware. The recordings are analysed with [NeuroNap](https://github.com/myltiplex1/NeuroNap), a separate Gradio app that filters the signal, plots the frequency bands, scores sleep stages with YASA and explains the results through a retrieval-augmented language model.

<p align="center"><img src="docs/figures/block_diagram.jpg" width="65%"></p>

## Hardware

| Part | Role | Approx. cost (USD) |
|---|---|---|
| ESP32 | 12-bit ADC sampling at 256 Hz and SD card logging | 10 |
| AD8232 | First amplification stage (gain 100) with lead-off detection | 10 |
| MCP602 dual op-amp | Second stage: high-pass, re-bias, gain of 150 and low-pass | 1 |
| microSD card (8 GB, FAT32) and module | Offline storage | 5 |
| 3.7 V 1000 mAh Li-ion battery and charging circuit | Portable power | 20 |
| Ag/AgCl electrodes, cables, headband | Signal pick-up | 4 |
| Green and yellow LEDs | Status indicators | |

### Analog front end

EEG signals are only 10 to 100 µV, so the front end raises them by a total gain of about 15,000 (100 from the AD8232 and 150 from the MCP602) to fit the ESP32's 0 to 3.3 V input.

| Stage | Components | Result |
|---|---|---|
| AD8232 | Built-in instrumentation amplifier | Gain 100, output centred at 1.65 V |
| High-pass filter | 47 µF capacitor and 8.2 MΩ resistor | Removes the DC offset, cut-off about 0.4 Hz |
| Re-bias | MCP602 buffer with two 10 kΩ resistors between 3.3 V and GND | Centres the signal at 1.65 V |
| Amplifier and low-pass filter | MCP602 non-inverting stage, Rf = 330 kΩ, Rg = 2.2 kΩ, 15 nF across Rf | Gain about 150, cut-off about 32 Hz |
| Output buffer | Second MCP602 channel as a voltage follower | Isolates the filter from the ADC |

The resulting 0.4 to 32 Hz band keeps the delta, theta, alpha, sigma and beta activity used for sleep staging.

### Pin connections

| Module | Module pin | ESP32 pin |
|---|---|---|
| MCP602 output buffer | Output | GPIO34 (ADC) |
| AD8232 | LO+ / LO- | GPIO26 / GPIO27 |
| microSD module | CS / SCK / MISO / MOSI | GPIO5 / GPIO18 / GPIO19 / GPIO23 |
| Green LED (with series resistor) | Anode | GPIO25 |
| Yellow LED (with series resistor) | Anode | GPIO33 |

The AD8232, MCP602 and SD module run from the ESP32's 3.3 V and GND pins.

### Electrode placement

The recorder uses a single frontal-to-mastoid channel (Fz–A1) from the 10–20 system:

- **RA** at Fz, the centre of the forehead, held with a headband
- **LA** on the left mastoid, the bone just behind the left ear, held with medical tape
- **RL** (reference) on the right forehead above the eyebrow, held with the headband

Clean the skin before attaching the gel electrodes and route the cables so they do not pull when you move in your sleep.

## How it works

At power-up the green LED turns on and the firmware mounts the SD card. It creates `eegdata.csv` with the header `time_ms,adc_value`, or appends to the file if it already exists, and the yellow LED blinks five times to confirm the card is ready. A 30-second countdown then lets the signal settle before recording starts.

During recording the ESP32 reads the ADC every 3.906 ms (256 Hz). Samples are kept only while the AD8232 reports both electrodes attached and the one-second average stays between 1.45 V and 1.85 V, close to the 1.65 V bias. Valid samples are buffered in memory and written to the card every 3 seconds, and the yellow LED lights during each write. If the SD card is missing or cannot be mounted, the green LED blinks slowly.

Each line of `eegdata.csv` holds the time in milliseconds since power-up and the raw ADC count (0 to 4095). NeuroNap converts each count to microvolts with

```
EEG (µV) = (ADC × 3.3 / 4095 − mean bias) × 10⁶ / 15000
```

then resamples to 256 Hz, filters 0.5 to 30 Hz with a 50 Hz notch, splits the signal into 30-second epochs and scores each epoch as Wake, N1, N2, N3 or REM with YASA.

### Power

The system draws about 132 mA in total, which gives more than 7 hours of recording from a 1000 mAh battery.

## Results

A 2.99-hour overnight recording (2,755,847 samples, 358 epochs) was scored in NeuroNap. Sleep efficiency was 83.8% with a total sleep time of 150 minutes. Of the time in bed, 60.3% was scored as N2, 12.8% as N3, 5.9% as REM, 4.7% as N1 and 16.2% as Wake. The system has not been validated against clinical polysomnography.

## Repository structure

```
firmware/
  eeg_logger/      Main recording firmware (256 Hz to eegdata.csv)
  signal_check/    Streams the EEG input to the Serial Plotter for a quick check
docs/figures/      Images used in this README
```

## How to reproduce

1. **Build the front end.** Assemble the AD8232 and MCP602 stages with the component values above and wire everything to the ESP32 as shown in the pin table.
2. **Install the board package.** In the Arduino IDE, install the ESP32 board package from Espressif. The SD, FS and SPI libraries come with it.
3. **Check the signal.** Attach the electrodes, flash `firmware/signal_check`, open the Serial Plotter at 115200 baud and confirm the trace sits around 2048 and responds when you blink or clench your jaw.
4. **Prepare the card.** Format a microSD card as FAT32 and insert it.
5. **Record.** Flash `firmware/eeg_logger`, wait for the five yellow blinks and the 30-second countdown, then sleep with the device on battery power.
6. **Analyse.** Copy `eegdata.csv` from the card and load it into [NeuroNap](https://github.com/myltiplex1/NeuroNap) to view the waveforms, spectra and hypnogram.

## Publication

E. O. Soyinka and O. O. Ilori, "A Low-Cost EEG Sleep Monitoring System with YASA-Based Classification and LLM-Assisted Analysis," *Ife Journal of Information and Communication Technology*, vol. 8, 2024.

## Author

Enoch Soyinka, Department of Electronic and Electrical Engineering, Obafemi Awolowo University, under the supervision of Dr Olusoji O. Ilori.

## License

This project is released under the [MIT License](LICENSE).
