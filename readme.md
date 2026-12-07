# Furnace Controller (Heil G96CTN0601714A1 & Wood Boiler Co-Controller)

ESP32-S3-DevKitC-1-N16R8 firmware and Google Cloud telemetry pipeline for monitoring and co-controlling a Heil `G96CTN0601714A1` gas furnace + Ion communicating thermostat alongside a hydronic wood boiler.

---

## 1. System Overview

- **MCU / Board**: ESP32-S3-DevKitC-1 (`esp32-s3-devkitc-1-n16r8`, 16 MB Flash, PSRAM disabled in `platformio.ini`).
- **RS-485 ABCD Bus (`src/abcd_bus.h`)**:
  - UART1 at `38400` baud 8N1 (`ABCD_BAUD_RATE`)
  - `RX`: GPIO `17` (`ABCD_UART_RX_PIN`)
  - `TX`: GPIO `18` (`ABCD_UART_TX_PIN`)
  - `DE/RE`: GPIO `21` (`ABCD_UART_DERE_PIN`)
- **Hydronic Water Sensors (`src/water_sensor.h`)**:
  - 1-Wire DS18B20 bus on GPIO `4` (`DS18B20_ONEWIRE_PIN`) for boiler supply/return water temperatures (falls back to simulation mode when no probes are attached).
- **Co-Controller State Machine (`src/controller.h`)**:
  - Modes: `0` Passive Sniffer Only, `1` Auto Wood Boiler Co-Controller, `2` Manual Blower Override, `3` Prototyping Simulation.

---

## 2. Secrets & Configuration

Local credentials live in `include/secrets.h` (gitignored). Copy `include/secrets.example.h` to `include/secrets.h` and configure:

- **Wi-Fi & mDNS**:
  - `WIFI_SSID`
  - `WIFI_PASSWORD`
  - `MDNS_HOSTNAME` (default `"furnace-controller"`)
- **BigQuery Telemetry**:
  - `TELEMETRY_ENABLED` (`true` / `false`)
  - `TELEMETRY_ENDPOINT_URL` (`"https://us-central1-furnace-controller.cloudfunctions.net/telemetry-ingest"`)
  - `TELEMETRY_API_KEY` (stored in Google Secret Manager as `telemetry-api-key`)

> Never commit `include/secrets.h` or print raw API keys / Wi-Fi passwords in logs.

---

## 3. Building & Flashing

### Build
```bash
pio run
```

### Flash via USB
```bash
pio run -t upload
```
*(Configured in `platformio.ini` for `/dev/cu.usbmodem5CE51935921` at `921600` baud; serial monitor at `115200` baud.)*

### Flash via ArduinoOTA (Wi-Fi)
```bash
python3 ~/.platformio/packages/framework-arduinoespressif32/tools/espota.py \
  -i furnace-controller.local -p 3232 \
  -f .pio/build/esp32-s3-devkitc-1-n16r8/firmware.bin
```

---

## 4. Operations & Diagnostics

- **Web Portal**: `http://furnace-controller.local/` (served by `g_webPortal`).
- **Fallback Setup AP**: `192.168.4.1` (auto-activates if STA Wi-Fi fails, or toggle manually via `ap on` / `ap off`).
- **Serial CLI (`115200` baud, `src/main.cpp`)**:
  - `help` — List all interactive commands
  - `status` — Print controller state, boiler water temps, room/setpoint temps, furnace stage, and ABCD bus stats
  - `wifi` — Print Wi-Fi STA, RSSI, IP, MAC, mDNS, OTA, and Fallback AP status
  - `telemetry` — Print BigQuery telemetry status (`enabled`, `sent_count`, `fail_count`, `last_http_code`, `last_error`)
  - `telemetry send` — Trigger an immediate out-of-band telemetry POST
  - `packets` — Print the 10 most recent ABCD RS-485 frames
  - `mode <0|1|2|3>` — Switch operating mode
  - `sim boiler <tempF>` / `sim room <tempF>` — Set bench simulation temperatures
  - `probe scan` / `probe read` / `probe write` — Send diagnostic ABCD bus frames
  - `reboot` — Schedule a clean soft reboot

---

## 5. Cloud Telemetry Pipeline

```
ESP32-S3 (Core 0 FreeRTOS task, 60s interval)
  └─► WiFiClientSecure (GTS Root R1 CA) + HTTPClient POST (X-API-Key)
        └─► Cloud Run Function (gen2, python312, us-central1)
            https://us-central1-furnace-controller.cloudfunctions.net/telemetry-ingest
              ├─ Validates X-Forwarded-For against ALLOWED_IP_CIDR (403 on mismatch)
              ├─ Validates X-API-Key via hmac.compare_digest (401 on mismatch)
              └─► BigQuery: furnace-controller.furnace_telemetry.telemetry_readings
                  (Partitioned by DATE(recorded_at), clustered by operating_status, furnace_stage)
```

Key files:
- `src/telemetry_client.h`, `src/telemetry_client.cpp` — FreeRTOS background task (`g_telemetryClient`)
- `cloud/bigquery/schema.sql` — BigQuery table DDL
- `cloud/telemetry_ingest/main.py` — `ingest_telemetry` HTTP handler
- `cloud/telemetry_ingest/requirements.txt` — Python dependencies
- `cloud/telemetry_ingest/tests/test_main.py` — Pytest unit tests
- `cloud/deploy.sh` — Schema + Cloud Run function deployment script

---

## 6. Cloud Operations & Maintenance

### Run Unit Tests
```bash
.venv/bin/python -m pytest cloud/telemetry_ingest/tests/test_main.py -v
```

### Deploy / Update Cloud Function & Schema
If your ISP public `/24` subnet changes, update `ALLOWED_IP_CIDR` (comma-separated CIDRs supported) and redeploy:
```bash
ALLOWED_IP_CIDR="216.26.121.0/24" ./cloud/deploy.sh
```

### Rotate API Key in Secret Manager
```bash
python3 -c 'import secrets; print(secrets.token_urlsafe(32), end="")' | \
  gcloud secrets versions add telemetry-api-key --data-file=- --project=furnace-controller
```
Then update `TELEMETRY_API_KEY` in `include/secrets.h` and re-flash the ESP32-S3.

### Query Recent Telemetry in BigQuery
```bash
bq query --project_id=furnace-controller --use_legacy_sql=false "
SELECT
  recorded_at,
  device_id,
  operating_status,
  furnace_stage,
  blower_speed,
  supply_temp_f,
  return_temp_f,
  room_temp_f,
  desired_room_temp_f,
  ion_setpoint_f
FROM \`furnace-controller.furnace_telemetry.telemetry_readings\`
ORDER BY recorded_at DESC
LIMIT 20"
```
