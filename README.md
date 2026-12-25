# HB100 heart rate monitor

A contactless heart rate experiment: an HB100 Doppler module picks up chest movement, and an ESP32 estimates the pulse with an FFT and shows it on a web page.

> This is a student prototype, not a medical device. Do not use its readings for any health decision.

## Hardware

- ESP32 development board
- HB100 Doppler module with an amplifier stage (schematic not included here)
- Amplified signal to GPIO 34, within 0 to 3.3 V

## Setup

1. In the Arduino IDE, install ESP32 board support and the **arduinoFFT** library.
2. Put your Wi-Fi name and password in `heart_rate_monitor/heart_rate_monitor.ino`.
3. Upload, open the serial monitor at 115200 baud and visit the IP address it prints.

## How it works

- Samples at 100 Hz and analyses blocks of 512 samples (5.12 s) with a Hamming window.
- Takes the strongest frequency between about 59 and 117 BPM.
- Shows 0 when that peak is weak, and ignores jumps of more than 30% from the last reading.

## Limitations

- The FFT bins are about 11.7 BPM apart, so readings move in steps of that size.
- `MIN_PEAK_MAGNITUDE` depends on the amplifier and surroundings and needs tuning.
- Other movement in front of the sensor can be read as a pulse.
- After a wrong first reading, the 30% filter can reject correct ones until the signal drops out.
