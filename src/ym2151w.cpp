/* Thin C wrapper around the ymfm YM2151 (OPM) emulation by Aaron Giles (BSD-3-Clause). */
#include "ym2151w.h"
#include "ymfm/ymfm_opm.h"
#include <vector>
struct YmW : public ymfm::ymfm_interface {
    ymfm::ym2151 chip;
    void (*irq_cb)(void *, int); void *ctx;
    int32_t req[2]; int has_req[2];
    YmW(void (*cb)(void *, int), void *c) : chip(*this), irq_cb(cb), ctx(c) { req[0] = req[1] = 0; has_req[0] = has_req[1] = 0; }
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { if (tnum < 2) { req[tnum] = duration; has_req[tnum] = 1; } }
    void expire(int t) { m_engine->engine_timer_expired(t); }
    void ymfm_update_irq(bool asserted) override { if (irq_cb) irq_cb(ctx, asserted ? 1 : 0); }
};
extern "C" {
int ymw_save(YmW *y, uint8_t *out, int cap) { std::vector<uint8_t> b; ymfm::ymfm_saved_state st(b, true); y->chip.save_restore(st); int n = (int)b.size(); if (out && n <= cap) for (int i = 0; i < n; i++) out[i] = b[i]; return n; }
void ymw_load(YmW *y, const uint8_t *in, int n) { std::vector<uint8_t> b(in, in + n); ymfm::ymfm_saved_state st(b, false); y->chip.save_restore(st); y->has_req[0] = y->has_req[1] = 0; }
YmW *ymw_create(void (*irq_cb)(void *, int), void *ctx) { YmW *y = new YmW(irq_cb, ctx); y->chip.reset(); return y; }
void ymw_reset(YmW *y) { y->chip.reset(); y->has_req[0] = y->has_req[1] = 0; }
uint8_t ymw_read(YmW *y, int offset) { return y->chip.read(offset & 1); }
void ymw_write(YmW *y, int offset, uint8_t data) { y->chip.write(offset & 1, data); }
int32_t ymw_generate(YmW *y) { ymfm::ym2151::output_data out; y->chip.generate(&out, 1); return out.data[0] + out.data[1]; }
int ymw_timer_request(YmW *y, int tnum, int32_t *clocks) { if (!y->has_req[tnum]) return 0; y->has_req[tnum] = 0; *clocks = y->req[tnum]; return 1; }
void ymw_timer_expired(YmW *y, int tnum) { y->expire(tnum); }
}
