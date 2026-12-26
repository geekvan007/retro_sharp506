/* Retro 506 v1.2B / v1.3C, STM32F103C8T6, HSE 12 MHz / LSE 32768 Hz. */
#include "settings.h"

#define REG(a) (*(volatile uint32_t *)(a))
#define BIT(n) (1u << (n))
#define RCC(off) REG(0x40021000u+(off))
#define FLASH_ACR REG(0x40022000u)
#define PWR REG(0x40007000u)
#define RTC(off) REG(0x40002800u+(off))
#define BKP REG(0x40006c04u)
#define BKP_SETTINGS REG(0x40006c08u)
#define BKP_CHECK REG(0x40006c0cu)
#ifdef USER_AUTO_OFF
#define BKP_CALC_OFF REG(0x40006c10u)
#define BKP_CALC_CHECK REG(0x40006c14u)
#define BKP_CLOCK_OFF REG(0x40006c18u)
#define BKP_CLOCK_CHECK REG(0x40006c1cu)
#endif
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
static const clock_plan_t *plan;
#ifdef CALC_DYNAMIC_CLOCK
#include "calc_power.h"
static calc_power_t calc_power;
#endif
static unsigned last_battery_mhz, stop_count, wake_lines;
static uint32_t battery_mv, idle_since, tone_end, on_since;
static uint32_t sense_start;
static bool sensing;
static mode_input_t mode;
static unsigned brightness = 75;
static int zone_hours;
static settings_menu_t menu;
#ifdef USER_AUTO_OFF
static auto_off_t auto_off={AUTO_OFF_DEFAULT,AUTO_OFF_DEFAULT};
#endif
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
    uint32_t cycles=us*plan->mhz;
    uint32_t start=REG(0xe0001004u);
    while ((uint32_t)(REG(0xe0001004u)-start) < cycles) {}
}
static void sys_tick(void) { ticks++; }
static unsigned fill[2];
static uint8_t debounce[40], down[40];
static uint32_t k1_since, off_pressed;
static void receive(unsigned source, char c);
#include "usb_attach.h"
static usb_attach_t usb_link;
#ifdef USB_POWER_CHECK
#include "usb_power_check.h"
static usb_power_t usb_power;
static bool bus_activity;
#endif
#ifdef IDLE_MONITOR
#include "idle_monitor.h"
static idle_log_t idle_log;
#endif
#include "usb.h"
#include "update.h"
#ifdef STRICT_WAKE
#include "wake_report.h"
#endif

#ifdef VBUS_PROBE
/* PB5 is Q1's collector. Never configure it as an output. Release a
   reference probe before the main loop reads PB5 again. Leave the weak
   pull-up on only when it helped during a sustained USB suspend. */
static bool vbus_test_pin(bool assist) {
    high(B,5);
    gpio(B,5,8);
    delay_us(80);
    bool up=read_pin(B,5);
    if (!assist || !up) {
        if (up) {
            /* Restore the previous low level on a floating input. */
            low(B,5);
            delay_us(80);
        }
        gpio(B,5,4);
    }
    return up;
}
#include "vbus_probe.h"
static vbus_probe_t vbus_probe;
#endif

/* Prepare the PLL before masking interrupts. APB1 stays at SYSCLK/2 so
   TIM2, TIM1 and USART1 all see SYSCLK. Never change a running PLL. */
static void prepare_pll(void) {
    FLASH_ACR=BIT(4)|2;
    if (!(RCC(0)&BIT(24))) {
        /* Preserve SW while selecting HSE x6, USB /1.5 and ADC /6. */
        RCC(4)=(RCC(4)&3u)|(4u<<18)|BIT(16)|(2u<<14)|(4u<<8);
        RCC(0)|=BIT(24);
    }
    while (!(RCC(0)&BIT(25))) {}
}

static void select_sysclk(const clock_plan_t *target) {
    unsigned sw=target==&full_speed ? 2u : 1u;
    RCC(4)=(RCC(4)&~3u)|sw;
    while ((RCC(4)&12u)!=(sw<<2)) {}
    if (target==&battery_clock) {
        RCC(0)&=~BIT(24);
        while (RCC(0)&BIT(25)) {}
        RCC(4)&=~(3u<<14); /* ADC /2 only after SYSCLK is down to 12 MHz. */
        FLASH_ACR=BIT(4);
    }
    RCC(0)&=~BIT(0); /* HSI automatically restarts on exit from Stop. */
    plan=target;
    SYSTICK(4)=plan->mhz*1000u-1;
    SYSTICK(8)=0;
    SYSTICK(0)=7;
}

