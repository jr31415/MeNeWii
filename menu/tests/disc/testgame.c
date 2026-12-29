// The program on the test discs: says that it was started, and with what the console's low memory
// held then. Started once by the real Wii Menu and once by MeNeWii, the two can be compared.
// The Wii one also writes it to /tmp/boot.txt in the test console's memory (--keep-nand).
#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#ifdef HW_RVL
#include <ogc/isfs.h>
#include <ogc/wiilaunch.h>
#endif

int main(void) {
    static const u32 kAt[] = {0x80000000, 0x80000004, 0x80000018, 0x8000001C, 0x80000020, 0x80000024, 0x80000028, 0x8000002C,
                              0x80000030, 0x80000034, 0x80000038, 0x8000003C, 0x800000CC, 0x800000EC, 0x800000F0, 0x800000F4,
                              0x800000F8, 0x800000FC, 0x800030D8, 0x800030E4, 0x80003100, 0x80003104, 0x80003118, 0x8000311C,
                              0x80003128, 0x80003138, 0x80003140, 0x80003158, 0x8000315C, 0x80003180, 0x80003184, 0x80003188};
    u32 v[sizeof kAt / sizeof *kAt];
    for (unsigned i = 0; i < sizeof kAt / sizeof *kAt; i++) v[i] = *(volatile u32*)kAt[i];

    VIDEO_Init();
    GXRModeObj* m = VIDEO_GetPreferredMode(NULL);
    void* fb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(m));
    CON_Init(fb, 20, 20, m->fbWidth - 40, m->xfbHeight - 40, m->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(m);
    VIDEO_SetNextFramebuffer(fb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    static char text[4096] ATTRIBUTE_ALIGN(32);
    int n = sprintf(text, "TEST DISC BOOTED  %.6s  video %u x %u tv %u\n", (const char*)0x80000000, m->fbWidth, m->xfbHeight, (unsigned)(m->viTVMode >> 2));
    for (unsigned i = 0; i < sizeof kAt / sizeof *kAt; i++) n += sprintf(text + n, "%08x %08x\n", (unsigned)kAt[i], (unsigned)v[i]);
    printf("\n\n%s", text);
#ifdef HW_RVL
    static char path[64] ATTRIBUTE_ALIGN(32) = "/tmp/boot.txt";
    ISFS_Initialize();
    ISFS_Delete(path);
    ISFS_CreateFile(path, 0, 3, 3, 3);
    const s32 fd = ISFS_Open(path, ISFS_OPEN_WRITE);
    if (fd >= 0) { ISFS_Write(fd, text, n); ISFS_Close(fd); }
#endif
#ifdef BACK_TO_MENU
    for (int i = 0; i < 300; i++) VIDEO_WaitVSync();
    WII_Initialize();
    WII_ReturnToMenu();                               // what a game's HOME Menu does
#endif
    for (;;) VIDEO_WaitVSync();
}
