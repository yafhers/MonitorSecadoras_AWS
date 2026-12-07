<div align="center">

<img src="docs/banner.svg?v=1" alt="MonitorSecadoras - Dryer temperature monitoring on AWS IoT" width="100%">

![MCU](https://img.shields.io/badge/ESP32--S3-1a9e52?style=for-the-badge)
![Cloud](https://img.shields.io/badge/AWS_IoT-15803d?style=for-the-badge)
![Protocol](https://img.shields.io/badge/MQTT_+_TLS-166534?style=for-the-badge)
![Firmware](https://img.shields.io/badge/Arduino-14532d?style=for-the-badge)
![Altium](https://img.shields.io/badge/Altium_Designer-0f3d22?style=for-the-badge)

</div>

---

<img src="docs/assets/h-overview.svg?v=1" alt="Overview" width="100%">

**MonitorSecadoras** is a system that monitors the temperature of the dryers in a drying plant. A custom board installed at each dryer reads a type K thermocouple and the state of the dryer fan, and sends the data to **AWS IoT** over the network. A web platform shows the four dryers in real time, records their temperature, raises alarms and generates weekly reports.

It was designed and built for the thesis project of Julian Quiñones, a student at the Universidad Nacional Mayor de San Marcos. This repository shows the final board, its first version, the firmware, the web platform and the report tool.

- **Thermocouple reading** with a dedicated converter, one reading per second on the board.
- **Fan state** from an isolated 220 VAC input, shown as on or off for each dryer.
- **Connection over Ethernet, with Wi-Fi as a fallback.** The board reconnects by itself and returns to Ethernet when it is available again.
- **Reliable operation:** a battery-backed clock, an external watchdog and status LEDs.
- **Web platform** with a dashboard, temperature ranges, alarms, shifts, user roles and CSV export.
- **Weekly report** generated as an Access file.

<img src="docs/assets/h-how.svg?v=1" alt="How it works" width="100%">

<img src="docs/assets/architecture.svg?v=1" alt="MonitorSecadoras architecture, from the dryer to the web app" width="100%">

Each board reads the thermocouple through a MAX31856 and the fan signal through an isolated input, and timestamps the data with its clock. Every 60 seconds, or when the platform asks for it, the ESP32-S3 publishes a message to AWS IoT Core over MQTT with TLS, with the temperature, the fan state and the time of the sample. The platform stores the records, evaluates the alarms and serves the dashboard. The weekly report is downloaded from the platform and saved as an Access file.

<img src="docs/assets/h-specs.svg?v=1" alt="Key figures" width="100%">

| Block | Implementation (version 2) |
|---|---|
| Microcontroller | ESP32-S3-WROOM-1U-N8 |
| Temperature | Type K thermocouple, MAX31856 converter, 60 Hz noise filter |
| Digital inputs | 2 isolated 220 VAC inputs (the first one is the fan) |
| Output | Relay with NC, NO and common contacts |
| Network | Ethernet (W5500) and Wi-Fi |
| Cloud | AWS IoT Core, MQTT over TLS, one reading every 60 s or on request |
| Clock | MCP7940N real-time clock with battery backup |
| Supervision | TPL5010 external watchdog, PWR / NET / ERR LEDs |
| Power | From the mains through a 5 V module, with fuse, varistor and filter |
| Connections | USB-C, RS-485 terminal with 120 Ω jumper, I2C header |

<img src="docs/assets/h-hardware.svg?v=1" alt="Hardware" width="100%">

<p align="center">
  <img src="docs/photos/board-v2-top.jpg?v=1" alt="MonitorSecadoras version 2 board, top view" width="85%">
</p>

The final board is marked "MonitorSecadoras V2, Rev A, 10/2026". It integrates everything that the first version did with separate modules: the thermocouple converter, the Ethernet controller, the clock, the relay and the power supply.

<img src="docs/assets/h-web.svg?v=1" alt="Web platform" width="100%">

The platform has three access profiles (operator, supervisor and plant manager) and is in Spanish. The dashboard shows each dryer with its temperature, fan state, range and alarm state, and the records of the day, taken every 5 minutes plus the ones requested by the user. Each dryer has a detail view with a chart or a table and CSV export. The settings include the alarms (limit and time above it), the temperature ranges, the operators and the weekly shifts.

<p align="center">
  <img src="docs/web/web-1-login.jpg?v=1" alt="Login screen" width="49%">
  <img src="docs/web/web-2-dashboard.jpg?v=1" alt="Dashboard with the four dryers" width="49%">
</p>

<p align="center">
  <img src="docs/web/web-3-detail-chart.jpg?v=1" alt="Dryer detail with the temperature chart" width="49%">
  <img src="docs/web/web-4-detail-table.jpg?v=1" alt="Dryer detail with the records table" width="49%">
</p>

<p align="center">
  <img src="docs/web/web-5-config.jpg?v=1" alt="Alarm settings" width="70%">
</p>

<img src="docs/assets/h-evolution.svg?v=1" alt="Design evolution" width="100%">

The first version used a custom board with ready-made modules: an ESP32 development board, a thermocouple converter module and an Ethernet module, with a 5 V converter for the supply. Version 2 replaces them with a single board built around the ESP32-S3, with the MAX31856, the W5500, a real-time clock, a relay and an isolated mains supply.

<p align="center">
  <img src="docs/photos/pcb-v1-v2.jpg?v=1" alt="Bare boards of version 1 (green) and version 2 (black)" width="100%">
</p>

<p align="center">
  <img src="docs/photos/v1-bare.jpg?v=1" alt="Version 1 boards with the power module" width="49%">
  <img src="docs/photos/v1-progress.jpg?v=1" alt="Version 1 boards during assembly" width="49%">
</p>

<p align="center">
  <img src="docs/photos/v1-assembled.jpg?v=1" alt="Version 1 board assembled with its modules" width="60%">
</p>

<p align="center">
  <img src="docs/photos/v1-boards.jpg?v=1" alt="Batch of version 1 boards" width="30%">
  <img src="docs/photos/v1-testing.jpg?v=1" alt="Version 1 boards under test with Ethernet and thermocouple" width="30%">
</p>

<img src="docs/assets/h-firmware.svg?v=1" alt="Firmware and reports" width="100%">

The firmware is written in Arduino for the ESP32. Both versions are included:

- [`firmware/termocuplas_Julian_v2`](firmware/termocuplas_Julian_v2) is for the final board. It reads the MAX31856, the fan input and the clock, connects over Ethernet or Wi-Fi, publishes to AWS IoT and feeds the external watchdog.
- [`firmware/termocuplas_Julian`](firmware/termocuplas_Julian) is for the first version.

Each sketch has a `secrets.example.h`. To build it, copy it as `secrets.h` and fill in the Wi-Fi network, the AWS IoT endpoint and the device certificate and key. `secrets.h` is excluded from the repository. The Wi-Fi credentials, the endpoint and the device certificate and key of the real system are not published.

The [`access`](access) folder has a PowerShell tool that logs in to the platform, downloads the report of a week and creates an Access file with the data. It needs the Microsoft Access Database Engine. The address of the server is replaced by a placeholder in this copy.

<img src="docs/assets/h-safety.svg?v=1" alt="Safety" width="100%">

> **Warning: this board is connected to the mains voltage.** Dangerous voltages are present on the input side. Work on it only if you are qualified to do so, with the board disconnected, and install it inside a suitable enclosure. This repository is a project showcase and is provided without any warranty or certification.

<img src="docs/assets/h-structure.svg?v=1" alt="Repository structure" width="100%">

```
docs/
  banner.svg      Banner
  assets/         Section headers and diagram
  photos/         Boards, versions and assembly
  web/            Screens of the web platform
firmware/
  termocuplas_Julian_v2/   Final board
  termocuplas_Julian/      First version
access/           Weekly report tool for Access
```

The Altium project, Gerber files and bill of materials are not published.

<img src="docs/assets/h-credits.svg?v=1" alt="Credits" width="100%">

Designed and built by **Yafhers Mendoza** for the thesis project of Julian Quiñones, with his authorization to show it here.

**License:** to be defined. Until then, all rights reserved.

---

<div align="center">

Made by <a href="https://github.com/yafhers"><b>Yafhers Mendoza</b></a> · Electronic Engineer · FPGA · PCB Design · Embedded Systems

</div>
