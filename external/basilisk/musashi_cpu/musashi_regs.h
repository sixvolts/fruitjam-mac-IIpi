#ifndef MUSASHI_REGS_H
#define MUSASHI_REGS_H

#ifdef __cplusplus
extern "C" {
#endif

void musashi_reset(unsigned int pc, unsigned int sp);
unsigned int musashi_get_sr(void);
void musashi_set_sr_noint(unsigned int sr);
void musashi_difftrace(unsigned int pc);

#ifdef __cplusplus
}
#endif

#endif
