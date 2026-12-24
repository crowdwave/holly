/*
 * arm_stub.c - minimal freestanding harness for the Cortex-M4F size build
 * and for running the engine under QEMU (mps2-an386) with semihosting.
 *
 * The harness is NOT part of the engine's ROM footprint: bench_size.py
 * attributes bytes per object file and reports the stub separately.
 *
 * Behaviour under QEMU: reads the text from the semihosting command line
 * (SYS_GET_CMDLINE), speaks it, and writes raw 16-bit PCM to "qemu_out.raw"
 * through semihosting file calls, then exits.  The host test compares that
 * file with the host build's output byte for byte.
 */
#include <stdint.h>
#include "../include/holly.h"

extern uint32_t _sstack, _estack, _sidata, _sdata, _edata, _sbss, _ebss;

/* --- semihosting (ARM "Semihosting for AArch32 and AArch64", 2.0) --- */
#define SYS_OPEN  0x01
#define SYS_CLOSE 0x02
#define SYS_WRITE0 0x04
#define SYS_WRITE 0x05
#define SYS_GET_CMDLINE 0x15
#define SYS_EXIT  0x18

static int semihost(int op, void *arg)
{
    register int r0 __asm__("r0") = op;
    register void *r1 __asm__("r1") = arg;
    __asm__ volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}

static int sh_open(const char *name, int mode)
{
    unsigned len = 0;
    uint32_t args[3];
    while (name[len]) len++;
    args[0] = (uint32_t)name;
    args[1] = (uint32_t)mode;
    args[2] = len;
    return semihost(SYS_OPEN, args);
}

static int sh_write(int fd, const void *buf, unsigned len)
{
    uint32_t args[3] = { (uint32_t)fd, (uint32_t)buf, len };
    return semihost(SYS_WRITE, args);
}

static void sh_exit(int code)
{
    uint32_t args[2] = { 0x20026u, (uint32_t)code };   /* ADP_Stopped_ApplicationExit */
    semihost(SYS_EXIT, args);
}

/* The samples are written as they lie in memory and compared with the host's
 * little-endian file. */
typedef char target_is_little_endian[__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? 1 : -1];

static int out_fd = -1;

static void pcm_cb(void *user, const int16_t *pcm, unsigned n)
{
    (void)user;
    sh_write(out_fd, pcm, n * 2u);
}

static holly_t engine;
static char cmdline[1024];

/* The stack below the caller is filled with a pattern; what the engine overwrites is what it used. */
#define PAINT 0xC5C5C5C5u
static void paint_stack(void)
{
    uint32_t *word = &_sstack;
    const uint32_t *top;
    __asm__ volatile("mov %0, sp" : "=r"(top));     /* nothing below it is in use */
    while (word < top)
        *(volatile uint32_t *)word++ = PAINT;
}

static void report_stack(void)
{
    char line[] = "stack used: 00000 bytes\n";
    const uint32_t *word = &_sstack;
    unsigned used, digit;
    while (word < &_estack && *word == PAINT)
        word++;
    used = (unsigned)(&_estack - word) * sizeof *word;
    for (digit = 16; digit >= 12; digit--, used /= 10u)
        line[digit] = (char)('0' + used % 10u);
    semihost(SYS_WRITE0, line);
}

static void run(void)
{
    uint32_t args[2] = { (uint32_t)cmdline, sizeof cmdline - 1 };
    const char *text = cmdline;
    int phoneme_mode = 0;
    cmdline[0] = 0;
    semihost(SYS_GET_CMDLINE, args);
    cmdline[sizeof cmdline - 1] = 0;
    /* command line: [-p] text...   (-p = phoneme input) */
    if (text[0] == '-' && text[1] == 'p' && text[2] == ' ') {
        phoneme_mode = 1;
        text += 3;
    }
    paint_stack();
    out_fd = sh_open("qemu_out.raw", 5);   /* "wb" */
    if (holly_init(&engine, 24000) != 0)
        sh_exit(2);
    if (phoneme_mode)
        holly_speak_phonemes(&engine, text, pcm_cb, 0, 0);
    else
        holly_speak_text(&engine, text, pcm_cb, 0);
    report_stack();
    {
        uint32_t a = (uint32_t)out_fd;
        semihost(SYS_CLOSE, &a);
    }
    sh_exit(0);
}

void Reset_Handler(void);
void Reset_Handler(void)
{
    uint32_t *src = &_sidata, *dst = &_sdata;
    while (dst < &_edata)
        *dst++ = *src++;
    for (dst = &_sbss; dst < &_ebss; dst++)
        *dst = 0;
    /* enable the FPU: CPACR CP10/CP11 full access (ARMv7-M ARM B3.2.20) */
    *(volatile uint32_t *)0xE000ED88u |= (0xFu << 20);
    __asm__ volatile("dsb; isb");
    run();
    for (;;)
        ;
}

static void Default_Handler(void)
{
    sh_exit(2);
    for (;;)
        ;
}

typedef void (*handler_t)(void);
typedef union { const void *stack; handler_t handler; } vector_t;

__attribute__((section(".isr_vector"), used))
const vector_t vector_table[16] = {
    { .stack = &_estack }, { .handler = Reset_Handler }, { .handler = Default_Handler }, { .handler = Default_Handler },
    { .handler = Default_Handler }, { .handler = Default_Handler }, { .handler = Default_Handler }, { .stack = 0 },
    { .stack = 0 }, { .stack = 0 }, { .stack = 0 }, { .handler = Default_Handler },
    { .handler = Default_Handler }, { .stack = 0 }, { .handler = Default_Handler }, { .handler = Default_Handler },
};
