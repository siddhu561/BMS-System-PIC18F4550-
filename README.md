# PIC18F4550 Battery Management System

A 3S lithium-ion battery monitoring project built around the PIC18F4550. The design measures individual cell voltages, pack current, and temperature, with readings intended for a 16×2 LCD and serial telemetry.

## System overview

- **Cell voltages:** ADC inputs sense the cumulative battery tap voltages through resistor dividers. Cell voltages are calculated as `C1 = V1`, `C2 = V2 - V1`, and `C3 = V3 - V2`.
- **Current:** An ACS712-05B measures pack current.
- **Temperature:** 10 kΩ NTC thermistors are planned for cell temperature monitoring.
- **Display and telemetry:** The design includes a 16×2 LCD and UART output for battery readings and status.
- **Battery estimates:** State of charge (SOC), state of health (SOH), and power calculations are part of the firmware design.

## Repository structure

```text
fimware/
  main.c       PIC18F4550 XC8 firmware
PCB/           PCB design files
REPORT/        Project documentation
```

## Status

This repository is being assembled. `fimware/main.c` currently contains a placeholder; the verified firmware, PCB files, and report have not been added here yet. Cell balancing and electrical protection are design goals and should not be treated as implemented or validated until their circuits and tests are documented.
