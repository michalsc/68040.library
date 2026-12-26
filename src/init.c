/*
    Copyright © 2021 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>

#include <proto/exec.h>
#include <proto/expansion.h>
#include <proto/devicetree.h>

#include <common/compiler.h>

#include <libraries/configregs.h>
#include <libraries/configvars.h>

#include "base.h"

ULONG L_Expunge(REGARG(struct Library * LibraryBase, "a6"))
{
    /* This is rom based device. no expunge here */
    if (LibraryBase->lib_OpenCnt > 0)
    {
        LibraryBase->lib_Flags |= LIBF_DELEXP;
    }

    return 0;
}

APTR L_ExtFunc(REGARG(struct Library * LibraryBase, "a6"))
{
    return LibraryBase;
}

struct Library * L_Open(REGARG(ULONG version, "d0"), REGARG(struct Library * LibraryBase, "a6"))
{
    LibraryBase->lib_OpenCnt++;
    LibraryBase->lib_Flags &= ~LIBF_DELEXP;

    return LibraryBase;
}

ULONG L_Close(REGARG(struct Library * LibraryBase, "a6"))
{
    LibraryBase->lib_OpenCnt--;
    
    return 0;
}

extern const char deviceName[];
extern const char deviceIdString[];

struct PutCharData {
    int position;
    char buffer[256];
};

static void putch(REGARG(UBYTE data, "d0"), REGARG(struct PutCharData* chdata, "a3"))
{
    chdata->buffer[chdata->position++] = data;
    /*
        Emu68 prints the string up to its NUL. A full buffer is handed over one
        byte early and terminated, otherwise the output ran past the buffer into
        whatever followed it on the stack (garbage every 256 characters).
    */
    if (data == 0 || chdata->position == sizeof(chdata->buffer) - 1) {
        chdata->buffer[chdata->position] = 0;
        *(char**)0xbfff04 = chdata->buffer;
        chdata->position = 0;
    }

#if USE_RAWPUTCHAR
    asm volatile("move.l 4.w, a6; jsr -516(a6)"::"d"(data):"a6");
#endif
}

void kprintf(REGARG(const char * msg, "a0"), REGARG(void * args, "a1")) 
{
    struct ExecBase *SysBase = *(struct ExecBase **)4UL;
    struct PutCharData data;
    data.position = 0;
    RawDoFmt(msg, args, (APTR)putch, (APTR)&data);
}

APTR Init(REGARG(struct ExecBase *SysBase, "a6"))
{
    struct Emu040Base *LibraryBase = NULL;
    struct ExpansionBase *ExpansionBase = NULL;
    struct CurrentBinding binding;
    APTR DeviceTreeBase;

    APTR base_pointer = NULL;
    
    ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 0);
    GetCurrentBinding(&binding, sizeof(binding));

    base_pointer = AllocMem(LIB_NEGSIZE + LIB_POSSIZE, MEMF_PUBLIC | MEMF_CLEAR);

    if (base_pointer)
    {
        ULONG relFuncTable[5];
        
        relFuncTable[0] = (ULONG)L_Open;
        relFuncTable[1] = (ULONG)L_Close;
        relFuncTable[2] = (ULONG)L_Expunge;
        relFuncTable[3] = (ULONG)L_ExtFunc;
        relFuncTable[4] =  -1;

        LibraryBase = (struct Emu040Base *)((UBYTE *)base_pointer + LIB_NEGSIZE);
        MakeFunctions(LibraryBase, relFuncTable, 0);
        
        LibraryBase->emu_Lib.lib_Node.ln_Type = NT_LIBRARY;
        LibraryBase->emu_Lib.lib_Node.ln_Pri = LIB_PRIORITY;
        LibraryBase->emu_Lib.lib_Node.ln_Name = (STRPTR)deviceName;

        LibraryBase->emu_Lib.lib_NegSize = LIB_NEGSIZE;
        LibraryBase->emu_Lib.lib_PosSize = LIB_POSSIZE;
        LibraryBase->emu_Lib.lib_Version = LIB_VERSION;
        LibraryBase->emu_Lib.lib_Revision = LIB_REVISION;
        LibraryBase->emu_Lib.lib_IdString = (STRPTR)deviceIdString;    

        SumLibrary((struct Library *)LibraryBase);
        AddLibrary((struct Library *)LibraryBase);

        LibraryBase->emu_CachePreDMA = emu68_CachePreDMA;
        LibraryBase->emu_CachePostDMA = emu68_CachePostDMA;

        UWORD new_flags = SysBase->AttnFlags & 0x8000;
        int has_fpu = (SysBase->AttnFlags & (AFF_FPU40 | AFF_68881 | AFF_68882)) != 0;

        new_flags |= AFF_68010 | AFF_68020 | AFF_68030 | AFF_68040;

        if (has_fpu) {
            new_flags |= AFF_FPU40 | AFF_68881 | AFF_68882;
        }

        bug("[68040] Found AttnFlags = %08lx. Setting to to %08lx\n", SysBase->AttnFlags, new_flags);

        SysBase->AttnFlags = new_flags;

        DeviceTreeBase = OpenResource("devicetree.resource");

        if (DeviceTreeBase)
        {
            int vbr_move = !!DT_FindProperty(DT_OpenKey("/emu68"), "move-vbr");

            if (vbr_move)
            {
                bug("[68040] VBR move requested\n");

                APTR vbr_old;
                APTR old_stack = SuperState();

                asm volatile("movec vbr, %0":"=r"(vbr_old));

                if (vbr_old == NULL) {
                    APTR vbr_new = AllocMem(256 * 4, MEMF_PUBLIC | MEMF_CLEAR | MEMF_REVERSE);
                    CopyMemQuick((APTR)vbr_old, vbr_new, 256 * 4);

                    asm volatile("movec %0, vbr"::"r"(vbr_new));
                    
                    bug("[68040] VBR moved to %08lx\n", (ULONG)vbr_new);
                }

                if (old_stack != NULL)
                    UserState(old_stack);
            }
        }

        binding.cb_ConfigDev->cd_Flags &= ~CDF_CONFIGME;
        binding.cb_ConfigDev->cd_Driver = LibraryBase;

        
        LibraryBase->emu_CachePreDMA_old = SetFunction((struct Library *)SysBase, -0x2fa, LibraryBase->emu_CachePreDMA);
        LibraryBase->emu_CachePostDMA_old = SetFunction((struct Library *)SysBase, -0x300, LibraryBase->emu_CachePostDMA);

        bug("[68040] Patched CachePreDMA @ %08lx with %08lx\n", (ULONG)LibraryBase->emu_CachePreDMA_old, (ULONG)LibraryBase->emu_CachePreDMA);
        bug("[68040] Patched CachePostDMA @ %08lx with %08lx\n", (ULONG)LibraryBase->emu_CachePostDMA_old, (ULONG)LibraryBase->emu_CachePostDMA);
    }

    CloseLibrary((struct Library*)ExpansionBase);

    return LibraryBase;
}