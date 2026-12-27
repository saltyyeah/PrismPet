# Hardware and bench checks

[PrismPet](../README.md) · [Engineering notes](../docs/engineering.md)

## Breadboard layout

![Top view of the aquarium build with the USB connector at the top](photos/wiring-top.jpg)

Use the USB cable at the top of the photo as a reference. The ESP32-S3 runs down the middle of the breadboard. The blue GY-521 sits at the upper left, and the display extends beyond the lower left edge. This photo shows the aquarium configuration. PulseDesk adds a MAX30102 on the same I²C bus.

### Signal map

The labels below follow the firmware pin assignments. Wire colors are incidental. Power and ground are omitted from the diagram.

~~~mermaid
flowchart LR
    MCU["ESP32-S3"] -->|"GPIO12 → SCL / SCK"| LCD["ST7789 · SPI"]
    MCU -->|"GPIO11 → SI / MOSI"| LCD
    MCU -->|"GPIO10 → CS"| LCD
    MCU -->|"GPIO9 → DC"| LCD
    MCU -->|"GPIO8 → RST"| LCD
    MCU ---|"GPIO4 SDA · GPIO5 SCL"| BUS["Shared I²C bus"]
    BUS --- IMU["GY-521"]
    BUS -.- PPG["MAX30102 · PulseDesk only"]
~~~

## Display first

The pin numbers below are ESP32-S3 GPIOs. The LCD uses SPI even when the breakout labels its clock pin SCL. The sensors use a separate I²C clock on GPIO5.

| ST7789 label | ESP32-S3 connection |
| --- | --- |
| SCL / SCK | GPIO12 |
| SI / SDA / MOSI | GPIO11 |
| CS | GPIO10 |
| DC | GPIO9 |
| RST | GPIO8 |
| VCC and BL | 3.3 V on the reference display |
| GND | Common ground |

Check the voltage and backlight requirements of your particular breakout before wiring. Disconnect power before changing connections.

For a display-only check, open [ChristmasTree3D](../projects/ChristmasTree3D/firmware/ChristmasTree3D/ChristmasTree3D.ino). Set `VIEW = 3` for direct viewing. Send `t` at 115200 baud to trigger the particle effect. Without a motion sensor, the serial monitor may also report MPU retries. For prism viewing, restore `VIEW = 7` and check the reflected orientation.

### Optical alignment

![Front view of the aquarium seen through the prism with the LCD underneath](photos/prism-display.jpg)

The front edge of the display board is visible below the fish. Center the prism over the active area and look through the front face. For a quick orientation check, run FishWeather and read the time at the upper left. If the characters appear backward, check the VIEW setting before changing the wiring.

## Add the sensors

| Module | SDA | SCL | Purpose |
| --- | --- | --- | --- |
| GY-521 | GPIO4 | GPIO5 | Tap detection and tilt |
| MAX30102 | GPIO4 | GPIO5 | PulseDesk fingertip measurements |

Use a common ground and breakouts compatible with 3.3 V logic. The two sensors share the I²C bus in PulseDesk. The aquarium and tree expect the motion sensor at address 0x68.

1. Mount the GY-521 firmly on the base. With the device level, start WaveFish and wait for `READY`. Compare a physical tap with the serial command `f` to distinguish motion sensing from rendering.
2. If tilt is reversed, hold the right side down about 20 degrees and send `r`. Look for `RIGHT OK` before restarting.
3. For PulseDesk, add the MAX30102. Start a session with `1`, hold a fingertip still and send `0` to inspect the summary. These estimates have no clinical calibration.
4. AI Desk Monitor needs neither sensor. Use its [simulated data test](../projects/AI-DeskMonitor/README.md) before selecting real windows.
