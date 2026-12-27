# Engineering notes

[PrismPet](../README.md) · [Wiring](../hardware/README.md)

## Separate tilt from impact

[WaveFish](../projects/CyberAquarium/firmware/WaveFish/WaveFish.ino) uses changes between adjacent accelerometer samples to detect taps. The water model uses orientation relative to a level reference. A saved rightward axis allows the same sketch to work with different sensor mounting angles.

**Bench check** — Tilt slowly and look for motion without pellets. Return to level and tap once. If taps are too frequent, increase `TAP_G` in small steps.

## Keep network delays out of the drawing loop

[FishWeather](../projects/CyberAquarium/firmware/FishWeather/FishWeather.ino) runs Wi-Fi connection, time synchronization and weather requests in a separate task. A single-slot queue holds the latest text for the display. The renderer can draw the aquarium while the network task waits.

**Bench check** — Start with the access point unavailable. Check whether feeding still works, then restore connectivity and watch the status change to a weather reading.

## Draw depth on a small screen

[ChristmasTree3D](../projects/ChristmasTree3D/firmware/ChristmasTree3D/ChristmasTree3D.ino) rotates points around a vertical axis. Two passes draw the far half before the near half. A time-dependent displacement scatters the points and returns them to the moving tree.

## Measure time at the sensor

[PulsePause](../projects/PulseDesk/firmware/PulsePause/PulsePause.ino) counts samples from the sensor FIFO to measure beat intervals. Averaging four samples at 400 samples per second produces one FIFO entry every 10 ms. This keeps LCD transfer time out of the interval calculation as long as samples are retained.

## Interpret window status carefully

The [Windows sender](../projects/AI-DeskMonitor/windows/SendChat.ps1) infers activity from visible controls. A stopped generation may reflect cancellation. The [receiver](../projects/AI-DeskMonitor/firmware/DeskChatLarge/DeskChatLarge.ino) returns to the connection page after seven seconds without updates. Use a trusted network because titles and status travel in plaintext.
