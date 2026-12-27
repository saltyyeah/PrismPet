# Cyber Aquarium

[PrismPet](../../README.md) / [Wiring](../../hardware/README.md) / [Build settings](../../README.md#build) / [Engineering notes](../../docs/engineering.md)

Tilt the breadboard and the water follows. Tap the base and four pellets fall into the tank. Each fish chooses a pellet ahead of it, so the school splits up as it feeds.

<p align="center"><img src="assets/aquarium-overview-1.5x.gif" width="640" alt="From the Arduino sketch on the laptop to the running aquarium on the breadboard"></p>

## Two gestures from one accelerometer

| Tap to feed | Tilt to move the water |
| --- | --- |
| ![Food drops and fish approach it](assets/aquarium-tap.gif) | ![Water moves as the breadboard tilts](assets/aquarium-tilt-1.5x.gif) |
| A sharp acceleration change followed by a quiet sample triggers feeding. A second tap cannot interrupt a feeding cycle. | The firmware compares the current orientation with a level reference. Short ripples and the main wave settle at different rates. |

## Choose a sketch

| Sketch | What it runs |
| --- | --- |
| [WaveFish](firmware/WaveFish/WaveFish.ino) | Offline aquarium with layered reflections and underwater light beams. Start here to test the controls. |
| [FishWeather](firmware/FishWeather/FishWeather.ino) | The same gestures with a simplified water surface, local time and outdoor weather. |

Connect the GY-521 at address `0x68` to SDA GPIO4 and SCL GPIO5. Upload one sketch using the shared build settings. Start with the base level and open Serial Monitor at 115200 baud.

1. Wait for `READY`. Send `f` to test feeding independently of tap detection.
2. Tap the base. Look for `TAP` and wait for the pellets to clear before trying again.
3. If the water tilts the wrong way, hold the right side down about 20° and send `r`. The message `RIGHT OK` confirms the board saved the orientation.

## Weather overlay

<p align="center"><img src="assets/weather.jpg" width="320" alt="Clock at upper left and cloudy weather at 6 degrees Celsius at upper right"></p>

Before compiling FishWeather, copy [secrets.example.h](firmware/FishWeather/secrets.example.h) to `secrets.h` beside the sketch and enter your 2.4 GHz Wi-Fi credentials. The default location is Shanghai. Edit the coordinates in `WEATHER_URL` and the UTC offset in `configTime` separately.

A FreeRTOS task fetches [Open-Meteo](https://open-meteo.com/) data every 15 minutes and passes the latest text to the renderer through a queue. The display shows `WiFi...` while connecting and `Sync...` while setting the clock. After `No data`, the task retries in one minute.
