# ESP32-C3 probe for the YOCTOP YSG05A

Small PlatformIO firmware for the TENSTAR ROBOT ESP32-C3 SuperMini. It passively scans BLE advertisements and logs device name, address, signal strength, and the complete raw advertisement/scan-response payload to Serial at 115200 baud.

## Build and upload

1. Install PlatformIO in VS Code, or install the PlatformIO CLI.
2. Open this directory as the PlatformIO project.
3. Build/upload the `esp32-c3-supermini` environment.
4. Open Serial Monitor at 115200 baud.
5. Turn on the YSG05A near the board. Save the output, then press each button several times and note whether the payload changes.

The board's USB connector provides serial. No external wiring is required. The scan is passive: it does not pair, connect, or issue commands.

## Limits

This can reveal whether the YSG05A changes its BLE advertisements while idle or when keys are pressed. It cannot see GATT traffic exchanged after a connection is established. If the remote only sends button events over an active connection, the next step is to implement a client that behaves like the expected camera, discover the remote's GATT profile, and log its notifications/writes. We need that profile and the camera-side roles before safely forwarding button commands.

This probe is separate from `insta360_x5_ttgo`; it leaves the working TTGO firmware unchanged.
