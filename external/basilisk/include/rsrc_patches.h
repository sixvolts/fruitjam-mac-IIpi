/*
 *  rsrc_patches.h - Resource patches
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef RSRC_PATCHES_H
#define RSRC_PATCHES_H

extern void CheckLoad(uint32 type, int16 id, uint8 *p, uint32 size);
struct M68kRegisters;
// Run by the CPU glue for opcode M68K_EMUL_OP_DOTT_BLIT + index; true when
// the routine was done natively and the glue should return to its caller
extern bool DottBlitOp(M68kRegisters *r, int index, uint32 pc);	// pc: the EMUL_OP's address
extern bool Wc2BlitOp(M68kRegisters *r, int index);
extern void DottReport(void);

#endif
