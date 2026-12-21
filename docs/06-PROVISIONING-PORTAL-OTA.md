# 06 – BLE-provisioning, installatie op het Nesso-scherm, OTA A/B

Besluit 2026-12-21: de HTTP-/LAN-portal is verwijderd. Die pagina belastte de Nesso en hoort niet meer bij het productgedrag.  
Wi-Fi blijft BLE. Warmtepomp IP/poort/unit ID, Zigbee-join en OTA-bediening gebeuren op het apparaat (touchscreen + KEY1/KEY2).

CRA-mapping: `docs/07-CRA-CONTROLS.md`.

## Officiële BLE-client (onderzocht)

Installateurs gebruiken de **Espressif ESP BLE Provisioning**-app:

| Platform | App | Links |
|---|---|---|
| Android | ESP BLE Provisioning | [Google Play `com.espressif.provble`](https://play.google.com/store/apps/details?id=com.espressif.provble) |
| iOS | ESP BLE Provisioning | [App Store id 1473590141](https://apps.apple.com/us/app/esp-ble-provisioning/id1473590141) |
| Bron | Officiële Espressif repos | [esp-idf-provisioning-android](https://github.com/espressif/esp-idf-provisioning-android), [esp-idf-provisioning-ios](https://github.com/espressif/esp-idf-provisioning-ios) |
| Docs | Unified / Wi-Fi provisioning | [ESP-IDF provisioning](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/provisioning/provisioning.html) |

CLI-debug (ontwikkelaar): `esp_prov` — niet voor eindinstallateur.

### Installateur-stappen (UX)

1. Fysieke service-actie op Nesso (KEY1/KEY2 of menu) of first-boot unprovisioned.  
2. Display toont BLE-servicenaam (bijv. `PROV_NESSO_xx`) + **PoP** (en/of QR met die waarden).  
3. Open **ESP BLE Provisioning** → scan/selecteer device → voer PoP in.  
4. Kies Wi-Fi uit scanlijst → app stuurt credentials over beveiligde sessie.  
5. Device valideert STA; bij succes: BLE uit, Zigbee aan, PoP verdwijnt van display.  
6. Daarna **Menu > Warmtepomp** voor IP/poort/unit ID.

## Wat wel / niet

| Vraag | Besluit |
|---|---|
| Wi-Fi eenmalig | **Ja**, BLE + officiële Espressif-app |
| SoftAP primair | **Nee** (coexistence) |
| SoftAP fallback | Alleen Zigbee gepauzeerd + akkoord |
| Security 0 | **Verboden** (CRA) |
| Security minimum | **Sec 1 + niet-lege PoP** |
| Security doel | **Sec 2** wanneer core/app-pad op Nesso bewezen |
| Cloud portal | **Nee** |
| HTTP-/LAN-portal | **Nee** |
| Warmtepomp IP/poort/unit ID | **Ja**, op het Nesso-scherm |
| OTA A/B | **Ja** — signed, rollback |

## Flow

```
[KEY1/KEY2 of factory-unprovisioned]
        │
        ▼
  Zigbee pause ──► BLE (WiFiProv) + PoP op display
        │              ▲
        │              └── ESP BLE Provisioning app (PoP + Wi-Fi keuze)
        ▼
  STA validate ──► NVS credentials atomisch ──► BLE free ──► Zigbee resume
        │
        ▼
  Nesso-scherm (touch + KEY1/KEY2)
        ├── Menu > Warmtepomp: IP / poort / unit ID
        ├── Menu > Zigbee-knoppen: join openen/sluiten, knop wissen
        ├── Menu > Ventilatie-test
        └── Menu > Software-update: controleren + installeren

  OTA check: HTTPS GET signed channel-manifest → vergelijk version/security_version met NESSO_FW_VERSION
  Auto (boot+24u): check + auto_apply → inactive slot → verify → reboot → commit/rollback
  UI: check zonder automatische download vanaf het menu; installeren met de groene knop
```

Channel-URL: `NESSO_OTA_MANIFEST_URL` (publieke Release-asset; geen GitHub-token op device).

## BLE-eisen (CRA + product)

- Transport: `WIFI_PROV_SCHEME_BLE` (Arduino `WiFiProv` / ESP-IDF wifi_prov_mgr).  
- **Nooit** `WIFI_PROV_SECURITY_0`.  
- PoP: cryptografisch sterk, per apparaat of per sessie; timeout ≤ 10 min; niet loggen.  
- Credentials pas persistent na geslaagde STA; anders oude config behouden (secure-by-default / geen brick).  
- Na succes: `FREE_BTDM` / BLE-geheugen vrij.  
- Her-provision: alleen fysiek, niet via internet.  
- Tijdens sessie: Zigbee gepauzeerd; UI toont “knoppen tijdelijk uit”.

## Installatie-UI

Alleen lokaal op het apparaat.  
Toegestaan: heatpump IPv4, TCP-poort, unit ID 0–247, status, Zigbee service-acties, OTA-check/installatie.  
Verboden: Modbus-registereditor, cloud-URL besturing, permanente OTA-uitschakeling, HTTP-configuratiepagina.

## OTA A/B (CRA updatepad)

`otadata` + `ota_0`/`ota_1`. Signed manifest (ECDSA/RSA, niet Ed25519/mbedTLS). Monotone `security_version`. Rollback bij selftest-fail. NVS behouden. Geen eFuse anti-rollback zonder herstelplan. Geen GitHub-token op device.

## Open / BLOCKED

- Hardwarebewijs: Sec2 vs Sec1 met store-app op Nesso C6 + Arduino core.  
- Touch-coördinaten na `setRotation(1)` op echte Nesso.  
- Default Modbus-poort/unit-conventie (eigenaar).  
- SoftAP-fallback alleen na akkoord.  
- Rollback-bootloader op Nesso bewijzen.  
