/*
===========================================================================
Copyright (C) 2023 the OpenMoHAA team

This file is part of OpenMoHAA source code.

OpenMoHAA source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

OpenMoHAA source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with OpenMoHAA source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../sys_local.h"

#include <stdarg.h>
#include <windows.h>
#include <dbghelp.h>

#ifdef _MSC_VER
#  ifdef _DEBUG_MEM
#    include <crtdbg.h>
#  endif
#endif

void Sys_PlatformInit_New() {
#ifdef _MSC_VER
#  ifdef _DEBUG_MEM
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#  endif
#endif
}

void Sys_PrepareBackTrace() {
}

void Sys_PrintFaultContext(int signum, void *siginfo, void *context) {
    (void)signum;
    (void)siginfo;
    (void)context;
}

static void (*s_faultMirror)(const char *text) = NULL;

void Sys_FaultOutSetMirror(void (*fn)(const char *text)) {
    s_faultMirror = fn;
}

void Sys_FaultOutf(const char *fmt, ...) {
    char    buf[1024];
    va_list ap;

    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);

    if (!s_faultMirror) {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = '\0';
    s_faultMirror(buf);
}

void Sys_PrintBackTrace() {
    Sys_PrintBackTraceTo(NULL);
}

void Sys_PrintBackTraceTo(void (*out)(const char *text)) {
    void* backtrace[128];
    SYMBOL_INFO* symbol;
    HANDLE hProcess;
    unsigned int i;
    unsigned short frames;
    char line[1024];
    BOOL symReady;

    hProcess = GetCurrentProcess();

    symReady = SymInitialize(hProcess, NULL, TRUE);

    frames = CaptureStackBackTrace(0, ARRAY_LEN(backtrace), backtrace, NULL);
    symbol = (SYMBOL_INFO*)calloc(1, sizeof(SYMBOL_INFO) + 128 * sizeof(char));
    if (!symbol) {
        if (symReady) {
            SymCleanup(hProcess);
        }
        return;
    }
    symbol->MaxNameLen = 127;
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);

    for (i = 0; i < frames; i++)
    {
        if (symReady && SymFromAddr(hProcess, (DWORD64)(uintptr_t)(backtrace[i]), 0, symbol)) {
            snprintf(line, sizeof(line), "=> %s[0x%p]\n", symbol->Name, (void*)(uintptr_t)symbol->Address);
        } else {
            snprintf(line, sizeof(line), "=> [0x%p]\n", backtrace[i]);
        }

        if (out) {
            out(line);
        } else {
            fputs(line, stderr);
        }
    }

    free(symbol);
    if (symReady) {
        SymCleanup(hProcess);
    }
}

void Sys_DebugPrint(const char* message) {
    OutputDebugStringA(message);
}

void Sys_PumpMessageLoop(void)
{
    MSG msg;

    while (PeekMessageA(&msg, 0, 0, 0, 0))
    {
        if (!GetMessageA(&msg, 0, 0, 0)) {
            Com_Quit_f();
        }

        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

void SetNormalThreadPriority(void)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
}

void SetBelowNormalThreadPriority(void)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
}
