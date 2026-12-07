#pragma once

// Replace with your 2.4 GHz Wi-Fi network credentials
#define WIFI_SSID     "YOUR_WIFI_SSID"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#define MDNS_HOSTNAME "furnace-controller"

// BigQuery Telemetry Ingestion (Cloud Run Function)
#define TELEMETRY_ENABLED      false
#define TELEMETRY_ENDPOINT_URL "https://us-central1-furnace-controller.cloudfunctions.net/telemetry-ingest"
#define TELEMETRY_API_KEY      "YOUR_TELEMETRY_API_KEY"
