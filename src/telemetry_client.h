#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdint.h>

struct TelemetryStatus {
    bool     enabled;
    uint32_t sent_count;
    uint32_t fail_count;
    int      last_http_code;
    uint32_t last_attempt_ms;
    uint32_t last_success_ms;
    char     last_error[64];
};

class TelemetryClient {
public:
    void begin();
    void sendNow();
    TelemetryStatus getStatus() const;

private:
    static void taskEntry(void* arg);
    void taskLoop();
    void performSend();
    void updateStatus(bool success, int httpCode, const char* errMsg);

    TaskHandle_t         m_taskHandle = nullptr;
    mutable portMUX_TYPE m_mux        = portMUX_INITIALIZER_UNLOCKED;
    TelemetryStatus      m_status{};
};

extern TelemetryClient g_telemetryClient;
