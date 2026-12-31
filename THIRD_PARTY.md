# What the built app contains

MeNeWii's own source code is public domain (see `LICENSE`). The built app (`boot.dol`) also contains the libraries below, which keep their own licenses.

**Because one of them, wiiuse, is under the GNU General Public License, the built app as a whole is shared under the GPL, version 3 or later** (`GPL-3.0.txt`). Whoever passes on a build must also offer the source it was made from: <https://github.com/jr31415/MeNeWii> and the libraries' own repositories.

| Library | License | By |
|---|---|---|
| [wiiuse](https://github.com/devkitPro/libogc/tree/master/wiiuse) (Wii Remotes, as part of libogc) | GPL-3.0-or-later | Michael Laforest; changes by the libogc developers |
| [libogc](https://github.com/devkitPro/libogc) | zlib style | Michael Wiedenbauer (shagkur), Dave Murphy (WinterMute) and others |
| Parts of libogc derived from [RTEMS](https://www.rtems.org/) | BSD | On-Line Applications Research Corporation, Eric Valette |
| [lwBT](https://github.com/devkitPro/libogc/tree/master/lwbt) (Bluetooth, as part of libogc) | BSD | EISLAB, Lulea University of Technology; Conny Ohult |
| [libwiikeyboard](https://github.com/devkitPro/libogc) | zlib style | DAVY Guillaume, Brian Johnson, dhewg |
| [libfat](https://github.com/devkitPro/libfat) | BSD | Michael "Chishm" Chisholm and others |
| [zlib](https://zlib.net/) | zlib | Jean-loup Gailly, Mark Adler |
| [newlib](https://sourceware.org/newlib/) (C and maths library) | BSD style | Red Hat and others |
| libgcc (from [GCC](https://gcc.gnu.org/)) | GPL-3.0 with the runtime library exception | Free Software Foundation |

## BSD notices

    Copyright (c) 1989-1999 On-Line Applications Research Corporation (OAR).
    Copyright (C) 1999 Eric Valette (eric.valette@free.fr)
    Copyright (c) 2003 EISLAB, Lulea University of Technology.
    Copyright (c) 2006 Michael "Chishm" Chisholm
    All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice,
       this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice,
       this list of conditions and the following disclaimer in the documentation
       and/or other materials provided with the distribution.
    3. The name of the author may not be used to endorse or promote products
       derived from this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
    AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
    IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
    ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
    LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
    CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
    SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
    CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
    ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
    POSSIBILITY OF SUCH DAMAGE.
