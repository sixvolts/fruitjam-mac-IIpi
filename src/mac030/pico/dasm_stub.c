/* The board leaves out Musashi's disassembler: its opcode table is 256KB of
 * SRAM.  The glue only disassembles in debug trace dumps. */
#include <string.h>

unsigned int m68k_disassemble(char *str_buff, unsigned int pc, unsigned int cpu_type)
{
	(void)pc;
	(void)cpu_type;
	strcpy(str_buff, "(no disassembler on the board)");
	return 2;
}
