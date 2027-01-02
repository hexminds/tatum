/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objst_omf.c — OMF 16/32-bit emitter for the `Tobj` model
 * (ADR-0314 D3/D5, TC-542 / P31 M4).
 *
 * `objld_omf.c` validates every record and preserves the raw module buffer in
 * `o->raw`/`o->raw_len`. When no mutating edits were requested, emitting the
 * validated record stream verbatim guarantees byte-identical round-trips for
 * every 16-bit and 32-bit OMF record type (THEADR, COMENT, LNAMES, SEGDEF,
 * GRPDEF, PUBDEF, EXTDEF, COMDEF, LEDATA, LIDATA, FIXUPP, MODEND).
 *
 * Record-level mutation is rejected loudly with error code "010" per
 * ADR-0314 D5 ("never silently drop").
 */

#include "objtools/objst.h"

#include "objtools/objld.h"

bool objst_emit_omf(const Tobj *o, SBuf *out, TobjError *err) {
    if (!o || o->fmt != TOBJ_FMT_OMF) {
        objld_fail(err, "010", "object is not OMF");
        return false;
    }
    if (o->omf_modified) {
        objld_fail(err, "010",
                   "modifying OMF object records is not supported (copy and -O binary supported)");
        return false;
    }
    if (!o->raw || o->raw_len == 0) {
        objld_fail(err, "010", "missing raw OMF record buffer");
        return false;
    }
    sbuf_putn(out, (const char *)o->raw, o->raw_len);
    return true;
}
