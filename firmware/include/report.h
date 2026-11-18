/**
 * @file report.h
 * @brief Prints result rows as CSV to Serial (and optionally to MQTT).
 *
 * Every row starts with a record type, e.g.
 *   META,cpu_mhz,240
 *   CRYPTO,chacha20-poly1305,seal,64,200,...
 *   MQTT,aes128-gcm,256,...
 * Rows starting with "#COLUMNS" describe the columns of the next records.
 * analysis/analyze.py splits a log file by record type.
 */
#ifndef REPORT_H
#define REPORT_H

class PubSubClient;

namespace report {

/** Start forwarding rows to an MQTT topic (pass nullptr to stop). */
void attachMqtt(PubSubClient *client, const char *topic);

/** Summary row: Serial + MQTT (if attached and FORWARD_RESULTS_OVER_MQTT). */
void line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** Raw per-sample row: Serial, + MQTT only if FORWARD_RAW_ROWS_OVER_MQTT. */
void raw(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace report

#endif  // REPORT_H
