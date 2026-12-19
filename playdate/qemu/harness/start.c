#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "semi.h"

#define REG(a) (*(volatile uint32_t *)(a))
#define ALT_SIZE (64 * 1024)
#define STACK_FILL 0xA5A5A5A5u

extern uint32_t __bss_start__, __bss_end__, __stack_bottom, __stack_top, __guard_start;
void os_main(void);
void hq_prof_sample(uint32_t pc);

static uint8_t alt_stack[ALT_SIZE] __attribute__((aligned(8)));
static volatile int on_alt;
static uint32_t tick_last;
static uint64_t tick_total;
volatile int hq_prof_on;

static int sh(int op, void *arg)
{
	register int r0 __asm__("r0") = op;
	register void *r1 __asm__("r1") = arg;
	__asm__ volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
	return r0;
}

int hq_sh_open(const char *path, int mode)
{
	uint32_t a[3] = { (uint32_t)path, (uint32_t)mode, (uint32_t)strlen(path) };
	return sh(0x01, a);
}

int hq_sh_close(int h)
{
	uint32_t a[1] = { (uint32_t)h };
	return sh(0x02, a);
}

int hq_sh_write(int h, const void *buf, size_t n)
{
	uint32_t a[3] = { (uint32_t)h, (uint32_t)buf, (uint32_t)n };
	return sh(0x05, a);
}

int hq_sh_read(int h, void *buf, size_t n)
{
	uint32_t a[3] = { (uint32_t)h, (uint32_t)buf, (uint32_t)n };
	return sh(0x06, a);
}

int hq_sh_seek(int h, int pos)
{
	uint32_t a[2] = { (uint32_t)h, (uint32_t)pos };
	return sh(0x0A, a);
}

int hq_sh_flen(int h)
{
	uint32_t a[1] = { (uint32_t)h };
	return sh(0x0C, a);
}

int hq_sh_remove(const char *path)
{
	uint32_t a[2] = { (uint32_t)path, (uint32_t)strlen(path) };
	return sh(0x0E, a);
}

int hq_sh_rename(const char *from, const char *to)
{
	uint32_t a[4] = { (uint32_t)from, (uint32_t)strlen(from), (uint32_t)to, (uint32_t)strlen(to) };
	return sh(0x0F, a);
}

int hq_sh_cmdline(char *buf, size_t cap)
{
	uint32_t a[2] = { (uint32_t)buf, (uint32_t)cap };
	return sh(0x15, a) == 0 ? (int)a[1] : -1;
}

void hq_sh_exit(int code)
{
	uint32_t a[2] = { 0x20026, (uint32_t)code };
	sh(0x20, a);
	for (;;) {
	}
}

static int h_out = -1, h_err = -1;

void hq_out(const char *s, size_t n)
{
	if (h_out < 0)
		h_out = hq_sh_open(":tt", 4);
	hq_sh_write(h_out, s, n);
}

void hq_err(const char *s, size_t n)
{
	if (h_err < 0)
		h_err = hq_sh_open(":tt", 8);
	hq_sh_write(h_err, s, n);
}

__attribute__((naked)) static void on_stack(void (*fn)(void *), void *arg, uint32_t sp)
{
	__asm__ volatile("push {r4, lr}\n"
			 "mov r4, sp\n"
			 "mov sp, r2\n"
			 "mov r2, r0\n"
			 "mov r0, r1\n"
			 "blx r2\n"
			 "mov sp, r4\n"
			 "pop {r4, pc}\n");
}

void hq_call_alt(void (*fn)(void *), void *arg)
{
	if (on_alt) {
		fn(arg);
		return;
	}
	on_alt = 1;
	on_stack(fn, arg, (uint32_t)(alt_stack + ALT_SIZE));
	on_alt = 0;
}

uint32_t hq_alt_hwm(void)
{
	const uint32_t *p = (const uint32_t *)alt_stack;
	while (p < (const uint32_t *)(alt_stack + ALT_SIZE) && *p == STACK_FILL)
		p++;
	return (uint32_t)((uint8_t *)(alt_stack + ALT_SIZE) - (const uint8_t *)p);
}

uint32_t hq_stack_hwm(void)
{
	const uint32_t *p = &__stack_bottom;
	while (p < &__stack_top && *p == STACK_FILL)
		p++;
	return (uint32_t)((uint8_t *)&__stack_top - (uint8_t *)p);
}

uint32_t hq_ticks(void)
{
	uint32_t now = REG(0xE000E018) & 0xFFFFFF;
	tick_total += (tick_last - now) & 0xFFFFFF;
	tick_last = now;
	return (uint32_t)tick_total;
}

uint64_t hq_ticks64(void)
{
	hq_ticks();
	return tick_total;
}

struct vfmt {
	const char *fmt;
	va_list ap;
	int fd;
};

static void vfmt_do(void *p)
{
	struct vfmt *v = p;
	char buf[1024];
	int n = vsnprintf(buf, sizeof buf, v->fmt, v->ap);
	if (n < 0)
		return;
	if (n >= (int)sizeof buf)
		n = sizeof buf - 1;
	if (v->fd == 1)
		hq_out(buf, n);
	else
		hq_err(buf, n);
}

extern void hp_heap_pause(int on);

