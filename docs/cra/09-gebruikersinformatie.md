# 09 – Gebruikers- en installatie-informatie (concept)

| Veld | Waarde |
|---|---|
| Document-ID | CRA-09 |
| Versie | 0.1-draft |
| Datum | 2026-11-01 |
| Status | Concept handleiding – hardware UX nog te valideren |

## Veiligheids- en privacykenmerken (kort)

- Lokale installatie; geen cloud-bediening.  
- Wi-Fi via officiële **ESP BLE Provisioning**-app + code (PoP) op het scherm.  
- Automatische controle op goedgekeurde beveiligingsupdates; knoppen werken ook zonder internet.  
- Alleen gekoppelde Shelly-knoppen bedienen de warmtepomp.

## Benodigdheden

- Arduino Nesso N1 met deze firmware  
- Tot 5× Shelly BLU RC Button 4 ZB  
- Wi-Fi 2.4 GHz  
- Telefoon met [ESP BLE Provisioning (Android)](https://play.google.com/store/apps/details?id=com.espressif.provble) of [iOS](https://apps.apple.com/us/app/esp-ble-provisioning/id1473590141)  
- Warmtepomp bereikbaar via Modbus TCP op LAN  

## Wi-Fi instellen (eenmalig)

1. Zet Nesso aan. Bij eerste start (of na service-knop) verschijnt BLE-setup.  
2. Noteer **apparaatnaam** en **PoP** op het display (of QR).  
3. Open ESP BLE Provisioning → kies het apparaat → voer PoP in.  
4. Selecteer Wi-Fi-netwerk en wachtwoord.  
5. Bij succes verdwijnt BLE-setup; Nesso verbindt als station.  
6. Zigbee-knoppen zijn tijdens BLE-setup tijdelijk niet beschikbaar.

## Warmtepomp koppelen (Nesso-scherm)

1. Open **Menu** (KEY1 of KEY2) → **Warmtepomp**.  
2. Kies IP, poort of unit ID.  
3. Voer cijfers in met het touchscreen, of KEY2 = volgend cijfer en KEY1 = +1.  
4. Bevestig het veld, kies **Opslaan**.  
5. Modbus-registers zijn vast in firmware; niet via het scherm wijzigbaar.

## Shelly koppelen

1. Menu → **Zigbee-knoppen** → **Join openen**. Tijdens join pauzeert Wi-Fi.  
2. Op Shelly: 5× knop voor Zigbee join (zie Shelly-docs). Groen = op het netwerk.  
3. Daarna per knop Find & Bind: 2× kort + vasthouden tot paars, wacht op groen. Later opnieuw: **Binden**.  
4. Maximaal 5 knoppen. Kies **Wis 1 …** en bevestig met de groene knop.  
5. Groene knop sluit join of bind. Wi-Fi komt daarna terug. Knopdrukken verschijnen onderaan het scherm.

## Updates

Het apparaat zoekt periodiek naar goedgekeurde updates. Bij installatie kan een korte herstart volgen; knopbediening hervat na boot. Zonder internet blijven bestaande knopfuncties werken.

## Support einde

Bij naderen einde van de supportperiode informeert de fabrikant de gebruiker (**OPEN:** kanalen en periode).
