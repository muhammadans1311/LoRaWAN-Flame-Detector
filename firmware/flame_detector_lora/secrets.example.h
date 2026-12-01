// Copy this file to secrets.h (same folder) and fill in the values from your
// TTN end device page. secrets.h is listed in .gitignore, so your keys never
// end up on GitHub.
//
// TTN device settings: LoRaWAN 1.1.0, RP002 Regional Parameters 1.0.4,
// Europe 863-870 MHz (SF9 for RX2), OTAA.
#pragma once
#include <stdint.h>

constexpr uint64_t kJoinEui = 0x0000000000000000ULL;   // all zeros is fine for TTN
constexpr uint64_t kDevEui  = 0x0000000000000000ULL;   // DevEUI from the TTN console (MSB)

// Root keys as 32 hex characters, no spaces (MSB, copy from the TTN console).
constexpr char kAppKeyHex[] = "00000000000000000000000000000000";
constexpr char kNwkKeyHex[] = "00000000000000000000000000000000";
