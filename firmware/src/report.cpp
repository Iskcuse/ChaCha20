/**
 * @file report.cpp
 */
#include "report.h"

#include <Arduino.h>
#include <PubSubClient.h>
#include <stdarg.h>

#include "config.h"

namespace {
PubSubClient *s_client = nullptr;
const char *s_topic = nullptr;
char s_buf[320];

void emit(bool forward, const char *fmt, va_list ap)
{
    vsnprintf(s_buf, sizeof(s_buf), fmt, ap);
    Serial.println(s_buf);

    if (forward && s_client != nullptr && s_topic != nullptr && s_client->connected()) {
        s_client->publish(s_topic, s_buf);
        s_client->loop();  // keep the connection serviced while we print a lot
    }
}
}  // namespace

namespace report {

void attachMqtt(PubSubClient *client, const char *topic)
{
    s_client = client;
    s_topic = topic;
}

void line(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(FORWARD_RESULTS_OVER_MQTT != 0, fmt, ap);
    va_end(ap);
}

void raw(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(FORWARD_RAW_ROWS_OVER_MQTT != 0, fmt, ap);
    va_end(ap);
}

}  // namespace report
