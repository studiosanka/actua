// Host-side tests for the Actua core. No hardware needed: ./run.sh
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

#include "../src/core/dispatcher.h"
#include "../src/core/frame.h"
#include "../src/core/registry.h"
#include "../src/core/router.h"

using namespace actua;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                      \
    do {                                                              \
        g_checks++;                                                   \
        if (!(c)) {                                                   \
            g_fail++;                                                 \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);       \
        }                                                             \
    } while (0)

// ---------- mock transport ----------
struct Mock : Transport {
    const char* nm;
    std::deque<uint8_t> rx;
    std::vector<uint8_t> tx;
    explicit Mock(const char* n) : nm(n) {}
    const char* name() const override { return nm; }
    bool write(const uint8_t* d, size_t n) override { tx.insert(tx.end(), d, d + n); return true; }
    int read() override {
        if (rx.empty()) return -1;
        int b = rx.front();
        rx.pop_front();
        return b;
    }
    void inject(const Packet& p) {
        uint8_t w[MAX_WIRE];
        size_t n = packetToWire(p, w, sizeof w);
        rx.insert(rx.end(), w, w + n);
    }
    // Decode everything transmitted so far.
    std::vector<Packet> sent() {
        std::vector<Packet> out;
        StreamDecoder d;
        for (uint8_t b : tx) {
            Packet p;
            if (d.feed(b, p)) out.push_back(p);
        }
        return out;
    }
};

static Packet cmd(uint8_t src, uint8_t dst, uint16_t id, std::initializer_list<uint8_t> pl = {}, uint16_t seq = 1) {
    Packet p;
    p.type = Type::Cmd;
    p.src = src;
    p.dst = dst;
    p.id = id;
    p.seq = seq;
    for (uint8_t b : pl) p.payload[p.len++] = b;
    return p;
}

