# PulseDesk

[PrismPet](../../README.md) / [Wiring](../../hardware/README.md) / [Build settings](../../README.md#build) / [Engineering notes](../../docs/engineering.md)

A fingertip sensor supplies red and infrared readings. The display plots a live pulse waveform and reports heart rate and estimated oxygen saturation. Tap the base to freeze a summary of the session.

<p align="center"><img src="assets/session.gif" width="420" alt="Live pulse waveform, loss of finger contact and the paused summary"></p>

**Educational prototype.** The readings have no clinical calibration and should not be used for diagnosis.

## Reading the display

| Monitoring | Paused |
| --- | --- |
| <img src="assets/live.jpg" width="300" alt="Live waveform below heart rate and oxygen estimates"> | <img src="assets/summary.jpg" width="300" alt="Paused display with averages, elapsed time and valid counts"> |
| A moving waveform shows the optical signal. Removing the finger clears the live trace while retaining session totals. | The display shows elapsed time and separate averages for accepted heart rate and oxygen readings. The next tap starts a fresh session. |

## How measurements reach the screen

[PulsePause.ino](firmware/PulsePause/PulsePause.ino) uses the sensor sample count to time beats. At 400 samples per second with four-sample averaging, each FIFO entry represents 10 ms. A screen refresh can delay a read without changing this interval, provided the FIFO does not overflow.

The oxygen calculation averages groups of four FIFO entries into 25 red/infrared pairs per second. It evaluates a four-second window once per second. The firmware rejects invalid results and checks the algorithm's heart rate against the beat detector. The two averages can therefore have different sample counts.

## Run a session

1. Install **SparkFun MAX3010x Pulse and Proximity Sensor Library 1.1.2** in addition to LovyanGFX. Connect the MAX30102 and GY-521 to the same I²C bus on SDA GPIO4 and SCL GPIO5.
2. Upload PulsePause. Tap once or send `1` at 115200 baud. Rest a fingertip on the optical sensor and hold still while the sample window fills.
3. Tap again or send `0` to review the summary. Record any values you want to keep before starting again.
