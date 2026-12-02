"""Expose ESP32 framework libraries to third-party libraries' own sources."""

Import("env")

framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
for library in ("WiFi", "WiFiClientSecure", "HTTPClient"):
    env.Append(CPPPATH=[framework_dir + "/libraries/" + library + "/src"])

