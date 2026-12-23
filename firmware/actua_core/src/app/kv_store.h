#pragma once
#include <stddef.h>
#include <stdint.h>

namespace actua {

// Tiny byte-blob key/value store. The board implements it on NVS (nvs_kv.h); the host tests use a map.
class KvStore {
public:
    virtual ~KvStore() {}
    // Returns the number of bytes read (0 if the key does not exist or does not fit).
    virtual size_t get(const char* key, uint8_t* out, size_t cap) = 0;
    virtual bool put(const char* key, const uint8_t* data, size_t n) = 0;
    virtual bool erase(const char* key) = 0;
};

}  // namespace actua
