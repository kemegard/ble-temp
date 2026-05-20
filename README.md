# ble-temp

Freestanding nRF Connect SDK application for **nRF54L15 DK** that:

- Reads silicon die temperature
- Exposes temperature over BLE
- Exposes per-LED BLE controls for DK LEDs (ON/OFF)
- Prints periodic temperature and LED actions over UART

## BLE design

The app uses one custom 128-bit GATT service with:

- `Temperature` characteristic (UUID `...0001`)
  - Properties: **Read**, **Notify**
  - Value format: signed `int16`, centi-degrees Celsius (`°C x 100`, little-endian)
- `LED0..LED3` characteristics (UUIDs `...0010`..`...0013` when LEDs exist)
  - Properties: **Read**, **Write**
  - Payload: `0x00` = OFF, `0x01` = ON

## NCS 3.3.0 environment setup

1. Install prerequisites (Python, CMake, Ninja, dtc, west, SEGGER J-Link).
2. Initialize NCS 3.3.0 workspace:

   ```bash
   west init -m https://github.com/nrfconnect/sdk-nrf --mr v3.3.0 ncs
   cd ncs
   west update
   west zephyr-export
   pip install -r zephyr/scripts/requirements.txt
   ```

3. Copy this repository as `ncs/ble-temp` (or any app path in the workspace).

## Build (nRF54L15)

```bash
cd <ncs workspace>
west build -b nrf54l15dk/nrf54l15/cpuapp ble-temp
```

## Flash

```bash
west flash
```

## UART debug

Open serial output (for example with `nrfutil terminal`, PuTTY, or another serial terminal) and verify logs like:

- `Die temp: 24.56 C`
- `BLE LED1 -> ON`
- `BLE LED1 -> OFF`

## BLE test flow

1. Power and flash the DK.
2. Connect from smartphone BLE app (nRF Connect recommended).
3. Discover custom service/characteristics.
4. Read/enable notify on the temperature characteristic.
5. Write `00`/`01` to each LED characteristic and confirm LED state + UART log.
