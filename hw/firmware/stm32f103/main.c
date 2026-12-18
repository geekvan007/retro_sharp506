/* Retro 506 v1.2B, STM32F103C8T6, HSE 12 MHz / LSE 32768 Hz. */
#include "settings.h"

#define REG(a) (*(volatile uint32_t *)(a))
#define BIT(n) (1u << (n))
#define RCC(off) REG(0x40021000u+(off))
#define PWR REG(0x40007000u)
#define RTC(off) REG(0x40002800u+(off))
#define BKP REG(0x40006c04u)
#define BKP_SETTINGS REG(0x40006c08u)
#define BKP_CHECK REG(0x40006c0cu)
#define A 0x40010800u
#define B 0x40010c00u
#define TIM1(off) REG(0x40012c00u+(off))
#define TIM2(off) REG(0x40000000u+(off))
#define SPI(off) REG(0x40013000u+(off))
#define ADC(off) REG(0x40012400u+(off))
#define USART(off) REG(0x40013800u+(off))
#define SYSTICK(off) REG(0xe000e010u+(off))
#define EXTI(off) REG(0x40010400u+(off))
#define SCB_SCR REG(0xe000ed10u)

static li3301a_machine_t cpu;
static volatile uint32_t ticks;
static bool has_rom, clock_view, rtc_ok, sleep_requested, low_battery;
static uint32_t battery_mv, idle_since, tone_end, on_since;
static uint32_t sense_start;
static bool sensing;
static mode_input_t mode;
static unsigned brightness = 75;
static int zone_hours;
static settings_menu_t menu;
static volatile uint8_t next_frame[13];
static uint8_t slot, frame[13];

void *memset(void *dst, int x, size_t n) {
    uint8_t *p=dst;
    while (n--) *p++=x;
    return dst;
}
void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *p=dst;
    const uint8_t *q=src;
    while (n--) *p++=*q++;
    return dst;
}
void __aeabi_memclr4(void *p, size_t n) { memset(p,0,n); }
void __aeabi_memcpy(void *p, const void *q, size_t n) { memcpy(p,q,n); }
void __aeabi_memcpy4(void *p, const void *q, size_t n) { memcpy(p,q,n); }

static inline void gpio(uint32_t port, unsigned pin, unsigned mode) {
    unsigned shift=(pin%8)*4;
    volatile uint32_t *cr=&REG(port+4*(pin/8));
    *cr=(*cr & ~(15u<<shift)) | (mode<<shift);
}
static inline void high(uint32_t port, unsigned pin) { REG(port+16)=BIT(pin); }
static inline void low(uint32_t port, unsigned pin) { REG(port+16)=BIT(pin+16); }
static inline bool read_pin(uint32_t port, unsigned pin) { return REG(port+8)&BIT(pin); }
static void delay_us(unsigned us) {
    uint32_t start=REG(0xe0001004u);
    while ((uint32_t)(REG(0xe0001004u)-start) < us*72u) {}
}
static void sys_tick(void) { ticks++; }
static unsigned fill[2];
static uint8_t debounce[40], down[40];
static uint32_t k1_since, off_pressed;
static void receive(unsigned source, char c);
#include "usb.h"
#include "update.h"

static void clocks(void) {
    RCC(0) |= BIT(16); /* Start HSE. USB remains detached on oscillator failure. */
    while (!(RCC(0)&BIT(17))) {}
    REG(0x40022000u) = BIT(4)|2;
    RCC(4) = (4u<<18)|BIT(16)|(2u<<14)|(4u<<8); /* 12 MHz * 6 = 72 MHz, USB = 48 MHz */
    RCC(0) |= BIT(24);
    while (!(RCC(0)&BIT(25))) {}
    RCC(4) |= 2;
    while ((RCC(4)&12)!=8) {}
    RCC(0x18) = BIT(0)|BIT(2)|BIT(3)|BIT(4)|BIT(9)|BIT(11)|BIT(12)|BIT(14);
    RCC(0x1c) = BIT(0)|BIT(23)|BIT(27)|BIT(28);
    REG(0xe000edfc) |= BIT(24);
    REG(0xe0001000) |= 1;
    /* Disable JTAG, retain SWD, remap TIM2_CH1 to PA15 (partial remap 1). */
    REG(0x40010004u) = (2u<<24)|BIT(8);
    SYSTICK(4)=71999;
    SYSTICK(8)=0;
    REG(0xe000ed20u) |= 0xe0000000u;
    SYSTICK(0)=7;
}

