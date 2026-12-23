#include "vendor/hegel.h"
#include <float.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT(s) ((hegel_string_t){s, sizeof(s) - 1})

// One owner per check. Result strings borrow the snapshots until Blood copies them.
typedef struct {
    hegel_context_t *ctx;
    hegel_settings_t *settings;
    hegel_run_t *run;
    hegel_test_case_t *tc;
    hegel_generate_bytes_result_t bytes;
    hegel_owned_string_t text;
    hegel_run_result_t *result;
    hegel_failure_t *failure;
    const hegel_string_t *output, *blob, *caveat;
    hegel_string_t error;
    bool overrun, capture, accepted;
} Check;

static bool ok(Check *c, hegel_result_t rc) {
    if (rc == HEGEL_OK) return true;
    // Stop calling the engine on error: the diagnostic borrows the context.
    c->error = hegel_context_last_error(c->ctx);
    if (!c->error.len) c->error = TEXT("libhegel call failed");
    return false;
}

Check *hg_start(uint64_t seed, uint64_t trials, const char *data, size_t len) {
    Check *c = calloc(1, sizeof(*c));
    if (!c) return NULL;
    hegel_context_t *ctx = c->ctx = hegel_context_new();
    if (!ctx) {
        c->error = TEXT("cannot initialize libhegel");
        return c;
    }
    if (!len && !trials) {
        c->error = TEXT("trials must be positive");
        return c;
    }
    if (!ok(c, hegel_settings_new(ctx, &c->settings))) return c;
    hegel_settings_t *s = c->settings;
    if (!ok(c, hegel_settings_set_database(ctx, s, &TEXT(""))) ||
        !ok(c, hegel_settings_set_seed(ctx, s, seed, true))) return c;
    if (len) {
        hegel_string_t blob = {data, len};
        ok(c, hegel_run_start_blob(ctx, s, blob, hegel_output_stderr, NULL, &c->run));
    } else if (ok(c, hegel_settings_set_test_cases(ctx, s, trials))) {
        ok(c, hegel_run_start(ctx, s, hegel_output_stderr, NULL, &c->run));
    }
    return c;
}

void hg_close(Check *c) {
    if (c->text.data) hegel_owned_string_free(c->ctx, &c->text);
    if (c->bytes.data) hegel_generate_bytes_result_free(c->ctx, &c->bytes);
    if (c->failure) hegel_failure_free(c->ctx, c->failure);
    if (c->result) hegel_run_result_free(c->ctx, c->result);
    if (c->run) hegel_run_free(c->ctx, c->run);
    if (c->tc) hegel_test_case_free(c->ctx, c->tc);
    if (c->settings) hegel_settings_free(c->ctx, c->settings);
    if (c->ctx) hegel_context_free(c->ctx);
    free(c);
}

bool hg_next(Check *c) {
    c->overrun = false;
    return !c->error.len && ok(c, hegel_next_test_case(c->ctx, c->run, &c->tc)) &&
           c->tc && ok(c, hegel_test_case_wants_output(c->ctx, c->tc, &c->capture));
}

void hg_complete(Check *c, bool held, bool rejected) {
    if (c->error.len) return;
    hegel_status_t status = c->overrun ? HEGEL_STATUS_OVERRUN :
        rejected ? HEGEL_STATUS_INVALID : held ? HEGEL_STATUS_VALID : HEGEL_STATUS_INTERESTING;
    const hegel_string_t *why = status == HEGEL_STATUS_INTERESTING ? &TEXT("property returned false") : NULL;
    if (!ok(c, hegel_mark_complete(c->ctx, c->tc, status, why, why, why))) return;
    if (status == HEGEL_STATUS_VALID) c->accepted = true;
    if (ok(c, hegel_test_case_free(c->ctx, c->tc))) c->tc = NULL;
}

// A short replay during shrinking is not a failed property or an engine error.
static bool drawn(Check *c, hegel_result_t rc) {
    c->overrun = rc == HEGEL_E_STOP_TEST;
    return !c->overrun && ok(c, rc);
}

static bool bounds(Check *c, bool valid) {
    if (c->error.len || c->overrun) return false;
    if (!valid) c->error = TEXT("invalid generator bounds");
    return valid;
}

static bool note(Check *c, const char *text) {
    return ok(c, hegel_note(c->ctx, c->tc, (hegel_string_t){text, strlen(text)}));
}

bool hg_integer(Check *c, int64_t lo, int64_t hi, int64_t *v) {
    if (!bounds(c, lo <= hi) || !drawn(c, hegel_generate_integer(c->ctx, c->tc, lo, hi, v))) return false;
    if (!c->capture) return true;
    char line[64];
    snprintf(line, sizeof(line), "integer: %" PRId64, *v);
    return note(c, line);
}