static void clocks(void) {
    RCC(0) |= BIT(16);
    while (!(RCC(0)&BIT(17))) {}
    prepare_pll();
    REG(0xe000ed20u) |= 0xe0000000u;
    select_sysclk(&full_speed);
    RCC(0x18) = BIT(0)|BIT(2)|BIT(3)|BIT(4)|BIT(11)|BIT(12)|BIT(14);
    RCC(0x1c) = BIT(0)|BIT(27)|BIT(28);
    REG(0xe000edfc) |= BIT(24);
    REG(0xe0001000) |= 1;
    /* Disable JTAG, retain SWD, remap TIM2_CH1 to PA15 (partial remap 1). */
    REG(0x40010004u) = (2u<<24)|BIT(8);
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
#ifdef USER_AUTO_OFF
    /* DR4..7 are separate from the existing time, brightness and zone. */
    uint16_t calc=timeout_word(auto_off.calc), clock=timeout_word(auto_off.clock);
    BKP_CALC_OFF=calc;
    BKP_CALC_CHECK=(uint16_t)~calc;
    BKP_CLOCK_OFF=clock;
    BKP_CLOCK_CHECK=(uint16_t)~clock;
#endif
}
#ifdef FLASH_PREFS
#include "preference_flash.h"
#ifdef CALC_STATE
static void state_resumed(void) { calc_activity(&calc_power,ticks); }
static bool state_transfer_busy(void) { return ram_transfer.stage!=RAM_IDLE; }
#endif
static bool key_sound;
static void beep(unsigned duration);
static void apply_values(pref_values_t v) {
    brightness=v.level;
    zone_hours=v.zone;
    auto_off=v.timers;
    key_sound=v.sound;
    store_preferences(); /* Mirror DR2..7 for older firmware. */
}
static bool save_values(unsigned level,int zone,auto_off_t timers,bool sound) {
    pref_values_t v={level,zone,timers,sound};
    if (!pref_save(PREF_FLASH,v)) return false;
    apply_values(v);
    return true;
}
#endif
static void rtc_start(void) {
    PWR |= BIT(8);
    decode_preferences(BKP_SETTINGS,BKP_CHECK,&brightness,&zone_hours);
#ifdef USER_AUTO_OFF
    auto_off.calc=timeout_read(BKP_CALC_OFF,BKP_CALC_CHECK);
    auto_off.clock=timeout_read(BKP_CLOCK_OFF,BKP_CLOCK_CHECK);
#endif
#ifdef FLASH_PREFS
    pref_values_t v;
    if (pref_latest(PREF_FLASH,&v)!=PREF_SLOTS) apply_values(v);
    else if (BKP_SETTINGS || BKP_CALC_OFF || BKP_CLOCK_OFF)
        save_values(brightness,zone_hours,auto_off,false); /* Migrate on first boot. */
#endif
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
    TIM1(0x34)=compare(plan,level);
}
#include "controls.h"