static void rtc_sync(void) {
    RTC(4) &= ~BIT(3);
    while (!(RTC(4)&BIT(3))) {}
}
static void rtc_wait(void) { while (!(RTC(4)&BIT(5))) {} }
static uint32_t seconds(void) {
    if (!rtc_ok) return ticks/1000;
    unsigned hi,lo;
    do { hi=RTC(0x18); lo=RTC(0x1c); } while (hi!=RTC(0x18));
    return (hi<<16)|lo;
}
static void rtc_set(uint32_t s) {
    rtc_wait();
    RTC(4)|=BIT(4);
    RTC(8)=0;
    RTC(12)=32767;
    RTC(0x18)=s>>16;
    RTC(0x1c)=s&65535;
    RTC(4)&=~BIT(4);
    rtc_wait();
    BKP=0x5061;
}
static uint32_t local_seconds(void) {
    return shifted_time(seconds(),zone_hours);
}
/* DR1 remains compatible with the previous RTC. DR2/3 hold a tagged
   preference word and its complement, independent of application Flash. */
static void store_preferences(void) {
    uint16_t word=preference_word(brightness,zone_hours);
    BKP_SETTINGS=word;
    BKP_CHECK=(uint16_t)~word;
}
static void rtc_start(void) {
    PWR |= BIT(8);
    decode_preferences(BKP_SETTINGS,BKP_CHECK,&brightness,&zone_hours);
    RCC(0x20) |= 1;
    uint32_t start=ticks;
    while (!(RCC(0x20)&2)) if (ticks-start>5000) return;
    RCC(0x20) |= BIT(8)|BIT(15);
    rtc_sync();
    rtc_ok=true;
    if (BKP!=0x5061) rtc_set(0);
}

/* Select the next digit while the current one is latched. */
static void shift(uint32_t word) {
    for (int i=16; i>=0; i-=8) {
        while (!(SPI(8)&2)) {}
        *(volatile uint8_t *)&SPI(12)=(uint8_t)(word>>i);
    }
    while (SPI(8)&0x80) {}
}
static void scan_irq(void) {
    TIM1(0x10)=0;
    high(A,4);
    __asm volatile("nop; nop; nop; nop;");
    low(A,4);
    if (++slot==13) {
        slot=0;
        for (unsigned i=0; i<13; ++i) frame[i]=next_frame[i];
    }
    shift(led_word(slot,frame[slot]));
}
static void set_brightness(void) {
    unsigned level=menu.page ? menu.level : brightness;
    if (low_battery && level>25) level=25;
    TIM1(0x34)=compare(level);
}
#include "controls.h"

static void display_on(void) {
    high(B,0);
    delay_us(1500);
    high(A,8); gpio(A,8,2);
    gpio(A,4,2);
    gpio(A,5,0xb); gpio(A,7,0xb);
    /* SPI1, transmit only, 72 MHz / 32, mode 0, MSB first. */
    SPI(0)=BIT(15)|BIT(14)|BIT(9)|BIT(8)|BIT(6)|(4u<<3)|BIT(2);
    shift(0xffff);
    high(A,4); delay_us(1); low(A,4);
    slot=12;
    TIM1(0x2c)=PERIOD-1;
    TIM1(0x18)=0x68;
    set_brightness();
    TIM1(0x20)=1;
    TIM1(0x44)=BIT(15);
    TIM1(0x14)=1;
    TIM1(0x10)=0;
    REG(0xe000e280u)=BIT(25);
    REG(0xe000e100u)=BIT(25);
    TIM1(12)=1;
    gpio(A,8,0xb);
    TIM1(0)=1;
}
static void display_off(void) {
    TIM1(12)=0;
    REG(0xe000e180u)=BIT(25);
    TIM1(0)=0;
    high(A,8); gpio(A,8,2);
    shift(0xffff);
    high(A,4); delay_us(1); low(A,4);
    SPI(0)=0;
    /* No high output into the unpowered 595 inputs. */
    for (unsigned pin=4; pin<=8; ++pin) if (pin!=6) {
        low(A,pin);
        gpio(A,pin,2);
    }
    low(B,0);
    delay_us(1000);
}

