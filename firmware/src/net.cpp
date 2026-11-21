/**
 * @file net.cpp
 */
#include "net.h"

#include <Arduino.h>
#include <WiFi.h>

#include "config.h"
#include "report.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing include/secrets.h - copy include/secrets.example.h to include/secrets.h and edit it."
#endif

namespace {
WiFiClient s_wifiClient;
PubSubClient s_mqtt(s_wifiClient);
char s_clientId[40];

bool connectMqtt()
{
    for (int attempt = 1; attempt <= 5; attempt++) {
        bool ok = (strlen(MQTT_USERNAME) > 0)
                      ? s_mqtt.connect(s_clientId, MQTT_USERNAME, MQTT_PASSWORD)
                      : s_mqtt.connect(s_clientId);
        if (ok) {
            // Send small packets immediately instead of waiting to batch them
            // (Nagle's algorithm would add up to ~200 ms to our latency numbers).
            s_wifiClient.setNoDelay(true);
            report::line("NET,mqtt_connected,%s:%d", MQTT_BROKER_HOST, MQTT_BROKER_PORT);
            return true;
        }
        // Print the broker address too: a wrong IP in secrets.h and a blocked
        // port both show up as state=-2 (TCP connect failed).
        report::line("NET,mqtt_connect_failed,host=%s:%d,state=%d,attempt=%d",
                     MQTT_BROKER_HOST, MQTT_BROKER_PORT, s_mqtt.state(), attempt);
        delay(2000);
    }
    return false;
}
}  // namespace

namespace net {

bool connect()
{
    snprintf(s_clientId, sizeof(s_clientId), "esp32-bench-%08lx",
             (unsigned long)(ESP.getEfuseMac() & 0xffffffffUL));

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    report::line("NET,wifi_connecting,%s", WIFI_SSID);

    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 20000) {
            report::line("NET,wifi_failed,status=%d", (int)WiFi.status());
            return false;
        }
        delay(250);
    }
    // Modem sleep saves power but adds tens of ms of latency; see config.h.
    WiFi.setSleep(WIFI_POWER_SAVE ? true : false);

    report::line("NET,wifi_connected,ip=%s,rssi=%d,channel=%d",
                 WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(), (int)WiFi.channel());
    report::line("META,wifi_rssi_dbm,%d", (int)WiFi.RSSI());
    report::line("META,wifi_power_save,%d", WIFI_POWER_SAVE);

    s_mqtt.setServer(MQTT_BROKER_HOST, MQTT_BROKER_PORT);
    s_mqtt.setBufferSize(MQTT_BUFFER_SIZE);
    s_mqtt.setKeepAlive(30);
    return connectMqtt();
}

void loop()
{
    if (WiFi.status() != WL_CONNECTED) {
        WiFi.reconnect();
        delay(500);
        return;
    }
    if (!s_mqtt.connected()) {
        connectMqtt();
    }
    s_mqtt.loop();
}

PubSubClient &mqtt()
{
    return s_mqtt;
}

const char *topic(char *buf, size_t bufLen, const char *suffix)
{
    snprintf(buf, bufLen, "bench/%s/%s", DEVICE_ID, suffix);
    return buf;
}

}  // namespace net
