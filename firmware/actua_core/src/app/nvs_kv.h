#pragma once
// KvStore on the ESP32 NVS (Preferences), namespace "actua".
#include <Preferences.h>

#include "kv_store.h"

namespace actua {

class NvsKv : public KvStore {
public:
    bool begin() { return prefs_.begin("actua", false); }
    size_t get(const char* key, uint8_t* out, size_t cap) override {
        size_t n = prefs_.getBytesLength(key);
        if (n == 0 || n > cap) return 0;
        return prefs_.getBytes(key, out, n);
    }
    bool put(const char* key, const uint8_t* data, size_t n) override { return prefs_.putBytes(key, data, n) == n; }
    bool erase(const char* key) override { return prefs_.remove(key); }

private:
    Preferences prefs_;
};

}  // namespace actua
