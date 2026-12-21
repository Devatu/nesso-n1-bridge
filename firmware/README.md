# Firmware

Nesso N1 bridge: Zigbee-coördinator, Modbus TCP, BLE Wi-Fi, OTA A/B, installatie op het apparaat.

## Wat werkt

- Shelly-decoder, EUI-64 registry, autorisatie, dedup
- Compile-time action table
- Heatpump IP/poort/unit-ID validatie en invoer via touchscreen + KEY1/KEY2
- OTA-manifest parse + policy (HTTPS, board, no security downgrade)
- OTA A/B state helpers
- BLE Wi-Fi, STA, Zigbee join, Modbus, displaymenu, OTA-check/installatie op het scherm

Er is **geen** HTTP-portal en geen mDNS-installatiepagina.

## Productflow

1. **BLE** eenmalig Wi-Fi (Zigbee gepauzeerd). SoftAP niet primair.
2. **Menu > Warmtepomp** op de Nesso voor IP / poort / unit ID.
3. **Menu > Zigbee-knoppen** om join te openen; tik een gekoppelde knop om die te wissen.
4. **OTA A/B** naar inactive slot + rollback. Controleren/installeren via **Menu > Software-update**.

## Hosttests

```powershell
powershell -ExecutionPolicy Bypass -File firmware/test/run_host_tests.ps1
```

## Eerste flash + OTA A/B

Volledige checklist: **`docs/08-EERSTE-FLASH-EN-OTA.md`**.

### Arduino IDE

1. Boards Manager: `esp32` by Espressif **≥ 3.3.5** (doel 3.3.12).
2. Library Manager: `Arduino_Nesso_N1` 1.0.0.
3. Board: **Arduino Nesso N1**.
4. Zigbee Mode → **Zigbee ZCZR (coordinator/router)**.
5. Partition Scheme → **Zigbee ZCZR 4MB with spiffs** (dit is OTA A/B).
6. Open `firmware/nesso_n1_bridge/nesso_n1_bridge.ino`.
7. Hardware: `#define NESSO_ENABLE_HW 1` in `app_config.h`.

### Arduino CLI

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup_arduino_cli.ps1
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1
powershell -ExecutionPolicy Bypass -File scripts\flash_firmware.ps1 -Port COMx
```

FQBN: `esp32:esp32:arduino_nesso_n1:ZigbeeMode=zczr,PartitionScheme=zigbee_zczr`

### GitHub OTA

1. CI: `.github/workflows/ci.yml` (hosttests).
2. Release draft: `.github/workflows/release.yml` op tag `v*`.
3. Productie: signed manifest + `.bin` in Release assets; device HTTPS OTA naar inactive slot.
