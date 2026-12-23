#include "dispatcher.h"

#include <string.h>

namespace actua {

static void fail(Packet& r, Status s) {
    r.payload[0] = (uint8_t)s;
    r.len = 1;
    if (s != Status::Ok) r.flags |= FLAG_ERROR;
}

bool Dispatcher::handle(const Packet& in, Packet& r) {
    if (in.type != Type::Cmd) return false;
    if (in.dst != node_ && in.dst != ADDR_BROADCAST) return false;
    handled_++;

    r = Packet();
    r.type = Type::Reply;
    r.src = node_;
    r.dst = in.src;
    r.seq = in.seq;
    r.id = in.id;
    fail(r, Status::Ok);

    switch (in.id) {
        case CMD_PING: {
            size_t n = in.len < MAX_PAYLOAD - 1 ? in.len : MAX_PAYLOAD - 1;
            memcpy(r.payload + 1, in.payload, n);
            r.len = (uint8_t)(1 + n);
            break;
        }
        case CMD_HELLO: {
            size_t fl = strlen(fw_);
            if (fl > 64) fl = 64;
            r.payload[1] = PROTO_VERSION;
            r.payload[2] = node_;
            memcpy(r.payload + 3, fw_, fl);
            r.len = (uint8_t)(3 + fl);
            break;
        }
        case CMD_SCHEMA_READ: {
            if (in.len != 2) { fail(r, Status::BadLength); break; }
            uint16_t off = (uint16_t)(in.payload[0] | (in.payload[1] << 8));
            if (off == 0 || schemaLen_ == 0) {
                schemaLen_ = reg_.schemaJson(schema_, sizeof(schema_), fw_, node_);
                if (schemaLen_ == 0) { fail(r, Status::CmdFailed); break; }
            }
            if (off > schemaLen_) { fail(r, Status::BadRequest); break; }
            size_t n = schemaLen_ - off;
            if (n > SCHEMA_CHUNK) n = SCHEMA_CHUNK;
            r.payload[1] = (uint8_t)(schemaLen_ & 0xFF);
            r.payload[2] = (uint8_t)(schemaLen_ >> 8);
            memcpy(r.payload + 3, schema_ + off, n);
            r.len = (uint8_t)(3 + n);
            break;
        }
        case CMD_PARAM_GET: {
            if (in.len != 2) { fail(r, Status::BadLength); break; }
            uint16_t pid = (uint16_t)(in.payload[0] | (in.payload[1] << 8));
            size_t n = 0;
            Status s = reg_.get(pid, r.payload + 1, &n);
            if (s != Status::Ok) { fail(r, s); break; }
            r.len = (uint8_t)(1 + n);
            break;
        }
        case CMD_PARAM_SET: {
            if (in.len < 3) { fail(r, Status::BadLength); break; }
            uint16_t pid = (uint16_t)(in.payload[0] | (in.payload[1] << 8));
            fail(r, reg_.set(pid, in.payload + 2, in.len - 2));
            break;
        }
        default: {
            const Command* c = reg_.findCommand(in.id);
            if (!c) { fail(r, Status::UnknownId); break; }
            uint8_t rl = 0;
            Status s = c->fn(in.payload, in.len, r.payload + 1, &rl);
            if (rl > MAX_PAYLOAD - 1) rl = MAX_PAYLOAD - 1;
            fail(r, s);
            if (s == Status::Ok) r.len = (uint8_t)(1 + rl);
            break;
        }
    }
    // A broadcast request must not be answered by every node at once.
    if (in.dst == ADDR_BROADCAST && in.id != CMD_PING) return false;
    return true;
}

}  // namespace actua
