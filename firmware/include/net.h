/**
 * @file net.h
 * @brief Wi-Fi + MQTT connection handling.
 */
#ifndef NET_H
#define NET_H

#include <PubSubClient.h>

namespace net {

/** Connect to Wi-Fi and the MQTT broker (settings from secrets.h). */
bool connect();

/** Reconnect if needed and service the MQTT client. Call often. */
void loop();

/** The shared MQTT client. */
PubSubClient &mqtt();

/** Build "bench/<DEVICE_ID>/<suffix>" into buf. */
const char *topic(char *buf, size_t bufLen, const char *suffix);

}  // namespace net

#endif  // NET_H
