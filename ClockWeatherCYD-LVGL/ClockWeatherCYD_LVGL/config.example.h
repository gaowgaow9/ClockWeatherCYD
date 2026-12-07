#pragma once
// Optional: copy to config.local.h (ignored by Git) and set your broker/topics.
// Empty defaults disable MQTT. Current implementation uses unauthenticated TCP/1883.
static const char *MQTT_BROKER = "";
static const char *MQTT_TEMP_TOPIC = "";
static const char *MQTT_HUMIDITY_TOPIC = "";
