# AI Desk Monitor

[PrismPet](../../README.md) / [Wiring](../../hardware/README.md) / [Build settings](../../README.md#build) / [Engineering notes](../../docs/engineering.md)

Follow up to three ChatGPT windows on a separate display. One window gets a large elapsed timer. With two or three windows, the firmware switches to a compact row for each conversation.

<p align="center"><img src="assets/prototype.jpg" width="500" alt="Earlier prototype showing an active chat, elapsed time and weekly quota"></p>

*Earlier hardware demo. The included DeskChatLarge sketch uses a larger timer and a revised layout.*

## From a window to the display

| Stage | Implementation |
| --- | --- |
| Observe | [SendChat.ps1](windows/SendChat.ps1) inspects visible button labels and automation IDs in selected Windows chat windows. |
| Report | The sender transmits window titles, states, elapsed seconds and a weekly quota summary over UDP port 42817. |
| Render | [DeskChatLarge.ino](firmware/DeskChatLarge/DeskChatLarge.ino) advances the timer between packets and returns to the connection screen after seven seconds without fresh data. |

**Privacy.** Use a trusted LAN. The packets are unencrypted and unauthenticated. Titles can disclose project names. The sender does not include chat messages or account credentials in the display packets.

## Test the link first

Copy [secrets.example.h](firmware/DeskChatLarge/secrets.example.h) to `secrets.h` in the same folder and enter your 2.4 GHz Wi-Fi credentials. Upload DeskChatLarge and note its IPv4 address. No motion or pulse sensor is required.

On a Windows PC on the same network, open PowerShell in the [windows](windows/) directory. Replace the example address with the one shown on the display.

~~~powershell
powershell.exe -NoProfile -File .\SendChat.ps1 -Device 192.168.1.100 -TestLink
~~~

The test sends three simulated windows and an **82%** example quota. It exits before reading live windows or requesting account data.

## Monitor live windows

Run [Start.cmd](windows/Start.cmd), enter the address, then focus the desired chat window within five seconds. Leave the script running. Press Ctrl+C to stop it. For two windows, use the command below and select each in turn. Use `-Chats 3` for three.

~~~powershell
powershell.exe -NoProfile -File .\SendChat.ps1 -Device 192.168.1.100 -Chats 2
~~~

- **Working / Ended** indicate observed generation activity. Cancellation can also produce Ended.
- **Hidden / Unknown** can occur when a window is minimized or its controls change. Restore the window and keep the selected conversation visible.
- **WEEK** comes from the locally signed-in Codex account when available. The script normally checks about every two minutes. A dash pair means unavailable. **CACHED** marks a reading older than three minutes.