// ---------- tests ----------
static void testCrc() {
    const uint8_t s[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(crc16(s, sizeof s) == 0x29B1);  // standard CRC-16/CCITT-FALSE check value
}

static void testCobs() {
    // Known vectors from the COBS paper.
    const uint8_t a[] = {0x00};
    uint8_t e[700], d[700];
    CHECK(cobsEncode(a, 1, e) == 2 && e[0] == 1 && e[1] == 1);
    const uint8_t b[] = {0x11, 0x22, 0x00, 0x33};
    CHECK(cobsEncode(b, 4, e) == 5 && e[0] == 3 && e[1] == 0x11 && e[2] == 0x22 && e[3] == 2 && e[4] == 0x33);

    // Round trip across the 254-byte block boundary, with and without zeros.
    for (size_t n : {0u, 1u, 253u, 254u, 255u, 256u, 508u, 600u}) {
        for (int zeros = 0; zeros < 2; zeros++) {
            std::vector<uint8_t> in(n);
            for (size_t i = 0; i < n; i++) in[i] = zeros ? (uint8_t)(i % 7 == 0 ? 0 : i) : (uint8_t)(1 + i % 250);
            size_t w = cobsEncode(in.data(), n, e);
            for (size_t i = 0; i < w; i++) CHECK(e[i] != 0);
            size_t r = cobsDecode(e, w, d);
            CHECK(r == n);
            CHECK(n == 0 || memcmp(d, in.data(), n) == 0);
        }
    }
    const uint8_t bad[] = {5, 1, 2};  // promises 4 bytes, has 2
    CHECK(cobsDecode(bad, 3, d) == 0);
}

static void testFrameRoundTrip() {
    Packet p = cmd(0, 2, 0x1234, {0, 1, 2, 0, 255});
    p.flags = FLAG_ERROR;
    uint8_t w[MAX_WIRE];
    size_t n = packetToWire(p, w, sizeof w);
    CHECK(n > 0 && w[n - 1] == 0);
    for (size_t i = 0; i + 1 < n; i++) CHECK(w[i] != 0);

    StreamDecoder d;
    Packet q;
    bool got = false;
    for (size_t i = 0; i < n; i++) got = d.feed(w[i], q);
    CHECK(got);
    CHECK(q.type == Type::Cmd && q.src == 0 && q.dst == 2 && q.id == 0x1234 && q.seq == 1);
    CHECK(q.flags == FLAG_ERROR && q.len == 5 && memcmp(q.payload, p.payload, 5) == 0);

    // maximum payload
    Packet big;
    big.len = MAX_PAYLOAD;
    for (size_t i = 0; i < MAX_PAYLOAD; i++) big.payload[i] = (uint8_t)(i * 37);
    n = packetToWire(big, w, sizeof w);
    CHECK(n > 0 && n <= MAX_WIRE);
    got = false;
    for (size_t i = 0; i < n; i++) got = d.feed(w[i], q);
    CHECK(got && q.len == MAX_PAYLOAD && memcmp(q.payload, big.payload, MAX_PAYLOAD) == 0);

    // capacity too small
    CHECK(packetToWire(p, w, 5) == 0);
}

static void testDecoderResilience() {
    Packet p = cmd(0, 2, CMD_PING, {9, 8, 7});
    uint8_t w[MAX_WIRE];
    size_t n = packetToWire(p, w, sizeof w);
    StreamDecoder d;
    Packet q;
    int count = 0;

    // garbage, then a good frame, then a corrupted frame, then another good frame
    const uint8_t junk[] = {0x55, 0xAA, 0x13, 0x00, 0x00, 0x42, 0x00};  // partial junk is flushed by the next delimiter
    for (uint8_t b : junk) count += d.feed(b, q);
    for (size_t i = 0; i < n; i++) count += d.feed(w[i], q);
    CHECK(count == 1);

    std::vector<uint8_t> corrupt(w, w + n);
    corrupt[4] ^= 0x10;  // flip a bit in the body
    int before = count;
    for (uint8_t b : corrupt) count += d.feed(b, q);
    CHECK(count == before);
    CHECK(d.crcErrors() + d.badFrames() >= 1);

    for (size_t i = 0; i < n; i++) count += d.feed(w[i], q);
    CHECK(count == before + 1);

    // an overlong run of non-zero bytes must not overflow, and the decoder recovers
    for (int i = 0; i < 1000; i++) d.feed(0x41, q);
    d.feed(0x00, q);
    CHECK(d.overflows() >= 1);
    int c2 = 0;
    for (size_t i = 0; i < n; i++) c2 += d.feed(w[i], q);
    CHECK(c2 == 1);

    // wrong protocol version is rejected
    Packet v = cmd(0, 2, 1);
    uint8_t raw[MAX_PACKET];
    raw[0] = (uint8_t)((PROTO_VERSION + 1) << 4);
    raw[1] = 1; raw[2] = 0; raw[3] = 2; raw[4] = 1; raw[5] = 0; raw[6] = 1; raw[7] = 0;
    uint16_t crc = crc16(raw, 8);
    raw[8] = crc & 0xFF; raw[9] = crc >> 8;
    uint8_t e[MAX_WIRE];
    size_t en = cobsEncode(raw, 10, e);
    e[en++] = 0;
    int c3 = 0;
    for (size_t i = 0; i < en; i++) c3 += d.feed(e[i], q);
    CHECK(c3 == 0);
    (void)v;
}

// ---------- registry ----------
static uint16_t g_current = 800;
static float g_gain = 1.5f;
static uint8_t g_enable = 0;
static uint32_t g_uptime = 5;
static int g_changes = 0;
static uint16_t g_lastChanged = 0;

static Status cmdMove(const uint8_t* a, uint8_t n, uint8_t* r, uint8_t* rl) {
    if (n != 5) return Status::BadLength;
    float deg;
    memcpy(&deg, a + 1, 4);
    if (deg > 360.f) return Status::OutOfRange;
    r[0] = a[0];
    *rl = 1;
    return Status::Ok;
}

static void setupRegistry(Registry& reg) {
    reg.addParam({1, "motor.current_ma", ValType::U16, 100, 2000, "mA", PARAM_PERSIST | PARAM_LIVE, &g_current});
    reg.addParam({2, "ctl.gain", ValType::F32, 0, 10, "", PARAM_PERSIST, &g_gain});
    reg.addParam({3, "motor.enable", ValType::Bool, 0, 1, "", PARAM_LIVE, &g_enable});
    reg.addParam({4, "sys.uptime_s", ValType::U32, 0, 4294967295.0f, "s", PARAM_READONLY, &g_uptime});
    reg.addCommand({0x0100, "move_to", "axis:u8,deg:f32", cmdMove});
    reg.setOnChange([](const Param& p) { g_changes++; g_lastChanged = p.id; });
}

static void testRegistry() {
    Registry reg;
    setupRegistry(reg);
    CHECK(reg.paramCount() == 4 && reg.commandCount() == 1);

    Param dup{1, "x", ValType::U8, 0, 1, "", 0, &g_enable};
    CHECK(!reg.addParam(dup));                                         // duplicate id
    CHECK(!reg.addCommand({0x0005, "bad", "", cmdMove}));              // id reserved for system commands
    CHECK(!reg.addCommand({0x0100, "dup", "", cmdMove}));              // duplicate id

    uint8_t buf[4];
    size_t n = 0;
    CHECK(reg.get(1, buf, &n) == Status::Ok && n == 2 && (buf[0] | buf[1] << 8) == 800);
    CHECK(reg.get(99, buf, &n) == Status::UnknownId);

    uint16_t v = 1200;
    CHECK(reg.set(1, (uint8_t*)&v, 2) == Status::Ok && g_current == 1200);
    CHECK(g_changes == 1 && g_lastChanged == 1);
    v = 50;
    CHECK(reg.set(1, (uint8_t*)&v, 2) == Status::OutOfRange && g_current == 1200);
    v = 2001;
    CHECK(reg.set(1, (uint8_t*)&v, 2) == Status::OutOfRange);
    CHECK(reg.set(1, (uint8_t*)&v, 1) == Status::BadLength);
    CHECK(g_changes == 1);  // failed sets do not fire the hook

    float nanv = __builtin_nanf("");
    CHECK(reg.set(2, (uint8_t*)&nanv, 4) == Status::OutOfRange);
    float ok = 2.5f;
    CHECK(reg.set(2, (uint8_t*)&ok, 4) == Status::Ok && g_gain == 2.5f);

    uint8_t two = 2;
    CHECK(reg.set(3, &two, 1) == Status::OutOfRange);
    uint32_t u = 1;
    CHECK(reg.set(4, (uint8_t*)&u, 4) == Status::ReadOnly && g_uptime == 5);

    char json[2048];
    size_t jn = reg.schemaJson(json, sizeof json, "0.1.0", 2);
    CHECK(jn > 0 && jn == strlen(json));
    CHECK(strstr(json, "\"name\":\"motor.current_ma\"") != nullptr);
    CHECK(strstr(json, "\"name\":\"move_to\",\"args\":\"axis:u8,deg:f32\"") != nullptr);
    char tiny[40];
    CHECK(reg.schemaJson(tiny, sizeof tiny, "0.1.0", 2) == 0);  // too small is reported, not truncated
    FILE* f = fopen("schema_sample.json", "wb");
    if (f) { fwrite(json, 1, jn, f); fclose(f); }
}

// ---------- dispatcher ----------
static void testDispatcher() {
    Registry reg;
    g_current = 800;
    setupRegistry(reg);
    Dispatcher d(reg, 2, "0.1.0");
    Packet r;

    CHECK(!d.handle(cmd(0, 3, CMD_PING), r));  // not for this node
    Packet ev = cmd(0, 2, CMD_PING);
    ev.type = Type::Event;
    CHECK(!d.handle(ev, r));                    // only commands get replies

    CHECK(d.handle(cmd(0, 2, CMD_PING, {1, 2, 3}, 77), r));
    CHECK(r.type == Type::Reply && r.src == 2 && r.dst == 0 && r.seq == 77 && r.id == CMD_PING);
    CHECK(r.len == 4 && r.payload[0] == 0 && r.payload[3] == 3 && !(r.flags & FLAG_ERROR));

    CHECK(d.handle(cmd(0, 2, CMD_HELLO), r) && r.payload[0] == 0 && r.payload[1] == PROTO_VERSION && r.payload[2] == 2);
    CHECK(memcmp(r.payload + 3, "0.1.0", 5) == 0);

    CHECK(d.handle(cmd(0, 2, CMD_PARAM_GET, {1, 0}), r) && r.payload[0] == 0 && r.len == 3);
    CHECK((r.payload[1] | r.payload[2] << 8) == 800);
    CHECK(d.handle(cmd(0, 2, CMD_PARAM_GET, {99, 0}), r) && r.payload[0] == (uint8_t)Status::UnknownId && (r.flags & FLAG_ERROR));
    CHECK(d.handle(cmd(0, 2, CMD_PARAM_GET, {1}), r) && r.payload[0] == (uint8_t)Status::BadLength);

    CHECK(d.handle(cmd(0, 2, CMD_PARAM_SET, {1, 0, 0xB0, 0x04}), r) && r.payload[0] == 0 && g_current == 1200);
    CHECK(d.handle(cmd(0, 2, CMD_PARAM_SET, {1, 0, 0x10, 0x00}), r) && r.payload[0] == (uint8_t)Status::OutOfRange && g_current == 1200);

    uint8_t args[5] = {3};
    float deg = 90;
    memcpy(args + 1, &deg, 4);
    Packet mv = cmd(0, 2, 0x0100);
    memcpy(mv.payload, args, 5);
    mv.len = 5;
    CHECK(d.handle(mv, r) && r.payload[0] == 0 && r.len == 2 && r.payload[1] == 3);
    mv.len = 3;
    CHECK(d.handle(mv, r) && r.payload[0] == (uint8_t)Status::BadLength);
    CHECK(d.handle(cmd(0, 2, 0x0999), r) && r.payload[0] == (uint8_t)Status::UnknownId);

    // schema is readable in chunks and reassembles to valid text
    std::vector<char> got;
    size_t total = 0, off = 0;
    do {
        CHECK(d.handle(cmd(0, 2, CMD_SCHEMA_READ, {(uint8_t)(off & 0xFF), (uint8_t)(off >> 8)}), r));
        CHECK(r.payload[0] == 0);
        total = (size_t)(r.payload[1] | r.payload[2] << 8);
        got.insert(got.end(), r.payload + 3, r.payload + r.len);
        off = got.size();
    } while (off < total);
    got.push_back(0);
    CHECK(got.size() - 1 == total && got[0] == '{' && got[total - 1] == '}');
    CHECK(d.handle(cmd(0, 2, CMD_SCHEMA_READ, {0xFF, 0xFF}), r) && r.payload[0] == (uint8_t)Status::BadRequest);

    // broadcast: only PING is answered, so a bus of nodes does not all reply to a set
    CHECK(d.handle(cmd(0, ADDR_BROADCAST, CMD_PING), r));
    g_current = 800;
    CHECK(!d.handle(cmd(0, ADDR_BROADCAST, CMD_PARAM_SET, {1, 0, 0xB0, 0x04}), r));
    CHECK(g_current == 1200);  // but it is still applied
}

// ---------- router ----------
static void testRouterLocal() {
    Registry reg;
    setupRegistry(reg);
    Dispatcher d(reg, 2, "0.1.0");
    Router rt(d);
    Mock usb("usb");
    rt.addTransport(&usb);

    usb.inject(cmd(0, 2, CMD_PING, {5}, 9));
    rt.poll();
    auto out = usb.sent();
    CHECK(out.size() == 1 && out[0].type == Type::Reply && out[0].seq == 9 && out[0].payload[1] == 5);
}

static void testRouterGateway() {
    // Gateway node 1 with USB to the host and CAN to node 2.
    Registry reg;
    setupRegistry(reg);
    Dispatcher d(reg, 1, "0.1.0");
    Router rt(d);
    Mock usb("usb"), can("can");
    rt.addTransport(&usb);
    rt.addTransport(&can);

    // Host asks node 2. The gateway forwards to CAN and does not answer itself.
    usb.inject(cmd(0, 2, CMD_PING, {7}, 5));
    rt.poll();
    auto toCan = can.sent();
    CHECK(toCan.size() == 1 && toCan[0].dst == 2 && toCan[0].src == 0 && toCan[0].seq == 5);
    CHECK(usb.sent().empty());

    // Node 2's reply comes back on CAN addressed to the host. It must go out on USB only.
    Packet reply;
    reply.type = Type::Reply;
    reply.src = 2;
    reply.dst = 0;
    reply.seq = 5;
    reply.id = CMD_PING;
    reply.payload[0] = 0;
    reply.payload[1] = 7;
    reply.len = 2;
    can.tx.clear();
    can.inject(reply);
    rt.poll();
    auto toUsb = usb.sent();
    CHECK(toUsb.size() == 1 && toUsb[0].src == 2 && toUsb[0].dst == 0 && toUsb[0].payload[1] == 7);
    CHECK(can.sent().empty());

    // Now the route to node 2 is learned: a second request goes to CAN only (checked by flooding to a third link).
    // Host asks the gateway itself: answered on USB, nothing forwarded.
    usb.tx.clear();
    can.tx.clear();
    usb.inject(cmd(0, 1, CMD_PING, {1}, 6));
    rt.poll();
    CHECK(usb.sent().size() == 1 && can.sent().empty());

    // Broadcast from host: gateway answers a PING and also forwards it to CAN.
    usb.tx.clear();
    can.tx.clear();
    usb.inject(cmd(0, ADDR_BROADCAST, CMD_PING, {1}, 7));
    rt.poll();
    CHECK(usb.sent().size() == 1);
    CHECK(can.sent().size() == 1 && can.sent()[0].dst == ADDR_BROADCAST);

    // Locally generated event goes toward the host over the learned route.
    usb.tx.clear();
    can.tx.clear();
    Packet e;
    e.type = Type::Event;
    e.dst = 0;
    e.id = 0x0200;
    rt.send(e);
    CHECK(usb.sent().size() == 1 && usb.sent()[0].src == 1 && can.sent().empty());
}

static void testRouterBadBytes() {
    Registry reg;
    setupRegistry(reg);
    Dispatcher d(reg, 2, "0.1.0");
    Router rt(d);
    Mock usb("usb");
    rt.addTransport(&usb);
    for (int i = 0; i < 50; i++) usb.rx.push_back((uint8_t)(i * 31));
    usb.rx.push_back(0);
    usb.inject(cmd(0, 2, CMD_PING, {1}, 3));
    rt.poll();
    auto out = usb.sent();
    CHECK(out.size() == 1 && out[0].seq == 3);
}

int main() {
    testCrc();
    testCobs();
    testFrameRoundTrip();
    testDecoderResilience();
    testRegistry();
    testDispatcher();
    testRouterLocal();
    testRouterGateway();
    testRouterBadBytes();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
