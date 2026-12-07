#include "telemetry_client.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <stdio.h>
#include <string.h>

#include "abcd_bus.h"
#include "controller.h"
#include "network_mgr.h"
#include "secrets.h"
#include "water_sensor.h"

#ifndef TELEMETRY_ENABLED
#define TELEMETRY_ENABLED false
#endif

#ifndef TELEMETRY_ENDPOINT_URL
#define TELEMETRY_ENDPOINT_URL ""
#endif

#ifndef TELEMETRY_API_KEY
#define TELEMETRY_API_KEY ""
#endif

TelemetryClient g_telemetryClient;

static constexpr uint32_t TELEMETRY_INTERVAL_MS = 60000UL;
static constexpr uint32_t TELEMETRY_STACK_BYTES = 8192UL;
static constexpr uint32_t TELEMETRY_HTTP_TIMEOUT_MS = 10000UL;

// Google Trust Services Root R1 (GTS Root R1)
static const char* GTS_ROOT_R1_CA = R"EOF(
-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
)EOF";

void TelemetryClient::begin() {
    portENTER_CRITICAL(&m_mux);
    m_status.enabled = TELEMETRY_ENABLED && (strlen(TELEMETRY_ENDPOINT_URL) > 0);
    snprintf(m_status.last_error, sizeof(m_status.last_error), "%s",
             m_status.enabled ? "waiting_first_send" : "disabled");
    portEXIT_CRITICAL(&m_mux);

    if (!m_status.enabled) {
        Serial.println("[TELEMETRY] Disabled in secrets.h");
        return;
    }

    if (m_taskHandle == nullptr) {
        xTaskCreatePinnedToCore(
            taskEntry,
            "telemetry_task",
            TELEMETRY_STACK_BYTES,
            this,
            1,
            &m_taskHandle,
            0);
        Serial.println("[TELEMETRY] Background task started on Core 0 (60s interval)");
    }
}

void TelemetryClient::sendNow() {
    if (m_taskHandle != nullptr) {
        xTaskNotifyGive(m_taskHandle);
    }
}

TelemetryStatus TelemetryClient::getStatus() const {
    portENTER_CRITICAL(&m_mux);
    TelemetryStatus copy = m_status;
    portEXIT_CRITICAL(&m_mux);
    return copy;
}

void TelemetryClient::taskEntry(void* arg) {
    auto* self = static_cast<TelemetryClient*>(arg);
    self->taskLoop();
}

void TelemetryClient::taskLoop() {
    // Initial delay so Wi-Fi STA has time to associate after boot
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(15000));

    for (;;) {
        performSend();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TELEMETRY_INTERVAL_MS));
    }
}

void TelemetryClient::updateStatus(bool success, int httpCode, const char* errMsg) {
    const uint32_t now = millis();
    portENTER_CRITICAL(&m_mux);
    m_status.last_attempt_ms = now;
    m_status.last_http_code = httpCode;
    if (success) {
        m_status.sent_count++;
        m_status.last_success_ms = now;
        m_status.last_error[0] = '\0';
    } else {
        m_status.fail_count++;
        snprintf(m_status.last_error, sizeof(m_status.last_error), "%s",
                 errMsg != nullptr ? errMsg : "unknown_error");
    }
    portEXIT_CRITICAL(&m_mux);
}

void TelemetryClient::performSend() {
    if (WiFi.status() != WL_CONNECTED) {
        updateStatus(false, 0, "wifi_disconnected");
        return;
    }

    const WaterSensorStatus ws = g_waterSensor.getStatus();
    const AbcdTelemetry     bt = g_abcdBus.getTelemetry();
    const ControllerConfig  cc = g_controller.getConfig();
    const NetworkRuntimeStatus ns = g_netMgr.getStatus();

    char payload[768];
    const int len = snprintf(
        payload,
        sizeof(payload),
        "{"
        "\"device_id\":\"%s\","
        "\"uptime_sec\":%lu,"
        "\"using_simulation\":%s,"
        "\"operating_status\":\"%s\","
        "\"operating_mode\":\"%s\","
        "\"furnace_stage\":\"%s\","
        "\"blower_speed\":\"%s\","
        "\"blower_rpm\":%u,"
        "\"blower_airflow_cfm\":%u,"
        "\"blower_watts\":%.2f,"
        "\"supply_temp_f\":%.2f,"
        "\"return_temp_f\":%.2f,"
        "\"delta_t_f\":%.2f,"
        "\"supply_air_temp_f\":%.2f,"
        "\"room_temp_f\":%.2f,"
        "\"room_temp_valid\":%s,"
        "\"outside_temp_f\":%.2f,"
        "\"outside_temp_valid\":%s,"
        "\"desired_room_temp_f\":%.2f,"
        "\"ion_setpoint_f\":%.2f"
        "}",
        ns.mac_addr,
        (unsigned long)(millis() / 1000UL),
        ws.using_simulation ? "true" : "false",
        g_controller.getStateName(),
        g_controller.getOpModeName(),
        AbcdBusDriver::stageToName(bt.furnace_stage),
        AbcdBusDriver::fanModeToName(bt.ion_fan_mode),
        (unsigned)bt.blower_rpm,
        (unsigned)bt.furnace_airflow_cfm,
        bt.blower_watts,
        ws.supply_temp_f,
        ws.return_temp_f,
        ws.delta_t_f,
        bt.supply_air_temp_f,
        bt.room_temp_f,
        bt.room_temp_valid ? "true" : "false",
        bt.outdoor_temp_f,
        bt.outdoor_temp_valid ? "true" : "false",
        cc.comfort_setpoint_f,
        bt.ion_heat_setpoint_f);

    if (len <= 0 || static_cast<size_t>(len) >= sizeof(payload)) {
        updateStatus(false, 0, "payload_overflow");
        return;
    }

    WiFiClientSecure client;
    client.setCACert(GTS_ROOT_R1_CA);

    HTTPClient http;
    http.setTimeout(TELEMETRY_HTTP_TIMEOUT_MS);
    if (!http.begin(client, TELEMETRY_ENDPOINT_URL)) {
        updateStatus(false, 0, "http_begin_failed");
        return;
    }

    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-API-Key", TELEMETRY_API_KEY);

    const int httpCode = http.POST(reinterpret_cast<uint8_t*>(payload), static_cast<size_t>(len));
    if (httpCode >= 200 && httpCode < 300) {
        updateStatus(true, httpCode, "");
    } else if (httpCode > 0) {
        char errBuf[32];
        snprintf(errBuf, sizeof(errBuf), "http_%d", httpCode);
        updateStatus(false, httpCode, errBuf);
    } else {
        updateStatus(false, httpCode, http.errorToString(httpCode).c_str());
    }

    http.end();
}