bool hg_unsigned(Check *c, uint64_t lo, uint64_t hi, uint64_t *v) {
    if (!bounds(c, lo <= hi)) return false;
    // libhegel uses signed little-endian integers. The ninth byte keeps bit 63 positive.
    uint8_t min[9] = {0}, max[9] = {0}, out[9];
    for (unsigned i = 0; i < 8; i++) {
        min[i] = lo >> (8 * i);
        max[i] = hi >> (8 * i);
    }
    size_t len;
    if (!drawn(c, hegel_generate_integer_big(c->ctx, c->tc, min, 9, max, 9, out, 9, &len))) return false;
    *v = 0;
    for (unsigned i = 0; i < 8; i++) *v |= (uint64_t)out[i] << (8 * i);
    if (!c->capture) return true;
    char line[64];
    snprintf(line, sizeof(line), "unsigned: %" PRIu64, *v);
    return note(c, line);
}

bool hg_boolean(Check *c, bool *v) {
    if (c->error.len || c->overrun || !drawn(c, hegel_generate_boolean(c->ctx, c->tc, 0.5, false, false, v))) return false;
    return !c->capture || note(c, *v ? "boolean: true" : "boolean: false");
}

bool hg_float(Check *c, double lo, double hi, double *v) {
    if (!bounds(c, lo <= hi) || !drawn(c, hegel_generate_float(c->ctx, c->tc, 64, lo, hi,
            false, false, false, false, DBL_TRUE_MIN, v))) return false;
    if (!c->capture) return true;
    char line[64];
    snprintf(line, sizeof(line), "float: %.17g", *v);
    return note(c, line);
}

uint64_t hg_text(Check *c, uint64_t lo, uint64_t hi) {
    if (!bounds(c, lo <= hi)) return UINT64_MAX;
    hegel_string_generator_t *g;
    if (!ok(c, hegel_string_generator_text(c->ctx, lo, hi, NULL, 0, UINT32_MAX,
                   NULL, 0, NULL, 0, TEXT(""), TEXT(""), &g))) return UINT64_MAX;
    hegel_result_t rc = hegel_generate_string(c->ctx, c->tc, g, &c->text);
    hegel_string_generator_free(NULL, g);
    if (rc == HEGEL_E_ASSUME || !drawn(c, rc)) return UINT64_MAX;
    return c->text.len;
}

uint64_t hg_bytes(Check *c, uint64_t lo, uint64_t hi) {
    if (!bounds(c, lo <= hi)) return UINT64_MAX;
    hegel_generate_bytes_result_t b;
    if (!drawn(c, hegel_generate_bytes(c->ctx, c->tc, lo, hi, &b))) return UINT64_MAX;
    c->bytes = b;
    return b.len;
}

bool hg_take_bytes(Check *c, uint8_t *dst, size_t len) {
    bool text = c->text.data != NULL;
    if (!bounds(c, len == (text ? c->text.len : c->bytes.len))) return false;
    if (len) memcpy(dst, text ? (const uint8_t *)c->text.data : c->bytes.data, len);
    if (text) {
        if (!ok(c, hegel_owned_string_free(c->ctx, &c->text))) return false;
    } else {
        if (!ok(c, hegel_generate_bytes_result_free(c->ctx, &c->bytes))) return false;
        c->bytes = (hegel_generate_bytes_result_t){0};
    }
    if (!c->capture) return true;
    char line[192];
    int pos = snprintf(line, sizeof(line), "%s[%zu]: 0x", text ? "utf8" : "bytes", len);
    for (size_t i = 0; i < len && i < 64; i++) pos += snprintf(line + pos, 3, "%02x", dst[i]);
    if (len > 64) strcpy(line + pos, "...");
    return note(c, line);
}

void hg_print(const char *data, size_t len) {
    fwrite(data, 1, len, stderr);
    fputc('\n', stderr);
    fflush(stderr);
}

uint32_t hg_finish(Check *c) {
    hegel_context_t *ctx = c->ctx;
    hegel_run_status_t status;
    if (c->error.len || !ok(c, hegel_run_result(ctx, c->run, &c->result)) ||
        !ok(c, hegel_run_result_status(ctx, c->result, &status))) return HEGEL_RUN_STATUS_ERROR;
    // A stale blob can exhaust every replay without executing the predicate.
    if (status == HEGEL_RUN_STATUS_PASSED && !c->accepted) {
        c->error = TEXT("no valid cases; check assumptions and replay compatibility");
        return HEGEL_RUN_STATUS_ERROR;
    }
    if (status == HEGEL_RUN_STATUS_ERROR) {
        const hegel_string_t *msg;
        if (ok(c, hegel_run_result_error(ctx, c->result, &msg)))
            c->error = msg ? *msg : TEXT("unknown engine error");
    } else if (status == HEGEL_RUN_STATUS_FAILED) {
        if (!ok(c, hegel_run_result_failure(ctx, c->result, 0, &c->failure)) ||
            !ok(c, hegel_failure_output(ctx, c->failure, &c->output)) ||
            !ok(c, hegel_failure_caveat(ctx, c->failure, &c->caveat)) ||
            !ok(c, hegel_failure_reproduction_blob(ctx, c->failure, &c->blob))) return HEGEL_RUN_STATUS_ERROR;
    }
    return status;
}

uint64_t hg_read(Check *c, uint32_t field, uint8_t *dst, size_t cap) {
    const hegel_string_t *s = field == 0 ? &c->error : field == 1 ? c->output : field == 2 ? c->blob : c->caveat;
    if (!s || !s->len) return 0;
    if (cap >= s->len) memcpy(dst, s->data, s->len);
    return s->len;
}
