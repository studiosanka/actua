#include "param_store.h"

#include <stdio.h>
#include <string.h>

namespace actua {

static void keyFor(uint16_t id, char* key) { snprintf(key, 8, "p%u", (unsigned)id); }

size_t ParamStore::loadAll(Registry& reg) {
    size_t restored = 0;
    for (size_t i = 0; i < reg.paramCount(); i++) {
        const Param* p = reg.paramAt(i);
        if (!p || !(p->flags & PARAM_PERSIST) || (p->flags & PARAM_READONLY)) continue;
        char key[8];
        keyFor(p->id, key);
        uint8_t buf[8];
        size_t n = kv_.get(key, buf, sizeof(buf));
        if (n != valTypeSize(p->type)) continue;
        // The range is validated, so a stale value from an older firmware cannot get in. The change hook is
        // skipped on purpose so loading does not rewrite what it just read.
        if (reg.setQuiet(p->id, buf, n) == Status::Ok) restored++;
    }
    return restored;
}

bool ParamStore::save(const Param& p) {
    if (!(p.flags & PARAM_PERSIST)) return true;
    char key[8];
    keyFor(p.id, key);
    uint8_t buf[8];
    size_t n = valTypeSize(p.type);
    memcpy(buf, p.ptr, n);
    if (!kv_.put(key, buf, n)) {
        saveErrors_++;
        return false;
    }
    return true;
}

size_t ParamStore::eraseAll(const Registry& reg) {
    size_t n = 0;
    for (size_t i = 0; i < reg.paramCount(); i++) {
        const Param* p = reg.paramAt(i);
        if (!p || !(p->flags & PARAM_PERSIST)) continue;
        char key[8];
        keyFor(p->id, key);
        if (kv_.erase(key)) n++;
    }
    return n;
}

}  // namespace actua
