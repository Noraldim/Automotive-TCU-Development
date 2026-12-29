/**
 * @file tcu_config.h
 * @brief Build-time configuration. Every value can be overridden with -D.
 */
#ifndef TCU_CONFIG_H
#define TCU_CONFIG_H

/* ---- Identity ---------------------------------------------------------- */
#define TCU_SW_VERSION_STR      "1.2.0"
#ifndef TCU_SW_VERSION_NUM
#define TCU_SW_VERSION_NUM      10200u          /* major*10000+minor*100+patch */
#endif
#define TCU_HW_VERSION_STR      "TCU-HW-A1"
#ifndef TCU_DEFAULT_VIN
#define TCU_DEFAULT_VIN         "TCUDEM00000000001"
#endif
#ifndef TCU_SERIAL_STR
#define TCU_SERIAL_STR          "TCU-0001"
#endif

/* ---- Cloud ------------------------------------------------------------- */
#ifndef TCU_APN
#define TCU_APN                 "internet"
#endif
#ifndef TCU_MQTT_URI
#define TCU_MQTT_URI            "tcp://broker.example.com:1883"
#endif
#ifndef TCU_MQTT_USER
#define TCU_MQTT_USER           ""              /* empty = anonymous */
#endif
#ifndef TCU_MQTT_PASS
#define TCU_MQTT_PASS           ""
#endif
#ifndef TCU_MQTT_KEEPALIVE_S
#define TCU_MQTT_KEEPALIVE_S    60u
#endif
/** Demo key only. A production TCU uses an asymmetric signature and an HSM. */
#ifndef TCU_OTA_KEY
#define TCU_OTA_KEY             "demo-ota-key-change-me"
#endif

/* ---- Timing (ms) ------------------------------------------------------- */
#define TCU_TELEMETRY_ON_MS     5000u
#define TCU_TELEMETRY_OFF_MS    60000u
#define TCU_STATUS_TX_MS        500u
#define TCU_DIAG_PERIOD_MS      100u
#define TCU_SLEEP_DELAY_MS      120000u         /* ignition off -> sleep */
#define TCU_NVM_FLUSH_MS        10000u
#define TCU_OTA_CONFIRM_MS      600000u         /* trial image must get online */

/* ---- Thresholds -------------------------------------------------------- */
#define TCU_VBAT_LOW_MV         9000
#define TCU_VBAT_LOW_CLR_MV     9500
#define TCU_VBAT_HIGH_MV        16000
#define TCU_VBAT_HIGH_CLR_MV    15500
#define TCU_TEMP_MAX_DC         1050            /* 105.0 degC board temperature */

/* ---- Memory (small targets override these) ----------------------------- */
#ifndef TCU_STORE_DEPTH
#define TCU_STORE_DEPTH         120u            /* 10 min at 5 s */
#endif
#ifndef TCU_PAYLOAD_MAX
#define TCU_PAYLOAD_MAX         640u
#endif
#ifndef TCU_ISOTP_BUF
#define TCU_ISOTP_BUF           256u
#endif
#ifndef TCU_OTA_CHUNK
#define TCU_OTA_CHUNK           256u
#endif
#ifndef TCU_ENABLE_OTA
#define TCU_ENABLE_OTA          1
#endif

#endif /* TCU_CONFIG_H */
