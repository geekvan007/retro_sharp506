/* A standalone SRAM example for the Retro 506. Show 506 for about
   two seconds, then reset to the installed application. No Flash writes.
   Entry inherits 72 MHz, DWT, GPIOA/B clocks, SPI1 clock and masked IRQs. */
#include <stdint.h>
#define REG(a) (*(volatile uint32_t *)(a))
#define PA(x) REG(0x40010800u+(x))
#define PB(x) REG(0x40010c00u+(x))
#define SPI(x) REG(0x40013000u+(x))
static void wait_us(unsigned n) {
    uint32_t start=REG(0xe0001004u);
    while (REG(0xe0001004u)-start<72*n) {}
}
static void shift(uint32_t data) {
    for (int bit=16;bit>=0;bit-=8) {
        while (!(SPI(8)&2)) {}
        *(volatile uint8_t *)&SPI(12)=data>>bit;
    }
    while (SPI(8)&128) {}
    PA(16)=1u<<4;
    wait_us(1);
    PA(20)=1u<<4;
}
__attribute__((noreturn)) static void restart(void) {
    REG(0xe000ed0cu)=0x05fa0004u;
    for (;;) {}
}
extern uint32_t _bss,_ebss;
void ram_start(void) {
    for (uint32_t *p=&_bss;p<&_ebss;p++) *p=0;
    PB(16)=1;
    PA(16)=1u<<8;
    wait_us(1500);
    PA(0)=(PA(0)&~0xf0f00000u)|0xb0b00000u;
    SPI(0)=0xc364; /* SPI1 master, transmit only, /16 */
    static const uint8_t digits[]={0x6d,0x3f,0x7d};
    for (unsigned frame=0;frame<1500;frame++) {
        for (unsigned i=0;i<3;i++) {
            shift(((uint32_t)digits[i]<<16)|(0xffffu ^ (1u<<((11+i)%12))));
            PA(20)=1u<<8;
            wait_us(60);
            PA(16)=1u<<8;
        }
        wait_us(1100);
    }
    shift(0xffff);
    SPI(0)=0;
    PA(0)=(PA(0)&~0xf0f00000u)|0x20200000u;
    PA(20)=0x1b0;
    PB(20)=1;
    restart();
}
extern uint32_t _stack;
__attribute__((section(".vectors"),used))
void (*const vectors[16])(void) = {
    [0]=(void (*)(void))&_stack, [1]=ram_start, [2]=restart, [3]=restart,
    [4]=restart, [5]=restart, [6]=restart
};
