# PIC18F4550 Battery Management System

A 3S lithium-ion battery **monitoring prototype** built around the PIC18F4550. The firmware reads individual cell voltages, pack current, and one temperature sensor, and displays readings on a 16×2 LCD and over UART.

## Firmware

- **Cell voltages:** Reads the cumulative battery taps through resistor dividers and calculates `C1 = V1`, `C2 = V2 - V1`, and `C3 = V3 - V2`.
- **Current:** Reads an ACS712-05B and reports signed pack current and power.
- **Temperature:** Reads one 10 kΩ NTC through a 10 kΩ pull-up.
- **Display:** Rotates through seven LCD pages for cells, pack, current, power, temperature, and estimated SOC.
- **Telemetry:** Sends CSV lines at 9600 baud with cell voltages (mV), pack voltage (mV), current (mA), temperature (°C), estimated SOC (%), `NA` for SOH, and status.
- **Status:** Reports `NORMAL`, `WARNING`, `HIGH RISK`, or `SENSOR FAULT`. Status is informational; it does not disconnect a battery.

The source assumes a 20 MHz crystal, 5 V ADC reference, and 22 kΩ/10 kΩ dividers on all three taps. See the wiring notes and calibration constants at the top of [`fimware/main.c`](fimware/main.c) before connecting hardware. SOC is a rough voltage-based estimate; SOH has not been implemented. The firmware has not yet been compiled with XC8 or validated on the physical PCB.

## Repository structure

```text
fimware/
  main.c       PIC18F4550 XC8 monitoring firmware
PCB/           PCB design files (pending)
REPORT/        Project documentation (pending)
```

## Status

The monitoring firmware is committed as an untested prototype. Balancing, charge/discharge cutoff, and independent hardware protection have not been implemented. Do not connect this firmware to a lithium-ion pack as its sole safety system.
