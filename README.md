<h1 align="center">PrismPet</h1>
<p align="center"><strong>Four desktop experiments on one ESP32-S3 and a prism</strong></p>
<p align="center"><code>Embedded C++</code> · <code>FreeRTOS</code> · <code>SPI</code> · <code>I²C</code> · <code>Wi-Fi</code></p>
<p align="center"><a href="#hardware">Hardware</a> · <a href="#assembly">Assembly</a> · <a href="#applications">Applications</a> · <a href="#build">Build</a></p>

<p align="center"><img src="hardware/photos/breadboard.jpg" width="640" alt="PrismPet breadboard prototype with the ESP32-S3 behind the prism and LCD"></p>

A flat LCD draws a mirrored image. A prism turns it toward the viewer, making a school of fish appear to swim above the board. The same display also renders a rotating particle tree, plots a fingertip pulse signal and tracks activity in desktop chat windows.

## Hardware

| Component | Interface | Role |
| --- | --- | --- |
| ESP32-S3 N16R8 | USB · Wi-Fi | Runs one sketch at a time and buffers frames in PSRAM |
| ST7789 LCD · 240 × 240 | SPI | Displays each frame beneath the prism |
| Optical prism | Reflection | Redirects the image toward the viewer |
| GY-521 · MPU6050 | I²C | Detects taps and tilt in the aquarium, tree and pulse projects |
| MAX30102 | I²C | Samples red and infrared light for PulseDesk |

The prototype uses a solderless breadboard, jumper wires and a USB data cable. The AI monitor needs only the controller and display for a direct-view bench test.

## Assembly

| [01 · Connect the modules](hardware/README.md#breadboard-layout) | [02 · Align the prism](hardware/README.md#optical-alignment) |
| :---: | :---: |
| [![Overhead view of the controller, blue motion sensor and display wiring](hardware/photos/wiring-top.jpg)](hardware/README.md#signal-map) | [![Fish appear upright when viewed through the prism](hardware/photos/prism-display.jpg)](hardware/README.md#display-first) |
| The LCD uses SPI. Both sensors share GPIO4 and GPIO5 on the I²C bus. | Check the LCD directly with `VIEW = 3`, then switch to `VIEW = 7` for the prism. |

[Pin assignments and bench checks →](hardware/README.md)

## Applications

Select a title or image for the firmware, full demonstrations and setup instructions.

<table>
<tr>
<th width="50%"><a href="projects/CyberAquarium/README.md">Cyber Aquarium</a></th>
<th width="50%"><a href="projects/ChristmasTree3D/README.md">Christmas Tree 3D</a></th>
</tr>
<tr>
<td align="center"><a href="projects/CyberAquarium/README.md"><img src="assets/gallery/aquarium.gif" width="288" alt="Fish chasing food after a tap"></a></td>
<td align="center"><a href="projects/ChristmasTree3D/README.md"><img src="assets/gallery/tree.gif" width="288" alt="A rotating tree scattering into particles and regrouping"></a></td>
</tr>
<tr>
<td valign="top"><strong>Motion sensing</strong><br>Tilt the board to move the water. Tap to feed the fish. A second sketch adds live weather.</td>
<td valign="top"><strong>Real-time graphics</strong><br>Tap to scatter 1,924 points. The tree keeps rotating as the points return to their branches.</td>
</tr>
<tr>
<th><a href="projects/PulseDesk/README.md">PulseDesk</a></th>
<th><a href="projects/AI-DeskMonitor/README.md">AI Desk Monitor</a></th>
</tr>
<tr>
<td align="center"><a href="projects/PulseDesk/README.md"><img src="assets/gallery/pulse.gif" width="288" alt="Pulse waveform followed by a paused session summary"></a></td>
<td align="center"><a href="projects/AI-DeskMonitor/README.md"><img src="projects/AI-DeskMonitor/assets/prototype.jpg" width="384" alt="Earlier AI monitor prototype displaying a chat timer and weekly quota"></a></td>
</tr>
<tr>
<td valign="top"><strong>Optical signal processing</strong><br>Watch a fingertip pulse waveform and pause to review heart rate and estimated SpO₂. Educational use only.</td>
<td valign="top"><strong>Wireless communication</strong><br>Follow up to three ChatGPT windows over Wi-Fi. The photo shows an earlier layout. The current sketch uses a larger timer.</td>
</tr>
</table>

## System architecture

Each sketch uses a subset of these connections. The aquarium can fetch weather directly. The AI monitor receives updates from a Windows sender.

~~~mermaid
flowchart LR
    G[GY-521] -->|I2C| E[ESP32-S3]
    M[MAX30102] -->|I2C| E
    W[Windows sender] -->|UDP over Wi-Fi| E
    E <-->|HTTPS over Wi-Fi| O[Open-Meteo]
    E -->|SPI| L[ST7789]
    L -->|Mirrored image| P[Prism]
~~~

## Engineering challenges

| Question | Design choice |
| --- | --- |
| How can one sensor distinguish feeding from tilting? | Detect a brief acceleration change for taps and track orientation separately for the water surface. |
| How does the aquarium keep moving during weather requests? | A FreeRTOS task fetches weather and passes the latest reading through a single-slot queue. |
| How does the pulse monitor account for time spent drawing frames? | Count samples from the sensor FIFO to measure beat intervals while the buffer retains all samples. |
| What happens when the Windows sender stops? | The monitor returns to the connection screen after seven seconds without fresh data. |

[Read the implementation notes and bench checks →](docs/engineering.md)

## Build

1. In Arduino IDE, install ESP32 board support and LovyanGFX 1.3.1. PulseDesk also uses SparkFun MAX3010x Pulse and Proximity Sensor Library 1.1.2.
2. Select **ESP32S3 Dev Module**, **16 MB Flash**, **Huge APP (3 MB)** and **OPI PSRAM**.
3. Open one sketch under its project's firmware folder. For FishWeather or DeskChatLarge, copy `secrets.example.h` to `secrets.h` beside the sketch and enter local 2.4 GHz Wi-Fi credentials.
4. Verify and upload. Uploading replaces the previous sketch on the board. Follow the project's first-run instructions.

## Reuse

PrismPet is source-available for noncommercial use. See the [license](LICENSE) for attribution, redistribution and commercial permission. Third-party dependencies and weather data retain their respective terms.
