// secrets.example.h
// Copy this file to secrets.h (same folder as the sketch) and fill in your own values.
// secrets.h is listed in .gitignore and must never be committed.

#pragma once

// Wi-Fi (used only if Ethernet is not available)
#define WIFI_SSID     "your-wifi-name"
#define WIFI_PASSWORD "your-wifi-password"

// AWS IoT Core endpoint (AWS IoT console > Settings > Device data endpoint)
#define AWS_ENDPOINT  "xxxxxxxxxxxxxx-ats.iot.<region>.amazonaws.com"

// Device certificate: contents of xxxx-certificate.pem.crt
const char DEVICE_CERT[] PROGMEM = R"EOF(
-----BEGIN CERTIFICATE-----
...
-----END CERTIFICATE-----
)EOF";

// Device private key: contents of xxxx-private.pem.key
const char PRIVATE_KEY[] PROGMEM = R"EOF(
-----BEGIN RSA PRIVATE KEY-----
...
-----END RSA PRIVATE KEY-----
)EOF";
