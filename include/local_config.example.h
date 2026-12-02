#pragma once

// Copy this file to local_config.h, then fill in your Wi-Fi and PC details.
// The car stays stopped until all three values are filled and the voice
// service sends its ready message.
#define CYBERTRACK_WIFI_SSID ""
#define CYBERTRACK_WIFI_PASSWORD ""
#define CYBERTRACK_VOICE_HOST ""
#define CYBERTRACK_VOICE_PORT 8765
#define CYBERTRACK_VISION_HOST CYBERTRACK_VOICE_HOST
#define CYBERTRACK_VISION_PORT 8766