static void beep(unsigned duration) {
    TIM2(0)=0;
    low(A,15); gpio(A,15,2);
    tone_end=0;
    if (!duration) return;
    TIM2(0x28)=71;
    TIM2(0x2c)=249;
    TIM2(0x34)=125;
    TIM2(0x18)=0x68;
    TIM2(0x20)=1;
    TIM2(0x14)=1;
    gpio(A,15,0xa);
    TIM2(0)=1;
    tone_end=ticks+duration;
}

static void adc_init(void) {
    ADC(8)=BIT(23)|1; /* Internal reference and ADC enabled, ADCCLK=12 MHz. */
    delay_us(20);
    ADC(8)|=BIT(3);
    while (ADC(8)&BIT(3)) {}
    ADC(8)|=BIT(2);
    while (ADC(8)&BIT(2)) {}
    ADC(12)=7u<<21;
    ADC(16)=7u<<27;
}
static unsigned sample(unsigned channel) {
    ADC(0x34)=channel;
    ADC(8)|=1;
    while (!(ADC(0)&2)) {}
    return ADC(0x4c);
}
static void battery(void) {
    unsigned a=0,ref=0;
    for (int i=0;i<8;i++) {
        sample(9); a+=sample(9);
        sample(17); ref+=sample(17);
    }
    if (!ref) return;
    battery_mv=(2400*a+ref/2)/ref;
    low_battery=battery_mv<(low_battery ? 3500u : 3400u);
    set_brightness();
}

/* U4 disconnects the battery from R16/R17 between readings. Start the
   ADC only after the 47k/47k/100n filter has settled (tau = 2.35 ms). */
static void sense_off(void) {
    low(B,3);
    ADC(8)=0;
    sensing=false;
}
static void service_battery(void) {
    if (!sensing) {
        if (!elapsed(ticks,sense_start,SENSE_INTERVAL_MS)) return;
        high(B,3);
        sense_start=ticks;
        sensing=true;
    } else if (elapsed(ticks,sense_start,SENSE_SETTLE_MS)) {
        adc_init();
        battery();
        sense_off();
    }
}

