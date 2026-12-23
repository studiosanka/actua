// Host simulator of a board: the real core on stdin/stdout, with the same parameters as src/app/main.cpp.
// Lets tools/actua_probe.py be tested end to end without hardware.  Persistence is in memory only.
#include <stdio.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "../src/app/param_store.h"
#include "../src/core/dispatcher.h"
#include "../src/core/router.h"

using namespace actua;

static uint8_t node = 7;
static uint32_t uptime = 3, crc = 0, bad = 0, heap = 200000;
static uint16_t demo = 100;
static uint8_t demoEn = 0;
static Registry reg;
static ParamStore* store;
static Dispatcher* disp;

static Status cmdOk(const uint8_t*, uint8_t, uint8_t*, uint8_t*) { return Status::Ok; }
static uint8_t streamHz = 0;
static Status cmdStream(const uint8_t* a, uint8_t n, uint8_t*, uint8_t*) { if (n != 1) return Status::BadLength; streamHz = a[0]; return Status::Ok; }

int main() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    struct Mem : KvStore {
        std::map<std::string, std::vector<uint8_t>> m;
        size_t get(const char* k, uint8_t* o, size_t c) override { auto i = m.find(k); if (i == m.end() || i->second.size() > c) return 0; memcpy(o, i->second.data(), i->second.size()); return i->second.size(); }
        bool put(const char* k, const uint8_t* d, size_t n) override { m[k] = std::vector<uint8_t>(d, d + n); return true; }
        bool erase(const char* k) override { return m.erase(k) > 0; }
    } mem;
    ParamStore ps(mem);
    Dispatcher d(reg, node, "sim");
    store = &ps; disp = &d;
    reg.addParam({1, "device.node_id", ValType::U8, 1, 254, "", PARAM_PERSIST | PARAM_LIVE, &node});
    reg.addParam({2, "device.uptime_s", ValType::U32, 0, 4294967295.0f, "s", PARAM_READONLY, &uptime});
    reg.addParam({3, "demo.value", ValType::U16, 0, 1000, "", PARAM_PERSIST | PARAM_LIVE, &demo});
    reg.addParam({4, "demo.enable", ValType::Bool, 0, 1, "", PARAM_PERSIST | PARAM_LIVE, &demoEn});
    reg.addParam({5, "link.crc_errors", ValType::U32, 0, 4294967295.0f, "", PARAM_READONLY, &crc});
    reg.addParam({6, "link.bad_frames", ValType::U32, 0, 4294967295.0f, "", PARAM_READONLY, &bad});
    reg.addParam({7, "device.free_heap", ValType::U32, 0, 4294967295.0f, "B", PARAM_READONLY, &heap});
    reg.addCommand({0x0100, "reboot", "", cmdOk});
    reg.addCommand({0x0101, "factory_reset", "", cmdOk});
    reg.addCommand({0x0140, "stream", "hz:u8", cmdStream});
    reg.setOnChange([](const Param& p) { store->save(p); if (p.id == 1) disp->setNodeId(node); });

    // The router polls non-blockingly, so hand it one byte at a time from a blocking stdin loop.
    struct OneByte : Transport {
        int pending = -1;
        const char* name() const override { return "stdio"; }
        bool write(const uint8_t* b, size_t n) override { fwrite(b, 1, n, stdout); fflush(stdout); return true; }
        int read() override { int c = pending; pending = -1; return c; }
    } ob;
    Router r2(d);
    r2.addTransport(&ob);
    for (;;) {
        int c = fgetc(stdin);
        if (c == EOF) break;
        ob.pending = c;
        r2.poll();
        if (streamHz && c == 0) {   // one fake stream packet after every received frame (the simulator has no clock)
            static uint32_t t = 0;
            Packet p;
            p.type = Type::Stream; p.src = node; p.dst = ADDR_HOST; p.id = 1; p.len = 23;
            t += 100; float pos = 12.5f, tgt = 90.0f, spd = -3.25f, chip = 41.5f;
            memcpy(p.payload, &t, 4); memcpy(p.payload + 4, &pos, 4); memcpy(p.payload + 8, &tgt, 4); memcpy(p.payload + 12, &spd, 4);
            p.payload[16] = 3; p.payload[17] = 1; memcpy(p.payload + 18, &chip, 4); p.payload[22] = 16;
            r2.send(p);
        }
    }
    return 0;
}
