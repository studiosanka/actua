// Parameter and command registry: the single source of truth.
//
// Each parameter and command is declared once. The registry then provides:
//   - validated get/set over any transport,
//   - a change hook for persistence (NVS),
//   - a JSON schema the web UI reads to build its controls.
// Names must use only [a-z0-9._] so they can go into JSON without escaping.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace actua {

enum class Status : uint8_t {
    Ok = 0,
    UnknownId = 1,
    BadLength = 2,
    OutOfRange = 3,
    ReadOnly = 4,
    CmdFailed = 5,
    BadRequest = 6,
};

enum class ValType : uint8_t { U8, I8, U16, I16, U32, I32, F32, Bool };

constexpr uint8_t PARAM_PERSIST = 1;  // saved to NVS by the onChange hook
constexpr uint8_t PARAM_LIVE = 2;     // takes effect immediately, no reboot
constexpr uint8_t PARAM_READONLY = 4; // telemetry-style value, cannot be written

struct Param {
    uint16_t id;
    const char* name;
    ValType type;
    float min, max;
    const char* unit;
    uint8_t flags;
    void* ptr;  // storage, owned by the feature module
};

// args: raw request payload. reply: space for MAX_PAYLOAD-1 bytes. Returns a Status.
using CommandFn = Status (*)(const uint8_t* args, uint8_t argsLen, uint8_t* reply, uint8_t* replyLen);

struct Command {
    uint16_t id;
    const char* name;
    const char* args;  // schema text, e.g. "axis:u8,deg:f32,vmax:f32"
    CommandFn fn;
};

size_t valTypeSize(ValType t);

class Registry {
public:
    static constexpr size_t MAX_PARAMS = 64;
    static constexpr size_t MAX_COMMANDS = 32;

    bool addParam(const Param& p);      // false if full or the id is already used
    bool addCommand(const Command& c);  // false if full, id used, or id < 0x0100

    const Param* findParam(uint16_t id) const;
    const Command* findCommand(uint16_t id) const;

    // Writes valTypeSize bytes to out. out must hold at least 4 bytes.
    Status get(uint16_t id, uint8_t* out, size_t* outLen) const;
    Status set(uint16_t id, const uint8_t* in, size_t len);
    // Same checks as set() but does not call the change hook (used when restoring saved values at boot).
    Status setQuiet(uint16_t id, const uint8_t* in, size_t len);
    const Param* paramAt(size_t i) const { return i < nParams_ ? &params_[i] : nullptr; }

    // Called after every successful set (persistence, apply to hardware).
    void setOnChange(void (*fn)(const Param&)) { onChange_ = fn; }

    // JSON for the web UI. Returns bytes written (without NUL), or 0 if cap is too small.
    size_t schemaJson(char* out, size_t cap, const char* fwVersion, uint8_t nodeId) const;

    size_t paramCount() const { return nParams_; }
    size_t commandCount() const { return nCmds_; }

private:
    Status apply(uint16_t id, const uint8_t* in, size_t len, bool notify);
    Param params_[MAX_PARAMS];
    Command cmds_[MAX_COMMANDS];
    size_t nParams_ = 0, nCmds_ = 0;
    void (*onChange_)(const Param&) = nullptr;
};

}  // namespace actua
