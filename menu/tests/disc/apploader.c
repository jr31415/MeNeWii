// The apploader of the test discs: the small program on every disc that tells the console what
// to load where. It asks for the disc's header, the program's sections and the file table, one
// read at a time, as a game's apploader does. Offsets are in words on a Wii disc.
typedef unsigned int u32;
typedef void (*report_t)(const char*, ...);

#define DOL_BUF ((u32*)0x81280000)
#define HDR_BUF ((u32*)0x81281000)

static u32 step, section, shift;

static void flush(const void* p, u32 n) {
    for (u32 a = (u32)p & ~31u; a < (u32)p + n; a += 32) __asm__ volatile("dcbf 0,%0" : : "r"(a));
    __asm__ volatile("sync");
}

static void init(report_t report) { step = 0; section = 0; shift = 0; report("test disc apploader\n"); }

// One read: where to, how many bytes, from where. Returns 0 when there is nothing left.
static int next(void** dst, int* size, int* offset) {
    if (step == 0) {
        *dst = HDR_BUF; *size = 0x440; *offset = 0;
        step = 1;
        return 1;
    }
    if (step == 1) {
        shift = HDR_BUF[0x18 / 4] == 0x5D1C9EA3 ? 2 : 0;
        *dst = DOL_BUF; *size = 0x100; *offset = HDR_BUF[0x420 / 4];
        step = 2;
        return 1;
    }
    while (step == 2 && section < 18) {
        const u32 from = DOL_BUF[section], to = DOL_BUF[18 + section], len = DOL_BUF[36 + section];
        section++;
        if (!len) continue;
        *dst = (void*)to; *size = (len + 31) & ~31u; *offset = HDR_BUF[0x420 / 4] + (from >> shift);
        return 1;
    }
    if (step == 2) {                                  // the file table goes to the top of memory
        const u32 len = ((HDR_BUF[0x428 / 4] << shift) + 31) & ~31u;
        const u32 at = 0x81200000 - len;
        *(volatile u32*)0x80000038 = at;
        *(volatile u32*)0x8000003C = HDR_BUF[0x42C / 4] << shift;
        *(volatile u32*)0x80000034 = at;
        flush((void*)0x80000034, 12);
        *dst = (void*)at; *size = len; *offset = HDR_BUF[0x424 / 4];
        step = 3;
        return 1;
    }
    return 0;
}

static void* finish(void) { return (void*)DOL_BUF[0xE0 / 4]; }

__attribute__((section(".entry"), used)) void entry(void (**pinit)(report_t), int (**pnext)(void**, int*, int*), void* (**pfinish)(void)) {
    *pinit = init;
    *pnext = next;
    *pfinish = finish;
}
