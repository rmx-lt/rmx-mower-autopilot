# Mower autopilot

[rmx-mower-autopilot](https://github.com/rmx-lt/rmx-mower-autopilot) is the firmware of the mower's autopilot board (Guition JC-ESP32P4-M3-DEV, ESP32-P4 + C6). It runs all of the mower firmware:

- Sensors, motion and blade control, and safety. It stops the mower by itself when the server's command acknowledgements or the link to the server are lost, and never relies on the server to stop the blades.
- All communications. It drives the SIM7600G-H modem through the gateway board's modem bridge ([Mower-Protocol §14](Mower-Protocol#14-bridge-link-uart)): esp_modem with CMUX and PPP, and the modem pins through the control channel. On top of that it runs MQTT over TLS to the server with the device key and certificate, the NTRIP client, firmware updates, and later a phone link through the C6.
- On MQTT the mower is one device: the autopilot publishes and receives the `mower/<name>/...` topics, and the gateway board has no MQTT connection ([Mower-Protocol](Mower-Protocol) §1, §3).

**Status:** the architecture of the first part is written: motors, blade, encoders, battery and the test sequences ([rmx-mower-autopilot#26](https://github.com/rmx-lt/rmx-mower-autopilot/issues/26)). The design is in [`.espstack/architecture/`](https://github.com/rmx-lt/rmx-mower-autopilot/tree/development/.espstack/architecture). The communications follow in [rmx-mower-autopilot#16](https://github.com/rmx-lt/rmx-mower-autopilot/issues/16).

**Reference code:** the full gateway firmware ran the communications on the gateway's ESP32 and was verified on hardware. The tag [`gateway-full-final`](https://github.com/rmx-lt/rmx-mower-gateway/tree/gateway-full-final) of rmx-mower-gateway keeps it, with its pages `Mower-Gateway-Server-Contract` (broker, TLS chain, ACL, firmware chunks) and `Mower-Gateway-Plan` (certificate dates, risks). The modem facts stay on [Mower-Gateway-SIM7600](Mower-Gateway-SIM7600) and [Mower-Gateway-PPP](Mower-Gateway-PPP).

## Related pages

- [Mower-Hardware](Mower-Hardware): the two boards and the bridge link between them
- [Mower-Gateway](Mower-Gateway): the modem bridge firmware on the T-SIM7600 board

## Work

The [Blade of Grass project board](https://github.com/orgs/rmx-lt/projects/1).