static void spi_start(void) {
    SPI(0)=BIT(15)|BIT(14)|BIT(9)|BIT(8)|BIT(6)|(plan->spi_br<<3)|BIT(2);
}
static void scan_start(void) {
    TIM1(0x2c)=plan->slot_ticks-1;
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
static void scan_pause(void) {
    TIM1(12)=0;
    REG(0xe000e180u)=BIT(25);
    TIM1(0)=0;
    high(A,8); gpio(A,8,2);
}

static void display_on(void) {
    high(B,0);
    delay_us(1500);
    high(A,8); gpio(A,8,2);
    gpio(A,4,2);
    gpio(A,5,0xb); gpio(A,7,0xb);
    spi_start();
    shift(0xffff);
    high(A,4); delay_us(1); low(A,4);
    slot=12;
    scan_start();
}
static void display_off(void) {
    scan_pause();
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
    TIM2(0x28)=plan->mhz-1;
    TIM2(0x2c)=249;
    TIM2(0x34)=125;
    TIM2(0x18)=0x68;
    TIM2(0x20)=1;
    TIM2(0x14)=1;
    gpio(A,15,0xa);
    TIM2(0)=1;
    tone_end=ticks+duration;
#ifdef FLASH_PREFS
    if (!tone_end) tone_end=1; /* Zero is reserved for silence. */
#endif
}

/* A change can be requested by S1, ON/C, UART, USB or a wakeup. Keep
   the LED supply on, with OE high while retiming the two timers. */
static void change_speed(const clock_plan_t *target) {
    if (target==&full_speed) prepare_pll();
    while (!(USART(0)&BIT(6))) {} /* Finish the last UART reply at its old baud. */
    __asm volatile("cpsid i" ::: "memory");
    scan_pause();
    SPI(0)=0;
    SYSTICK(0)=0;
    select_sysclk(target);
    USART(8)=uart_divisor(plan);
    if (tone_end) {
        TIM2(0x28)=plan->mhz-1;
        TIM2(0x14)=1;
    }
    spi_start();
    scan_start();
    __asm volatile("cpsie i" ::: "memory");
}

static void adc_init(void) {
    RCC(0x18)|=BIT(9);
    (void)RCC(0x18);
    ADC(8)=BIT(23)|1; /* ADCCLK is 12 MHz at full speed, 6 MHz on HSE. */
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
    if (RCC(0x18)&BIT(9)) {
        ADC(8)=0;
        RCC(0x18)&=~BIT(9);
    }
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
#ifdef USB_ENUM_TRACE
static void trace_hex(uint16_t n) {
    char text[5]={0};
    for (unsigned i=0;i<4;i++) text[i]="0123456789ABCDEF"[(n>>(12-4*i))&15];
    append(text);
}
#endif
#ifdef USB_SEGMENT_TRACE
#include "usb_segment_queries.h"
#endif
#ifdef IDLE_MONITOR
static void command_ok(void) {
    idle_since=ticks;
    append("OK");
}
static void report_idle(void) {
    if (!idle_log.valid) { append("NONE"); return; }
    append(idle_log.clock ? "CLOCK" : "CALC");
    const unsigned fields[]={idle_log.minutes,idle_log.peak_ms/1000u,
        idle_log.short_keys,idle_log.keys,idle_log.short_usb,idle_log.switches,
        idle_log.timed,idle_log.manual};
    for (unsigned i=0;i<sizeof fields/sizeof fields[0];i++) {
        append(" "); number(fields[i],1);
    }
}
#else
#define command_ok() append("OK")
#endif
static void command(const char *s) {
    used=0;
#ifndef IDLE_MONITOR
    idle_since=ticks;
#endif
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
#ifdef USER_AUTO_OFF
    } else if (equal(s,"AUTO_OFF")) {
        append("CALC="); number(auto_off.calc,1);
        append(" CLOCK="); number(auto_off.clock,1);
    } else if (!menu.page && prefix(s,"AUTO_OFF ")) {
#ifdef FLASH_PREFS
        auto_off_t timers;
        if (!parse_auto_off(s+9,&timers) || !save_values(brightness,zone_hours,timers,key_sound)) goto error;
#else
        if (!parse_auto_off(s+9,&auto_off)) goto error;
        store_preferences();
#endif
        command_ok();
#endif
#ifdef IDLE_MONITOR
    } else if (equal(s,"IDLE")) {
        report_idle();
#ifdef IDLE_GUARD
    } else if (equal(s,"IDLEWHY")) {
        if (!idle_log.valid) append("NONE");
        else {
            append("AGE="); number(idle_log.age_ms/1000u,1);
            append(" IDLE="); number(idle_log.last_idle_ms/1000u,1);
            append(" KEY="); number(idle_log.last_key,1);
            append(" HELD="); number(idle_log.longest_key,1);
            append(" MS="); number(idle_log.longest_ms,1);
        }
#endif
#endif
#ifdef STRICT_WAKE
    } else if (equal(s,"WAKE")) {
        append("SRC="); number(wake_report.source,1);
        append(" IRQ="); number(wake_report.pending,1);
        append(" REJECT="); number(wake_report.rejected,1);
        append(" ROW="); number(wake_report.last_reject,1);
#endif
    } else if (equal(s,"POWER")) {
        append("MHz="); number(plan->mhz,1);
        append(" BAT_MHz="); number(last_battery_mhz,1);
        append(" STOP="); number(stop_count,1);
        append(" EXTI="); number(wake_lines,1);
    } else if (equal(s,"USB")) {
        append("VBUS="); number(!read_pin(B,5),1);
        append(" CONFIG="); number(configured,1);
        append(" RETRY="); number(usb_link.retries,1);
#ifdef USB_SEGMENT_TRACE
#ifdef RAM_EXEC
    } else if (!ram_transfer.stage && diag_query(s)) {
#else
    } else if (diag_query(s)) {
#endif
        /* Already formatted. */
#endif
#ifdef VBUS_PROBE
#ifdef USB_POWER_CHECK
    } else if (equal(s,"USBCHK")) {
        append("PC="); number(usb_power.host,1);
        append(" DC="); number(usb_power.supply,1);
        append(" UP="); number(usb_power.removed,1);
        append(" MS="); number(usb_power.delay_ms,1);
        append(" EXT="); number(usb_power.retained,1);
#endif
    } else if (equal(s,"USBPIN")) {
        append("REF="); number(vbus_probe.reference,1);
        append(" TEST="); number(vbus_probe.result,1);
        append(" N="); number(vbus_probe.tests,1);
        append(" GAP="); number(vbus_probe.longest,1);
        append(" CR="); number((REG(B)>>20)&15,1);
        append(" ODR="); number((REG(B+12)>>5)&1,1);
#endif
    } else if (equal(s,"USBLOG")) {
        append("TRY="); number(usb_hist.attempts,1);
        append(" FAIL="); number(usb_hist.failures,1);
        append(" LAST="); number(usb_hist.last_failed,1);
        append(" NOW="); number(usb_hist.stage,1);
        append(" DROP="); number(usb_hist.unplugged,1);
#ifdef USB_ENUM_TRACE
    } else if (equal(s,"USBT1") || equal(s,"USBT2") || equal(s,"USBT3")) {
        const ep0_trace_t *tr=&traces[s[4]-'1'];
        append("R="); number(tr->resets,1);
        append(" Q="); number(tr->requests,1);
        append(" REQ="); trace_hex(tr->request);
        append(" V="); trace_hex(tr->value);
        append(" N="); number(tr->wanted,1);
        append(" TX="); number(tr->acked,1);
        append(" CFG="); number(tr->config_max,1);
        append(" F="); trace_hex(tr->flags);
#endif
    } else if (equal(s,"TIME")) {
        if (!rtc_ok) goto error;
        t=local_seconds();
        number(t/3600,2); append(":"); number(t/60%60,2); append(":"); number(t%60,2);
    } else if (equal(s,"TZ")) {
        append_zone();
    } else if (!menu.page && prefix(s,"TIME ") && rtc_ok && parse_time(s+5,&t)) {
        rtc_set(shifted_time(t,-zone_hours));
        command_ok();
    } else if (!menu.page && prefix(s,"TZ ") && parse_zone(s+3,&z)) {
#ifdef FLASH_PREFS
        if (!save_values(brightness,z,auto_off,key_sound)) goto error;
#else
        zone_hours=z;
        store_preferences();
#endif
        command_ok();
    } else if (!menu.page && rtc_ok && prefix(s,"SYNC ") && parse_sync(s+5,&t,&z)) {
        /* Validate both fields before writing either. */
#ifdef FLASH_PREFS
        if (!save_values(brightness,z,auto_off,key_sound)) goto error;
        rtc_set(shifted_time(t,-zone_hours));
#else
        zone_hours=z;
        rtc_set(shifted_time(t,-zone_hours));
        store_preferences();
#endif
        command_ok();
    } else if (menu.waiting && rtc_ok && prefix(s,"PCSYNC ") && parse_sync(s+7,&t,&z)) {
        menu.local=t;
        menu.edited=true;
        menu.zone=z;
        leave_menu(true);
#ifdef FLASH_PREFS
        if (menu.page) goto error;
#endif
        command_ok();
    } else if (!menu.page && prefix(s,"BRIGHT ")) {
        int n=decimal(s+7);
        if (n<0 || n>100) goto error;
#ifdef FLASH_PREFS
        if (!save_values(visible_level((unsigned)n),zone_hours,auto_off,key_sound)) goto error;
#else
        brightness=visible_level((unsigned)n);
        store_preferences();
#endif
        set_brightness();
        command_ok();
    } else if (equal(s,"HID")) {
        append(keypad_on?"KBD=1":"KBD=0");
        append(configured?" USB=1":" USB=0");
        append((keyboard_leds&1)?" NUM=1":" NUM=0");
#ifdef PC_MEDIA
        append((keyboard_leds&2)?" CAPS=1":" CAPS=0");
        append((keyboard_leds&4)?" SCR=1":" SCR=0");
#endif
        append(" ACK="); number(keyboard_acks,1);
        append(" DATA="); number(keyboard_data_acks,1);
    } else if (!menu.page && equal(s,"HID ON") && configured && !usb_suspended && !enter_loader) {
        keypad_set(true);
        on_since=0;
        command_ok();
    } else if (equal(s,"HID OFF")) {
        menu.keyboard=false;
#ifdef FLASH_PREFS
        if (clock_view && configured) clock_pc_handled=true;
#endif
        keypad_set(false);
        command_ok();
    } else if (!menu.page && equal(s,"CLOCK")) {
        keypad_set(false);
        clock_view=true;
#ifdef FLASH_PREFS
        clock_pc_handled=false;
#endif
        command_ok();
    } else if (!menu.page && equal(s,"CALC") && has_rom) {
        keypad_set(false);
        calc_wake(&cpu);
        clock_view=false;
        command_ok();
#ifdef FLASH_PREFS
#ifdef CALC_STATE
    } else if (equal(s,"STATE?")) {
        const calc_record_t *last=has_rom ? state_latest(STATE_FLASH) : NULL;
        append("S1="); number(last && (last->mask&1),1);
        append(" S2="); number(last && (last->mask&2),1);
        append(" BOOT="); number(last ? last->active : 0,1);
        append(" ");
        append(!has_rom ? "NO_ROM" : low_battery ? "LOW" :
               !cpu.cycles || !cpu.run ? "INIT" : "READY");
    } else if (!menu.page && !second_down && prefix(s,"STATE ")) {
        unsigned action=prefix(s+6,"SAVE ") ? STATE_SAVE : prefix(s+6,"LOAD ") ? STATE_LOAD :
                        prefix(s+6,"CLEAR ") ? STATE_CLEAR : STATE_NONE;
        if (!action) goto error;
        const char *slot=s+(action==STATE_CLEAR ? 12 : 11);
        if ((*slot!='1' && *slot!='2') || slot[1]) goto error;
        for (unsigned i=0;i<40;i++) if (down[i] || debounce[i]) goto error;
        if (!change_state(*slot-'0',action)) goto error;
        command_ok();
#endif
    } else if (equal(s,"BEEP?")) {
        append(key_sound ? "ON" : "OFF");
    } else if (!menu.page && (equal(s,"BEEP ON") || equal(s,"BEEP OFF"))) {
        if (!save_values(brightness,zone_hours,auto_off,equal(s,"BEEP ON"))) goto error;
        beep(key_sound ? KEY_TONE_MS : 0);
        command_ok();
#endif
    } else if (equal(s,"BEEP")) {
        beep(100);
        command_ok();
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
    static uint32_t shown=UINT32_MAX;
    uint8_t fresh[13];
    bool pc_indicator=show_pc_indicator(clock_view);
    if (!clock_view || menu.page || pc_indicator) shown=UINT32_MAX;
    if (menu.page) {
        menu_frame(fresh,&menu,seconds(),ticks,rtc_ok);
    } else if (pc_indicator) {
        memset(fresh,0,sizeof fresh);
        /* Flash P's point on a USB-confirmed keyboard report. */
        fresh[0]=0x73;
        if (keyboard_data_acks && !elapsed(ticks,keyboard_last_key,120)) fresh[0]|=0x80;
#ifdef PC_MEDIA
        fresh[1]=0x39;
#else
        fresh[1]=0x39 | ((keyboard_leds&1) ? 0x80 : 0);
#endif
    } else if (clock_view) {
        uint32_t local=local_seconds();
        bool warn=low_battery && (ticks&512);
        uint32_t key=local|(warn ? BIT(17) : 0);
#ifdef PC_MEDIA
        /* An LED output report can change between two RTC ticks. */
        key|=(uint32_t)pc_lock_lights()<<14;
#endif
        if (shown==key) return;
        shown=key;
        if (rtc_ok) time_frame(fresh,local,LI3301A_GLYPHS);
        else memset(fresh,0x40,13);
        if (warn) fresh[6]=0x40;
    } else memcpy(fresh,cpu.lcd.pos_bytes,13);
#ifdef PC_MEDIA
    if (keypad_on && !menu.page) fresh[12]=pc_lock_lights();
#endif
    __asm volatile("cpsid i" ::: "memory");
    for (unsigned i=0; i<13; ++i) next_frame[i]=fresh[i];
    __asm volatile("cpsie i" ::: "memory");
}

/* All columns low gives a single cheap any-key test. Only park after
   debouncing every release. A press resumes normal 1 ms matrix scans. */
static bool parked;
enum { COLUMNS=0xffc0 };
static void scan_keys(void) {
    bool idle=plan==&battery_clock;
#ifdef IDLE_MONITOR
    idle_log.pending_key=false;
#endif
    if (parked) {
        if (idle && (REG(A+8)&15)==15) {
            key_timers();
            return;
        }
        REG(B+16)=COLUMNS;
        parked=false;
        delay_us(4);
    }
    for (int col=0;col<10;col++) {
        low(B,6+col);
        delay_us(4);
        unsigned rows=~REG(A+8)&15;
        high(B,6+col);
        for (int row=0;row<4;row++) {
            unsigned k=row*10+col;
            bool pressed=rows&BIT(row);
#ifdef KEEP_WAKE_RESULT
            if (wake_contact(k,pressed)) {
                idle=false; /* Keep sampling through a debounced release. */
                idle_since=ticks;
                continue;
            }
#endif
#ifdef IDLE_MONITOR
            if (pressed || down[k] || debounce[k])
                idle_contact(&idle_log,pressed,down[k],debounce[k],DEBOUNCE_SAMPLES,
                             usb_link.phase!=USB_OFF,ticks,&idle_since);
#endif
            if (pressed || down[k]) {
                idle=false;
#ifdef CALC_DYNAMIC_CLOCK
                /* Boost on the first raw contact, through release debounce.
                   The ROM still sees only the normal debounced key events. */
                calc_activity(&calc_power,ticks);
#if defined(USER_AUTO_OFF) && !defined(IDLE_MONITOR)
                idle_since=ticks;
#endif
#endif
            }
#ifdef IDLE_GUARD
            bool was_down=down[k];
#endif
            debounce_key(down,debounce,k,pressed);
#ifdef IDLE_GUARD
            if ((was_down || down[k]) && (!down[k] || usb_link.phase==USB_OFF))
                idle_key_sample(&idle_log,k,down[k],!was_down,ticks);
#endif
        }
    }
    if (idle) {
        REG(B+16)=(uint32_t)COLUMNS<<16;
        parked=true;
    }
    key_timers();
}

static void io_init(bool keep_calc) {
#ifdef CALC_DYNAMIC_CLOCK
    if (!keep_calc) calc_activity(&calc_power,ticks);
#else
    (void)keep_calc;
#endif
    usb_link=(usb_attach_t){0};
#ifdef USB_POWER_CHECK
    power_clear(&usb_power);
    bus_activity=false;
#endif
    gpio(0x40011000u,13,0); /* unused PC13 */
    low(B,0); gpio(B,0,2);
    low(B,3); gpio(B,3,2);  /* PB3 was JTDO until SWD-only remap */
    gpio(B,4,4);           /* S1 selects GND or 3V3 through R25 */
    sense_start=ticks-SENSE_INTERVAL_MS;
    gpio(B,1,0);
#ifdef VBUS_PROBE
    vbus_probe.waiting=false;
    if (vbus_probe.result==PIN_HIGH) { high(B,5); gpio(B,5,8); }
    else
#endif
    gpio(B,5,4);
    parked=false;
    for (int i=6;i<16;i++) { high(B,i); gpio(B,i,6); }
    for (int i=0;i<4;i++) { high(A,i); gpio(A,i,8); }
    gpio(A,6,0);
    gpio(A,9,0xb);
    high(A,10); gpio(A,10,8);
    gpio(A,11,0); gpio(A,12,0);
    beep(0);
    uart_read=uart_end=uart_write=0;
    uart_drop=false;
    USART(8)=uart_divisor(plan);
    USART(12)=BIT(13)|BIT(5)|BIT(3)|BIT(2);
    REG(0xe000e284u)=BIT(USART1_IRQ-32);
    REG(0xe000e104u)=BIT(USART1_IRQ-32);
    delay_us(1000);
    display_on();
}

#ifdef VERIFY_ON_WAKE
/* Called with IRQs masked. Keep them masked until all EXTI sources have
   been disarmed and a real wake source has been confirmed. */
static uint32_t stop_once(bool had_usb,bool mode_high,bool wait_edge) {
    const uint32_t wake=BIT(0)|BIT(4)|BIT(5);
    const uint32_t irqs=BIT(6)|BIT(10)|BIT(23);
    SYSTICK(0)=0;
    REG(0xe000ed04u)=BIT(25);
    PWR=(PWR&~BIT(1))|BIT(0)|BIT(2);
    REG(0x4001000cu)=BIT(4)|BIT(0); /* EXTI4/5 on PB4/5, EXTI0 on PA0 */
    EXTI(8)=BIT(4);
    EXTI(12)=wake;
    EXTI(20)=wake;
    REG(0xe000e280u)=irqs;
    EXTI(0)=wake;
    REG(0xe000e100u)=irqs;
    SCB_SCR=BIT(2);
    if ((wait_edge || read_pin(A,0)) && read_pin(B,4)==mode_high &&
        (had_usb || read_pin(B,5)))
        __asm volatile("dsb; wfi; isb" ::: "memory");
    SCB_SCR=0;
    uint32_t pending=EXTI(20)&wake;
    if (!(RCC(4)&12u)) {
        ++stop_count;
        wake_lines=pending;
    }
    EXTI(0)=0;
    EXTI(20)=wake;
    REG(0xe000e180u)=irqs;
    REG(0xe000e280u)=irqs;
    /* Restore the cycle counter time base before sampling the matrix. */
    clocks();
    return pending;
}
#include "wake_matrix.h"
#endif

static void stop(bool calc_timeout) {
    /* EXTI0 on PA0 (K37, only COL10 held low), EXTI4 on S1, EXTI5 on VBUS_N.
       Use Stop, not Standby: keep SRAM, GPIO levels and RTC backup power. */
    beep(0);
    bool had_usb=!read_pin(B,5);
    if (attached) usb_connect(false);
    else gpio(A,6,0);
    display_off();
    sense_off();
    REG(0xe000e184u)=BIT(USART1_IRQ-32);
    USART(12)=0;
    gpio(A,9,0);
    gpio(A,10,0);
#ifdef VERIFY_ON_WAKE
    __asm volatile("cpsid i" ::: "memory");
    bool on_wake=wait_for_wake(had_usb,mode.high);
#else
    /* Disable Schmitt inputs on unused rows and released open drains.
       Keep PA0 pulled up and PB15 low for K37. io_init restores the matrix. */
    for (unsigned i=1;i<4;i++) gpio(A,i,0);
    for (unsigned i=6;i<15;i++) gpio(B,i,0);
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
    if (read_pin(A,0) && read_pin(B,4)==mode.high && read_pin(B,5)!=had_usb)
        __asm volatile("dsb; wfi; isb" ::: "memory");
    SCB_SCR=0;
#ifdef KEEP_WAKE_RESULT
    /* Sample before clearing EXTI or releasing COL10. PA0 may have gone
       low before WFI, or the contact may already be bouncing high. */
    bool on_wake=(EXTI(20)&BIT(0)) || !read_pin(A,0);
#endif
    /* Only a real Stop exit switches SYSCLK back to HSI. */
    if (!(RCC(4)&12u)) {
        ++stop_count;
        wake_lines=EXTI(20)&wake;
    }
    EXTI(0)=0;
    EXTI(20)=wake;
    REG(0xe000e180u)=BIT(6)|BIT(10)|BIT(23);
    REG(0xe000e280u)=BIT(6)|BIT(10)|BIT(23);
    clocks();
#endif
    __asm volatile("cpsie i" ::: "memory");
    if (rtc_ok) rtc_sync();
    io_init(calc_timeout);
    memset(debounce,0,sizeof debounce);
    memset(down,0,sizeof down);
#ifdef KEEP_WAKE_RESULT
    resume_matrix(calc_timeout,on_wake);
#endif
    if (!calc_timeout) memset(cpu.key_held,0,sizeof cpu.key_held);
    memset(fill,0,sizeof fill);
    idle_since=ticks;
#ifdef IDLE_GUARD
    idle_log.held_key=0; /* Stop discards the scan history. */
#endif
    second_down=false;
    on_since=k1_since=off_pressed=0;
    sleep_requested=false;
    if (!calc_timeout && has_rom) calc_wake(&cpu);
}

/* CRC of the repository's documented 4 KiB raw ROM in the last flash pages. */
static bool check_rom(void) {
#ifdef CALC_STATE
    return crc32_bytes(LI3301A_ROM,4096)==CALC_ROM_CRC;
#else
    return crc32_bytes(LI3301A_ROM,4096)==0xb88af670u;
#endif
}

#ifdef RAM_EXEC
/* Called from the foreground only, after the host has ACKed the final IN.
   Keep the current 72 MHz clock and DWT. The image owns the processor until reset. */
static void ram_poll(bool vbus) {
    if (ram_transfer.stage==RAM_IDLE) return;
    if (!vbus || !configured || usb_suspended || menu.page || sleep_requested ||
        enter_loader || low_battery || elapsed(ticks,ram_transfer.since,10000)) {
        ram_discard();
        return;
    }
    if (ram_transfer.stage!=RAM_PENDING || reply_busy ||
        !elapsed(ticks,ram_transfer.since,50)) return;
    if (crc32_bytes(ram_area.image,ram_transfer.size)!=ram_transfer.crc ||
        !ram_vectors(ram_area.image,ram_transfer.size)) {
        ram_discard();
        return;
    }
    ram_transfer.stage=RAM_HANDOFF;
    usb_connect(false);
    beep(0);
    display_off();
    sense_off();
    __asm volatile("cpsid i" ::: "memory");
    SYSTICK(0)=0;
    USART(12)=0;
    REG(0xe000ed04u)=BIT(25)|BIT(27);
    for (unsigned i=0;i<2;i++) {
        REG(0xe000e180u+i*4)=0xffffffffu;
        REG(0xe000e280u+i*4)=0xffffffffu;
    }
    REG(0xe000ed08u)=RAM_BASE;
    uint32_t entry;
    memcpy(&entry,ram_area.image+4,4);
    __asm volatile("dsb; isb; msr msp,%0; bx %1" :: "r"(RAM_STACK),"r"(entry) : "memory");
    __builtin_unreachable();
}
#endif
extern uint32_t _stack, _init, _data, _edata, _bss, _ebss;
void reset(void) {
    uint32_t *dst=&_data, *src=&_init;
    while (dst<&_edata) *dst++=*src++;
    for (dst=&_bss; dst<&_ebss; ) *dst++=0;
#ifdef RAM_EXEC
    memset(&diag,0,sizeof diag);
#endif
    clocks();
    rtc_start();
    has_rom=check_rom();
    li3301a_reset_at(&cpu,0,127,15);
#ifdef CALC_STATE
    if (has_rom) state_restore(STATE_FLASH,&cpu);
#endif
    io_init(false);
    mode.high=read_pin(B,4);
    clock_view=select_clock(has_rom,mode.high);
    idle_since=ticks;
    uint32_t last=0;
    for (;;) {
        bool vbus=!read_pin(B,5);
        SEG_LOG(diag_sample(!vbus));
#ifdef IDLE_MONITOR
        idle_usb(&idle_log,&usb_link,vbus,ticks,&idle_since);
#else
        if (vbus!=(usb_link.phase!=USB_OFF)) idle_since=ticks;
#endif
        if (!vbus && usb_link.phase!=USB_OFF) ++usb_hist.unplugged;
#ifdef USB_POWER_CHECK
        usb_action_t action=power_usb_step(&usb_power,&usb_link,ticks,vbus,configured);
#else
        usb_action_t action=usb_step(&usb_link,ticks,vbus,configured);
#endif
        if (action==USB_DETACH) {
#ifdef USB_POWER_CHECK
            if (usb_link.phase==USB_CHECK) {
                /* External power is still present. Retire the PHY for the
                   charge-only interval without counting a failed transfer. */
                usb_connect(false);
            } else
#endif
            {
                if (usb_hist.stage<USB_SEEN_CONFIG) usb_failed_attempt(&usb_hist);
                usb_connect(false);
                if (vbus) usb_hold_low();
            }
        } else if (action==USB_HOLD) usb_hold_low();
        else if (action==USB_RELEASE) gpio(A,6,0);
#ifdef CALC_DYNAMIC_CLOCK
        const clock_plan_t *target=calc_plan(&calc_power,ticks,clock_view,vbus);
#else
        const clock_plan_t *target=select_plan(clock_view,vbus);
#endif
        if (target!=plan) change_speed(target);
        if (action==USB_ATTACH) {
#ifdef USB_POWER_CHECK
            /* The quiet interval left PA6 floating. Restore the normal
               pre-attach state before usb_connect() enables the pull-up. */
            usb_hold_low();
#endif
            usb_connect(true);
            SEG_LOG(diag.since=usb_link.since);
        }
        if (!vbus) last_battery_mhz=plan->mhz;
#ifdef USB_POWER_CHECK
        if (attached && usb_link.phase!=USB_CHECK) {
            /* A silent HID device still sees SOF frames. Clear only SOF,
               leaving RESET, WKUP and endpoint events for usb_poll(). */
            uint16_t flags=ISTR;
            if (flags&0x9600u) bus_activity=true;
            if (flags&0x0200u) ISTR=(uint16_t)~0x0200u;
            usb_poll();
        }
#else
        usb_poll();
#endif
#ifdef RAM_EXEC
        ram_poll(vbus);
#endif
        firmware_poll();
        uart_poll();
        if (ticks!=last) {
            last=ticks;
#ifdef VBUS_PROBE
            /* Probe only on a configured host. No change to charger,
               startup, loader, update or transient disconnect handling. */
            vbus_observe(&vbus_probe,last,vbus && attached && configured &&
                         !enter_loader && ram_transfer.stage==RAM_IDLE,usb_suspended);
#endif
#ifdef USB_POWER_CHECK
            bool blocked=enter_loader || sleep_requested || ram_transfer.stage!=RAM_IDLE;
            if (power_check_due(&usb_power,&usb_link,last,configured,usb_suspended,
                                bus_activity || (attached && (ISTR&0x9600u)),blocked)) {
                /* Do not drive either data pin. Check PB5 with just the
                   external D+ pull-up released, before powering off USB. */
                gpio(A,6,0);
                SEG_LOG(diag_mark(usb_power.checking==CHECK_HOST?'P':'N'));
            }
            bus_activity=false;
#endif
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
#ifdef FLASH_PREFS
            bool busy=enter_loader;
#ifdef RAM_EXEC
            busy|=ram_transfer.stage!=RAM_IDLE;
#endif
            clock_pc_step(clock_view,configured,usb_suspended,menu.page,busy);
            if (keypad_on) on_since=0; /* ON held across USB configuration. */
            /* Do not type a key already in its press debounce on connection. */
            if (!menu.page) {
                bool pending=false;
                if (wait_release) for (unsigned i=0;i<40;i++) pending|=debounce[i]!=0;
                if (!pending) keypad_scan(down);
            }
#else
            if (!menu.page) keypad_scan(down);
#endif
            refresh();
            /* ROM auto-off must not disconnect a USB session. Physical
               OFF still requests Stop, including with a cable attached. */
            bool calc_timeout=false;
            if (off_pressed && elapsed(ticks,off_pressed,1000)) off_pressed=0;
#ifdef USER_AUTO_OFF
            if (!menu.page && !second_down) {
                if (has_rom && !cpu.run && !clock_view && !keypad_on) {
                    if (off_pressed) sleep_requested=true;
                    else calc_wake(&cpu); /* Only the selected timer may expire. */
                }
#ifdef IDLE_MONITOR
                bool due=idle_due(&idle_log,auto_off,clock_view,vbus,ticks,idle_since,DEBOUNCE_SAMPLES);
                if (!vbus && !enter_loader && (sleep_requested || due))
                    idle_count(sleep_requested ? &idle_log.manual : &idle_log.timed);
                if (due) {
#else
                if (idle_timeout(auto_off,clock_view,vbus,ticks,idle_since)) {
#endif
#ifdef KEEP_WAKE_RESULT
                    calc_timeout=!clock_view && !sleep_requested;
#endif
                    sleep_requested=true;
                }
            }
#else
            if (!menu.page && !second_down && has_rom && !cpu.run && !clock_view && !keypad_on && (!vbus || off_pressed))
                sleep_requested=true;
            if (!menu.page && !second_down && !vbus && ticks-idle_since>120000) sleep_requested=true;
#endif
            if (sleep_requested && !enter_loader) { stop(calc_timeout); continue; }
        }
        if (!menu.page && !second_down && !keypad_on && !clock_view && cpu.run) {
#ifdef CALC_DYNAMIC_CLOCK
            /* Scan and refresh stay live. The next pass applies any pending
               speed change before running another emulated instruction. */
            if (calc_waiting(&calc_power)) {
                if (plan==&battery_clock) __asm volatile("wfi");
            } else if (plan==&full_speed) calc_batch(&calc_power,&cpu,ticks);
#else
            for (int i=0;i<32 && cpu.run;i++) li3301a_step_autonomous(&cpu);
#endif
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