static int hq_vfmt(int fd, const char *fmt, va_list ap)
{
	struct vfmt v;
	v.fmt = fmt;
	v.fd = fd;
	va_copy(v.ap, ap);
	hp_heap_pause(1);
	hq_call_alt(vfmt_do, &v);
	hp_heap_pause(0);
	va_end(v.ap);
	return 0;
}

int hq_printf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	hq_vfmt(1, fmt, ap);
	va_end(ap);
	return 0;
}

int hq_vprintf(const char *fmt, va_list ap) { return hq_vfmt(1, fmt, ap); }

int hq_eprintf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	hq_vfmt(2, fmt, ap);
	va_end(ap);
	return 0;
}

void hq_exit(int code)
{
	hq_sh_exit(code);
}

static void puthex(uint32_t v)
{
	char b[10] = "0x";
	for (int i = 0; i < 8; i++)
		b[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
	hq_err(b, 10);
}

static void puts_err(const char *s) { hq_err(s, strlen(s)); }

extern volatile int hq_frame;

void hq_stack_scan(void)
{
	uint32_t *p = (uint32_t *)__builtin_frame_address(0);
	puts_err("[stack] code addresses above the current frame:");
	for (int n = 0; p < &__stack_top && n < 400; p++, n++)
		if ((*p & 1) && *p > 0x100 && *p < 0x400000) {
			puts_err(" ");
			puthex(*p);
		}
	puts_err("\n");
}

void fault_c(uint32_t *f, uint32_t kind)
{
	static const char *names[] = { "HardFault", "MemManage", "BusFault", "UsageFault", "Unexpected" };
	puts_err("[fault] ");
	puts_err(names[kind < 4 ? kind : 4]);
	puts_err(" frame="); puthex((uint32_t)hq_frame);
	puts_err(" pc="); puthex(f[6]);
	puts_err(" lr="); puthex(f[5]);
	puts_err(" sp="); puthex((uint32_t)(f + 8));
	puts_err(" r0="); puthex(f[0]);
	puts_err(" r1="); puthex(f[1]);
	puts_err(" cfsr="); puthex(REG(0xE000ED28));
	puts_err(" hfsr="); puthex(REG(0xE000ED2C));
	puts_err(" mmfar="); puthex(REG(0xE000ED34));
	puts_err(" bfar="); puthex(REG(0xE000ED38));
	puts_err("\n");
	if (REG(0xE000ED34) >= (uint32_t)&__guard_start && REG(0xE000ED34) < (uint32_t)&__stack_bottom)
		puts_err("[fault] stack overflow into the 8 KiB guard region below the 61800-byte stack\n");
	puts_err("[fault] code addresses on the stack:");
	for (uint32_t *p = f + 8; p < &__stack_top && p < f + 8 + 256; p++)
		if ((*p & 1) && *p > 0x100 && *p < 0x400000) {
			puts_err(" ");
			puthex(*p);
		}
	puts_err("\n");
	hq_sh_exit(99);
}

#define FAULT_ENTRY(name, kind) \
	__attribute__((naked)) void name(void) \
	{ \
		__asm__ volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n movs r1, %0\n b fault_c\n" ::"i"(kind)); \
	}

FAULT_ENTRY(HardFault_Handler, 0)
FAULT_ENTRY(MemManage_Handler, 1)
FAULT_ENTRY(BusFault_Handler, 2)
FAULT_ENTRY(UsageFault_Handler, 3)
FAULT_ENTRY(Default_Handler, 4)

__attribute__((naked)) void SysTick_Handler(void)
{
	__asm__ volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n ldr r0, [r0, #24]\n b hq_prof_sample\n");
}

void hq_prof_enable(uint32_t period)
{
	REG(0xE000E014) = period - 1;
	REG(0xE000E018) = 0;
	REG(0xE000E010) = 7;
}

void Reset_Handler(void)
{
	REG(0xE000ED88) |= 0xFu << 20;
	__asm__ volatile("dsb\n isb\n");
	for (uint32_t *p = &__bss_start__; p < &__bss_end__;)
		*p++ = 0;
	for (uint32_t *p = (uint32_t *)alt_stack; p < (uint32_t *)(alt_stack + ALT_SIZE);)
		*p++ = STACK_FILL;
	uint32_t *sp = (uint32_t *)__builtin_frame_address(0);
	for (uint32_t *p = &__stack_bottom; p < sp - 16; p++)
		*p = STACK_FILL;
	REG(0xE000ED24) |= (7u << 16);
	REG(0xE000ED98) = 0;
	REG(0xE000ED9C) = (uint32_t)&__guard_start | (1u << 4);
	REG(0xE000EDA0) = (1u << 28) | (12u << 1) | 1u;
	REG(0xE000ED94) = 5;
	__asm__ volatile("dsb\n isb\n");
	REG(0xE000E014) = 0xFFFFFF;
	REG(0xE000E018) = 0;
	REG(0xE000E010) = 5;
	tick_last = REG(0xE000E018) & 0xFFFFFF;
	os_main();
	hq_sh_exit(0);
}

typedef void (*vec_t)(void);
__attribute__((section(".vectors"), used)) const vec_t vectors[16] = {
	(vec_t)&__stack_top, Reset_Handler, Default_Handler, HardFault_Handler, MemManage_Handler, BusFault_Handler,
	UsageFault_Handler, 0, 0, 0, 0, Default_Handler, Default_Handler, 0, Default_Handler, SysTick_Handler,
};
