// Host-side tests for the parameter store (no hardware): ./run.sh
#include <stdio.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "../src/app/param_store.h"
#include "../src/core/registry.h"

using namespace actua;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                  \
    do {                                                          \
        g_checks++;                                               \
        if (!(c)) {                                               \
            g_fail++;                                             \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);   \
        }                                                         \
    } while (0)

struct MapKv : KvStore {
    std::map<std::string, std::vector<uint8_t>> m;
    bool failPut = false;
    size_t get(const char* k, uint8_t* out, size_t cap) override {
        auto it = m.find(k);
        if (it == m.end() || it->second.size() > cap) return 0;
        memcpy(out, it->second.data(), it->second.size());
        return it->second.size();
    }
    bool put(const char* k, const uint8_t* d, size_t n) override {
        if (failPut) return false;
        m[k] = std::vector<uint8_t>(d, d + n);
        return true;
    }
    bool erase(const char* k) override { return m.erase(k) > 0; }
};

// One "board": a registry with the same kind of parameters as main.cpp, wired to a store.
struct Board {
    uint8_t node = 1;
    uint16_t demo = 100;
    uint32_t uptime = 5;
    int hookCalls = 0;
    Registry reg;
    ParamStore store;
    static Board* self;
    explicit Board(KvStore& kv) : store(kv) {
        self = this;
        reg.addParam({1, "node", ValType::U8, 1, 254, "", PARAM_PERSIST | PARAM_LIVE, &node});
        reg.addParam({2, "uptime", ValType::U32, 0, 4294967295.0f, "", PARAM_READONLY, &uptime});
        reg.addParam({3, "demo", ValType::U16, 0, 1000, "", PARAM_PERSIST | PARAM_LIVE, &demo});
    }
    void boot() {
        store.loadAll(reg);
        reg.setOnChange([](const Param& p) { self->hookCalls++; self->store.save(p); });
    }
};
Board* Board::self = nullptr;

static Status setU16(Registry& r, uint16_t id, uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; return r.set(id, b, 2); }

int main() {
    MapKv kv;
    {   // first boot: nothing stored, defaults stay
        Board b(kv);
        b.boot();
        CHECK(b.node == 1 && b.demo == 100);
        CHECK(kv.m.empty());
        CHECK(setU16(b.reg, 3, 777) == Status::Ok);
        uint8_t n = 42; CHECK(b.reg.set(1, &n, 1) == Status::Ok);
        CHECK(kv.m.size() == 2);                // only the two persisted params were written
        CHECK(kv.m.count("p3") && kv.m.count("p1"));
        CHECK(b.hookCalls == 2);
    }
    {   // reboot: values come back, and loading does not write or call the hook
        Board b(kv);
        size_t before = kv.m.size();
        b.boot();
        CHECK(b.demo == 777 && b.node == 42);
        CHECK(b.hookCalls == 0 && kv.m.size() == before);
    }
    {   // read-only and out-of-range writes are not saved
        Board b(kv);
        b.boot();
        uint8_t u[4] = {1, 0, 0, 0};
        CHECK(b.reg.set(2, u, 4) == Status::ReadOnly);
        CHECK(setU16(b.reg, 3, 5000) == Status::OutOfRange);
        CHECK(b.demo == 777 && kv.m["p3"][0] == (777 & 0xFF));
        CHECK(!kv.m.count("p2"));
    }
    {   // a stale stored value (out of range after a firmware change, or wrong size) is ignored
        MapKv kv2;
        kv2.m["p3"] = {0x10, 0x27};              // 10000 > max 1000
        kv2.m["p1"] = {1, 2, 3};                 // wrong size
        Board b(kv2);
        CHECK(b.store.loadAll(b.reg) == 0);
        CHECK(b.demo == 100 && b.node == 1);
    }
    {   // a failing store is counted, and the value in RAM still changes
        MapKv kv3; kv3.failPut = true;
        Board b(kv3);
        b.boot();
        CHECK(setU16(b.reg, 3, 55) == Status::Ok);
        CHECK(b.demo == 55 && b.store.saveErrors() == 1);
    }
    {   // factory reset forgets persisted values only
        Board b(kv);
        CHECK(b.store.eraseAll(b.reg) == 2);
        CHECK(kv.m.empty());
        Board c(kv);
        c.boot();
        CHECK(c.demo == 100 && c.node == 1);
    }
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
