#include "registry.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace actua {

size_t valTypeSize(ValType t) {
    switch (t) {
        case ValType::U8:
        case ValType::I8:
        case ValType::Bool: return 1;
        case ValType::U16:
        case ValType::I16: return 2;
        default: return 4;
    }
}

static const char* typeName(ValType t) {
    switch (t) {
        case ValType::U8: return "u8";
        case ValType::I8: return "i8";
        case ValType::U16: return "u16";
        case ValType::I16: return "i16";
        case ValType::U32: return "u32";
        case ValType::I32: return "i32";
        case ValType::F32: return "f32";
        default: return "bool";
    }
}

// Decode a little-endian value (host is little-endian: ESP32 and x86) into a double.
static double toNumber(ValType t, const uint8_t* b) {
    switch (t) {
        case ValType::U8:
        case ValType::Bool: return b[0];
        case ValType::I8: { int8_t v; memcpy(&v, b, 1); return v; }
        case ValType::U16: { uint16_t v; memcpy(&v, b, 2); return v; }
        case ValType::I16: { int16_t v; memcpy(&v, b, 2); return v; }
        case ValType::U32: { uint32_t v; memcpy(&v, b, 4); return v; }
        case ValType::I32: { int32_t v; memcpy(&v, b, 4); return v; }
        default: { float v; memcpy(&v, b, 4); return v; }
    }
}

bool Registry::addParam(const Param& p) {
    if (nParams_ >= MAX_PARAMS || findParam(p.id) || !p.ptr) return false;
    params_[nParams_++] = p;
    return true;
}

bool Registry::addCommand(const Command& c) {
    if (nCmds_ >= MAX_COMMANDS || c.id < 0x0100 || findCommand(c.id) || !c.fn) return false;
    cmds_[nCmds_++] = c;
    return true;
}

const Param* Registry::findParam(uint16_t id) const {
    for (size_t i = 0; i < nParams_; i++)
        if (params_[i].id == id) return &params_[i];
    return nullptr;
}

const Command* Registry::findCommand(uint16_t id) const {
    for (size_t i = 0; i < nCmds_; i++)
        if (cmds_[i].id == id) return &cmds_[i];
    return nullptr;
}

Status Registry::get(uint16_t id, uint8_t* out, size_t* outLen) const {
    const Param* p = findParam(id);
    if (!p) return Status::UnknownId;
    size_t n = valTypeSize(p->type);
    memcpy(out, p->ptr, n);
    *outLen = n;
    return Status::Ok;
}

Status Registry::set(uint16_t id, const uint8_t* in, size_t len) { return apply(id, in, len, true); }
Status Registry::setQuiet(uint16_t id, const uint8_t* in, size_t len) { return apply(id, in, len, false); }

Status Registry::apply(uint16_t id, const uint8_t* in, size_t len, bool notify) {
    const Param* p = findParam(id);
    if (!p) return Status::UnknownId;
    if ((p->flags & PARAM_READONLY) && notify) return Status::ReadOnly;
    if (len != valTypeSize(p->type)) return Status::BadLength;
    double v = toNumber(p->type, in);
    if (isnan(v) || v < p->min || v > p->max) return Status::OutOfRange;
    memcpy(p->ptr, in, len);
    if (notify && onChange_) onChange_(*p);
    return Status::Ok;
}

namespace {
struct Writer {
    char* b;
    size_t cap, n = 0;
    bool ok = true;
    void put(const char* fmt, ...) {
        if (!ok) return;
        va_list ap;
        va_start(ap, fmt);
        int w = vsnprintf(b + n, cap - n, fmt, ap);
        va_end(ap);
        if (w < 0 || (size_t)w >= cap - n) ok = false;
        else n += (size_t)w;
    }
};
}  // namespace

size_t Registry::schemaJson(char* out, size_t cap, const char* fwVersion, uint8_t nodeId) const {
    if (cap == 0) return 0;
    Writer w{out, cap};
    w.put("{\"proto\":%u,\"fw\":\"%s\",\"node\":%u,\"params\":[", (unsigned)1, fwVersion, (unsigned)nodeId);
    for (size_t i = 0; i < nParams_; i++) {
        const Param& p = params_[i];
        w.put("%s{\"id\":%u,\"name\":\"%s\",\"type\":\"%s\",\"min\":%.9g,\"max\":%.9g,\"unit\":\"%s\",\"flags\":%u}",
              i ? "," : "", (unsigned)p.id, p.name, typeName(p.type), (double)p.min, (double)p.max,
              p.unit ? p.unit : "", (unsigned)p.flags);
    }
    w.put("],\"cmds\":[");
    for (size_t i = 0; i < nCmds_; i++) {
        const Command& c = cmds_[i];
        w.put("%s{\"id\":%u,\"name\":\"%s\",\"args\":\"%s\"}", i ? "," : "", (unsigned)c.id, c.name,
              c.args ? c.args : "");
    }
    w.put("]}");
    return w.ok ? w.n : 0;
}

}  // namespace actua