/* CDC and USART1 have independent line buffers. HID submits whole commands. */
static char lines[2][40];
static char response[64];
static unsigned used;
static void append(const char *s) {
    while (*s && used<sizeof(response)-1) response[used++]=*s++;
}
static void number(unsigned v, unsigned width) {
    if (v>=10 || width>1) number(v/10,width ? width-1 : 0);
    if (used<sizeof(response)-1) response[used++]='0'+v%10;
}
static bool equal(const char *s, const char *t) {
    while (*s && *s==*t) {s++; t++;}
    return *s==*t;
}
static bool prefix(const char *s, const char *t) {
    while (*t) if (*s++!=*t++) return false;
    return true;
}
static int decimal(const char *s) {
    if (!*s) return -1;
    int n=0;
    while (*s) {
        if (*s<'0' || *s>'9' || n>1000) return -1;
        n=n*10+*s++-'0';
    }
    return n;
}
static uint8_t key_column(unsigned col) {
    uint8_t mask=0;
    for (unsigned row=0;row<4;row++) if (down[row*10+col]) mask|=BIT(row);
    return mask;
}
static void hid_snapshot(uint8_t *out) {
    out[0]=1;
    out[1]=clock_view|(has_rom<<1)|(rtc_ok<<2)|(low_battery<<3)|(mode.high<<4)|(keypad_on<<5);
    if (menu.page) out[1]|=BIT(6);
    if (menu.waiting) out[1]|=BIT(7);
    out[2]=(uint8_t)battery_mv; out[3]=(uint8_t)(battery_mv>>8);
    out[4]=brightness;
    out[5]=keyboard_leds;
    uint32_t t=local_seconds();
    out[6]=t/3600; out[7]=t/60%60; out[8]=t%60;
    for (unsigned i=0;i<10;i++) out[9+i]=key_column(i);
    for (unsigned i=0;i<13;i++) out[19+i]=next_frame[i];
}
static void append_zone(void) {
    append(zone_hours<0 ? "-" : "+");
    number(zone_hours<0 ? -zone_hours : zone_hours,2);
}
static void command(const char *s) {
    used=0;
    idle_since=ticks;
    uint32_t t;
    int z;
    if (equal(s,"STATUS")) {
        append("BAT="); number(battery_mv,1); append(low_battery?" LOW":" OK");
        append(" PWM="); number(brightness,1);
        append(has_rom?" ROM=1":" ROM=0");
        append(rtc_ok?" RTC=1":" RTC=0");
        append(mode.high?" S1=1":" S1=0");
        append(" TZ="); append_zone();
        append(menu.page?" MENU":clock_view?" CLOCK":" CALC");
    } else if (equal(s,"TIME")) {
        if (!rtc_ok) goto error;
        t=local_seconds();
        number(t/3600,2); append(":"); number(t/60%60,2); append(":"); number(t%60,2);
    } else if (equal(s,"TZ")) {
        append_zone();
    } else if (!menu.page && prefix(s,"TIME ") && rtc_ok && parse_time(s+5,&t)) {
        rtc_set(shifted_time(t,-zone_hours));
        append("OK");
    } else if (!menu.page && prefix(s,"TZ ") && parse_zone(s+3,&z)) {
        zone_hours=z;
        store_preferences();
        append("OK");
    } else if (!menu.page && rtc_ok && prefix(s,"SYNC ") && parse_sync(s+5,&t,&z)) {
        /* Validate both fields before writing either. */
        zone_hours=z;
        rtc_set(shifted_time(t,-zone_hours));
        store_preferences();
        append("OK");
    } else if (menu.waiting && rtc_ok && prefix(s,"PCSYNC ") && parse_sync(s+7,&t,&z)) {
        menu.local=t;
        menu.edited=true;
        menu.zone=z;
        leave_menu(true);
        append("OK");
    } else if (!menu.page && prefix(s,"BRIGHT ")) {
        int n=decimal(s+7);
        if (n<0 || n>100) goto error;
        brightness=visible_level((unsigned)n);
        store_preferences();
        set_brightness();
        append("OK");
    } else if (equal(s,"HID")) {
        append(keypad_on?"KBD=1":"KBD=0");
        append(configured?" USB=1":" USB=0");
        append((keyboard_leds&1)?" NUM=1":" NUM=0");
        append(" ACK="); number(keyboard_acks,1);
        append(" DATA="); number(keyboard_data_acks,1);
    } else if (!menu.page && equal(s,"HID ON") && configured && !usb_suspended && !enter_loader) {
        keypad_set(true);
        on_since=0;
        append("OK");
    } else if (equal(s,"HID OFF")) {
        menu.keyboard=false;
        keypad_set(false);
        append("OK");
    } else if (!menu.page && equal(s,"CLOCK")) {
        keypad_set(false);
        clock_view=true;
        append("OK");
    } else if (!menu.page && equal(s,"CALC") && has_rom) {
        keypad_set(false);
        calc_wake(&cpu);
        clock_view=false;
        append("OK");
    } else if (equal(s,"BEEP")) {
        beep(100);
        append("OK");
    } else if (equal(s,"KEYS")) {
        for (unsigned c=0;c<10;c++) response[used++]="0123456789ABCDEF"[key_column(c)];
    } else {
error:
        append("ERR");
    }
    append("\r\n");
}
static void hid_command(const uint8_t *request, unsigned n, uint8_t *reply) {
    if (n==CONTROL_PACKET && request[0]==0xa5) {
        firmware_reply(request,reply);
        return;
    }
    char text[40];
    if (!hid_parse_command(request,n,text)) { memcpy(reply,"ERR\r\n",5); return; }
    command(text);
    memcpy(reply,response,used);
}
static void receive(unsigned source, char c) {
    unsigned n=fill[source];
    if (c=='\r' || c=='\n') {
        fill[source]=0;
        if (n && n<sizeof(lines[0])) {
            lines[source][n]=0;
            command(lines[source]);
            if (source) usb_write(response,used);
            else for (unsigned i=0;i<used;i++) {
                while (!(USART(0)&BIT(7))) {}
                USART(4)=response[i];
            }
        }
    } else if (n<sizeof(lines[0])) {
        lines[source][n]=c;
        fill[source]++;
    }
}

/* A batch of ROM instructions can take longer than one USART1 character.
   Publish only complete lines to the main loop, where commands share the
   reply buffer with USB. Discard a damaged line through its delimiter. */
enum { USART1_IRQ = 37 };
static volatile char uart_rx[128];
static volatile uint8_t uart_read, uart_end;
static uint8_t uart_write;
static bool uart_drop;

