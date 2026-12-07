/* Thin C interface to the ymfm YM2151 (OPM) emulation by Aaron Giles (BSD-3-Clause). */
#ifndef YM2151W_H
#define YM2151W_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct YmW YmW;
YmW    *ymw_create(void (*irq_cb)(void *ctx, int asserted), void *ctx);
void    ymw_reset(YmW *y);
uint8_t ymw_read(YmW *y, int offset);
void    ymw_write(YmW *y, int offset, uint8_t data);
int32_t ymw_generate(YmW *y);                                   /* one mono sample (left + right), chip rate = clock/64 */
/* timers: after any write/expire the chip may (re)arm a timer. Returns 1 if timer 'tnum' has a new request:
   *clocks >= 0 : fire after that many chip clocks;  *clocks < 0 : cancelled. */
int     ymw_timer_request(YmW *y, int tnum, int32_t *clocks);
void    ymw_timer_expired(YmW *y, int tnum);
int     ymw_save(YmW *y, uint8_t *out, int cap);                /* returns size; out == NULL just queries it */
void    ymw_load(YmW *y, const uint8_t *in, int n);
#ifdef __cplusplus
}
#endif
#endif
