# Christmas Tree 3D

[PrismPet](../../README.md) / [Wiring](../../hardware/README.md) / [Build settings](../../README.md#build) / [Engineering notes](../../docs/engineering.md)

A tap breaks a rotating tree into **1,924 points**. The tree keeps turning as the points drift back into place, so the branches reappear at a new angle.

<p align="center"><img src="assets/burst.gif" width="420" alt="Tree lights scatter across the prism and return to the rotating tree"></p>

## Building depth on a flat LCD

| Through the prism | Inside the renderer |
| --- | --- |
| <img src="assets/tree.jpg" width="300" alt="Close view of the star, spiral ribbon and snow"> | **1,500 needles** fill five overlapping tiers.<br><br>**360 ribbon points** trace a spiral around the surface.<br><br>**64 bulbs** vary in brightness over time.<br><br>**82 snowflakes** move independently of the tree. |

In [ChristmasTree3D.ino](firmware/ChristmasTree3D/ChristmasTree3D.ino), `seedScene()` assigns each point a home position and a burst direction. Each frame rotates the points about the vertical axis and projects them onto a 240 × 240 canvas. Drawing the far half first lets brighter foreground points cover the back of the tree.

## Trigger the effect

1. Upload the sketch with the shared display settings. Use `VIEW = 7` for the prism or `3` to view the LCD directly.
2. Open Serial Monitor at 115200 baud and send `t`. This works even with the motion sensor disconnected.
3. Connect the GY-521 at `0x68` on SDA GPIO4 and SCL GPIO5 with power off. Power up and tap the base. The firmware ignores new triggers for three seconds.

If the serial command works but a tap does not, check the sensor mounting and wiring. The default `TAP_G` threshold is 0.18 g. Lower it for a gentler tap or raise it if desk vibrations trigger the effect.