static void uart_irq(void) {
    unsigned sr=USART(0);
    if (!(sr & (BIT(5)|BIT(3)))) return; /* RXNE or overrun */
    char c=(char)USART(4); /* Read SR then DR to clear error flags. */
    unsigned next=(uart_write+1)%sizeof uart_rx;
    if ((sr & 0xf) || next==uart_read) uart_drop=true;
    if (!uart_drop) {
        uart_rx[uart_write]=c;
        uart_write=next;
    }
    if (c=='\r' || c=='\n') {
        if (uart_drop) uart_write=uart_end;
        else uart_end=uart_write;
        uart_drop=false;
    }
}

static void uart_poll(void) {
    uint8_t end=uart_end;
    while (uart_read!=end) {
        char c=uart_rx[uart_read];
        uart_read=(uart_read+1)%sizeof uart_rx;
        receive(0,c);
    }
}

static void refresh(void) {
    uint8_t fresh[13];
    if (menu.page) {
        menu_frame(fresh,&menu,seconds(),ticks,rtc_ok);
    } else if (keypad_on) {
        memset(fresh,0,sizeof fresh);
        /* Flash P's point on a USB-confirmed key report. C's is Num Lock. */
        fresh[0]=0x73;
        if (keyboard_data_acks && !elapsed(ticks,keyboard_last_key,120)) fresh[0]|=0x80;
        fresh[1]=0x39 | ((keyboard_leds&1) ? 0x80 : 0);
    } else if (clock_view) {
        if (rtc_ok) time_frame(fresh, local_seconds(), LI3301A_GLYPHS);
        else memset(fresh,0x40,13);
    } else memcpy(fresh,cpu.lcd.pos_bytes,13);
    /* A pulsing minus at the far left indicates low battery in clock view. */
    if (!menu.page && clock_view && low_battery && (ticks&512)) fresh[6]=0x40;
    __asm volatile("cpsid i" ::: "memory");
    for (unsigned i=0; i<13; ++i) next_frame[i]=fresh[i];
    __asm volatile("cpsie i" ::: "memory");
}

static void scan_keys(void) {
    for (int col=0;col<10;col++) {
        low(B,6+col);
        delay_us(4);
        unsigned rows=~REG(A+8)&15;
        high(B,6+col);
        for (int row=0;row<4;row++) {
            unsigned k=row*10+col;
            bool pressed=rows&BIT(row);
            if (pressed==down[k]) { debounce[k]=0; continue; }
            if (++debounce[k]<8) continue;
            debounce[k]=0;
            down[k]=pressed;
            key_event(LI3301A_KEYMAP[k].id,pressed);
        }
    }
    key_timers();
}

static void io_init(void) {
    gpio(0x40011000u,13,0); /* unused PC13 */
    low(B,0); gpio(B,0,2);
    low(B,3); gpio(B,3,2);  /* PB3 was JTDO until SWD-only remap */
    gpio(B,4,4);           /* S1 selects GND or 3V3 through R25 */
    sense_start=ticks-SENSE_INTERVAL_MS;
    gpio(B,1,0);
    gpio(B,5,4);
    for (int i=6;i<16;i++) { high(B,i); gpio(B,i,6); }
    for (int i=0;i<4;i++) { high(A,i); gpio(A,i,8); }
    gpio(A,6,4);
    gpio(A,9,0xb);
    high(A,10); gpio(A,10,8);
    gpio(A,11,4); gpio(A,12,4);
    beep(0);
    uart_read=uart_end=uart_write=0;
    uart_drop=false;
    USART(8)=625;
    USART(12)=BIT(13)|BIT(5)|BIT(3)|BIT(2);
    REG(0xe000e284u)=BIT(USART1_IRQ-32);
    REG(0xe000e104u)=BIT(USART1_IRQ-32);
    delay_us(1000);
    display_on();
    usb_connect(!read_pin(B,5));
}

