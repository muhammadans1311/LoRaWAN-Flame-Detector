# Hardware

`kicad/` holds the KiCad 10 schematic of the node (XIAO ESP32-S3 + Wio-SX1262, KY-026 flame sensor, KY-012 buzzer with BC547C low-side driver).

The as-built wiring, with pin numbers and measured values, is in the main [README](../README.md#wiring) and in [`docs/images/wiring.png`](../docs/images/wiring.png). The KY-026 digital output (DO) is drawn in the schematic as an optional connection; the firmware uses only the analogue output on D5.
