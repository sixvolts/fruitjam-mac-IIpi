/* Forced into Musashi's m68kcpu.c and m68kops.c on the board: puts the
 * helpers the profile found hot in SRAM (as bench030's sram_helpers.h).  The
 * declarations must match m68kcpu.h's definitions; uint is unsigned int. */
#define MAC030_SRAM_HELPER(name) __attribute__((section(".time_critical." #name)))
static inline unsigned int m68ki_get_ea_ix(unsigned int An) MAC030_SRAM_HELPER(m68ki_get_ea_ix);
static unsigned int m68ki_get_ea_ix_full(unsigned int An, unsigned int extension) MAC030_SRAM_HELPER(m68ki_get_ea_ix_full);	/* M68K_INLINE_BRIEF_EA */
static inline unsigned int m68ki_init_exception(void) MAC030_SRAM_HELPER(m68ki_init_exception);
static inline void m68ki_set_sr_noint(unsigned int value) MAC030_SRAM_HELPER(m68ki_set_sr_noint);
static inline void m68ki_check_interrupts(void) MAC030_SRAM_HELPER(m68ki_check_interrupts);
static inline void m68ki_push_32(unsigned int value) MAC030_SRAM_HELPER(m68ki_push_32);	/* every A-trap */
static inline void m68ki_stack_frame_0000(unsigned int pc, unsigned int sr, unsigned int vector) MAC030_SRAM_HELPER(m68ki_stack_frame_0000);
static inline unsigned int OPER_AY_DI_8(void) MAC030_SRAM_HELPER(OPER_AY_DI_8);
static inline unsigned int OPER_AY_DI_16(void) MAC030_SRAM_HELPER(OPER_AY_DI_16);
static inline unsigned int OPER_AY_DI_32(void) MAC030_SRAM_HELPER(OPER_AY_DI_32);
static inline unsigned int OPER_AY_IX_32(void) MAC030_SRAM_HELPER(OPER_AY_IX_32);
static inline unsigned int OPER_AW_32(void) MAC030_SRAM_HELPER(OPER_AW_32);
/* The inline memory accessors (m68kconf.h): where the compiler keeps
 * out-of-line copies, those run from SRAM too */
static inline unsigned int mac030_rd8(unsigned int a) MAC030_SRAM_HELPER(mac030_rd8);
static inline unsigned int mac030_rd16(unsigned int a) MAC030_SRAM_HELPER(mac030_rd16);
static inline unsigned int mac030_rd32(unsigned int a) MAC030_SRAM_HELPER(mac030_rd32);
static inline unsigned int mac030_rd16_ram(unsigned int a) MAC030_SRAM_HELPER(mac030_rd16_ram);
static inline unsigned int mac030_rd32_ram(unsigned int a) MAC030_SRAM_HELPER(mac030_rd32_ram);
static inline void mac030_wr8(unsigned int a, unsigned int v) MAC030_SRAM_HELPER(mac030_wr8);
static inline void mac030_wr16(unsigned int a, unsigned int v) MAC030_SRAM_HELPER(mac030_wr16);
static inline void mac030_wr32(unsigned int a, unsigned int v) MAC030_SRAM_HELPER(mac030_wr32);