static void stop(void) {
    /* EXTI0 on PA0 (K37, only COL10 held low), EXTI4 on S1, EXTI5 on VBUS_N.
       Use Stop, not Standby: keep SRAM, GPIO levels and RTC backup power. */
    beep(0);
    usb_connect(false);
    display_off();
    sense_off();
    REG(0xe000e184u)=BIT(USART1_IRQ-32);
    USART(12)=0;
    gpio(A,9,0);
    gpio(A,10,0);
    /* The USB transceiver is off. Disable floating digital inputs in Stop. */
    gpio(A,6,0); gpio(A,11,0); gpio(A,12,0);
    for (int i=6;i<15;i++) high(B,i);
    low(B,15);
    REG(0x4001000cu)=BIT(4)|BIT(0);
    uint32_t wake=BIT(0)|BIT(4)|BIT(5);
    EXTI(0)=wake;
    EXTI(8)=BIT(4);
    EXTI(12)=wake;
    EXTI(20)=wake;
    REG(0xe000e100u)=BIT(6)|BIT(10)|BIT(23);
    delay_us(10);
    __asm volatile("cpsid i" ::: "memory");
    SYSTICK(0)=0;
    REG(0xe000ed04u)=BIT(25);
    PWR=(PWR&~BIT(1))|BIT(0)|BIT(2);
    SCB_SCR=BIT(2);
    if (read_pin(A,0) && read_pin(B,4)==mode.high) __asm volatile("dsb; wfi; isb" ::: "memory");
    SCB_SCR=0;
    EXTI(0)=0;
    EXTI(20)=wake;
    REG(0xe000e180u)=BIT(6)|BIT(10)|BIT(23);
    REG(0xe000e280u)=BIT(6)|BIT(10)|BIT(23);
    clocks();
    __asm volatile("cpsie i" ::: "memory");
    if (rtc_ok) rtc_sync();
    io_init();
    memset(debounce,0,sizeof debounce);
    memset(down,0,sizeof down);
    memset(cpu.key_held,0,sizeof cpu.key_held);
    memset(fill,0,sizeof fill);
    idle_since=ticks;
    second_down=false;
    on_since=k1_since=off_pressed=0;
    sleep_requested=false;
    if (has_rom) calc_wake(&cpu);
}

/* CRC of the repository's documented 4 KiB raw ROM in the last flash pages. */
static bool check_rom(void) {
    return crc32_bytes(LI3301A_ROM,4096)==0xb88af670u;
}

extern uint32_t _stack, _init, _data, _edata, _bss, _ebss;
void reset(void) {
    uint32_t *dst=&_data, *src=&_init;
    while (dst<&_edata) *dst++=*src++;
    for (dst=&_bss; dst<&_ebss; ) *dst++=0;
    clocks();
    rtc_start();
    has_rom=check_rom();
    li3301a_reset_at(&cpu,0,127,15);
    io_init();
    mode.high=read_pin(B,4);
    clock_view=select_clock(has_rom,mode.high);
    idle_since=ticks;
    uint32_t last=0;
    for (;;) {
        if (attached==read_pin(B,5)) {
            usb_connect(!read_pin(B,5));
            idle_since=ticks;
        }
        usb_poll();
        firmware_poll();
        uart_poll();
        if (ticks!=last) {
            last=ticks;
            scan_keys();
            if (tone_end && (int32_t)(ticks-tone_end)>=0) beep(0);
            service_battery();
            if (mode_change(&mode,read_pin(B,4))) {
                second_down=false;
                if (menu.page) leave_menu(false);
                keypad_set(false);
                k1_since=0;
                clock_view=select_clock(has_rom,mode.high);
                if (!clock_view) calc_wake(&cpu);
                idle_since=ticks;
            }
            if (!menu.page) keypad_scan(down);
            refresh();
            /* ROM auto-off must not disconnect a USB session. Physical
               OFF still requests Stop, including with a cable attached. */
            if (off_pressed && elapsed(ticks,off_pressed,1000)) off_pressed=0;
            if (!menu.page && !second_down && has_rom && !cpu.run && !clock_view && !keypad_on && (!attached || off_pressed))
                sleep_requested=true;
            if (!menu.page && !second_down && !attached && ticks-idle_since>120000) sleep_requested=true;
            if (sleep_requested && !enter_loader) { stop(); continue; }
        }
        if (!menu.page && !second_down && !keypad_on && !clock_view && cpu.run) {
            for (int i=0;i<32 && cpu.run;i++) li3301a_step_autonomous(&cpu);
        } else if (!attached) __asm volatile("wfi");
    }
}
static void fault(void) { for (;;) {} }
__attribute__((section(".vectors"), used))
void (*const vectors[16+USART1_IRQ+1])(void) = {
    [0]=(void (*)(void))&_stack, [1]=reset, [2]=fault, [3]=fault,
    [4]=fault, [5]=fault, [6]=fault, [15]=sys_tick, [16+25]=scan_irq,
    [16+USART1_IRQ]=uart_irq
};
