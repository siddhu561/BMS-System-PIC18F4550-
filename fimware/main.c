/*
 * PIC18F4550 3S battery monitor - MPLAB XC8, 20 MHz crystal.
 *
 * This is a monitoring prototype. No charge/discharge cutoff or balancing
 * outputs are controlled. Do not use its status text as battery protection.
 *
 * Assumed wiring (check the PCB before powering a battery):
 * AN0/RA0 = B1 tap, AN1/RA1 = B2 tap, AN3/RA3 = B+ tap.
 * Each tap uses 22k from tap to ADC and 10k from ADC to B-.
 * AN2/RA2 = 10k NTC to B-, 10k pull-up to regulated 5 V.
 * AN4/RA5 = ACS712-05B output, 2.5 V at zero, 185 mV/A.
 * LCD 16x2, 8-bit: RD0..RD7 = D0..D7, RB0 = RS, RB1 = E, RW = GND.
 * RC6/TX = UART at 9600 baud (level-shift before connecting a 3.3 V module).
 * PIC VDD = regulated 5 V; PIC VSS and battery B- share ground.
 * Adjust ADC_REF_MV and sensor constants after measuring your hardware.
 */

#include <xc.h>
#include <stdint.h>
#include <stdio.h>

#pragma config FOSC = HS
#pragma config CPUDIV = OSC1_PLL2
#pragma config WDT = OFF
#pragma config LVP = OFF
#pragma config PBADEN = OFF
#pragma config MCLRE = ON

#define _XTAL_FREQ              20000000UL
#define ADC_REF_MV              5000UL
#define DIVIDER_TOP_OHM         22000UL
#define DIVIDER_BOTTOM_OHM      10000UL
#define ACS_ZERO_MV            2500L
#define ACS_MV_PER_A            185L

typedef enum {
    STATUS_NORMAL,
    STATUS_WARNING,
    STATUS_HIGH_RISK,
    STATUS_SENSOR_FAULT
} status_t;

typedef struct {
    uint16_t cell1_mv;
    uint16_t cell2_mv;
    uint16_t cell3_mv;
    uint16_t pack_mv;
    int32_t current_ma;
    int16_t temperature_c;
    uint8_t soc_est_pct;
    uint32_t power_mw;
    status_t status;
} bms_reading_t;

/* Approximate ADC codes for a 10k B3950 NTC with a 10k pull-up at 5 V.
 * The thermometer is only reported within 0..70 C; verify against a probe. */
static const uint16_t ntc_adc[] = {783, 680, 568, 512, 455, 354, 270, 204, 153};
static const int16_t ntc_c[] = {0, 10, 20, 25, 30, 40, 50, 60, 70};

static void lcd_command(uint8_t command)
{
    LATBbits.LATB0 = 0;
    LATD = command;
    LATBbits.LATB1 = 1;
    __delay_us(2);
    LATBbits.LATB1 = 0;
    __delay_ms(2);
}

static void lcd_data(char value)
{
    LATBbits.LATB0 = 1;
    LATD = (uint8_t)value;
    LATBbits.LATB1 = 1;
    __delay_us(2);
    LATBbits.LATB1 = 0;
    __delay_us(50);
}

static void lcd_init(void)
{
    __delay_ms(30);
    lcd_command(0x38); /* 8-bit, two lines */
    lcd_command(0x0C); /* display on */
    lcd_command(0x06); /* cursor increments */
    lcd_command(0x01);
}

static void lcd_line(uint8_t row, const char *text)
{
    uint8_t i;
    lcd_command(row ? 0xC0 : 0x80);
    for (i = 0; i < 16; i++) {
        lcd_data(*text ? *text++ : ' ');
    }
}

static void uart_init(void)
{
    TRISCbits.TRISC6 = 0;
    TXSTAbits.SYNC = 0;
    BAUDCONbits.BRG16 = 0;
    TXSTAbits.BRGH = 1;
    SPBRG = 129; /* 20 MHz / [16 * (129 + 1)] = 9615 baud */
    RCSTAbits.SPEN = 1;
    TXSTAbits.TXEN = 1;
}

static void uart_text(const char *text)
{
    while (*text) {
        while (!PIR1bits.TXIF) { }
        TXREG = *text++;
    }
}

static void adc_init(void)
{
    TRISA = 0x2F;  /* RA0, RA1, RA2, RA3, RA5 inputs */
    CMCON = 0x07;  /* comparators off */
    ADCON1 = 0x09; /* VDD/VSS reference; AN0..AN4 analog */
    ADCON2 = 0xBD; /* right aligned, 20 TAD acquisition, Fosc/16 */
    ADCON0 = 0x01; /* AN0, ADC on */
}

static uint16_t adc_read(uint8_t channel)
{
    ADCON0 = (uint8_t)((channel << 2) | 0x01);
    ADCON0bits.GO = 1;
    while (ADCON0bits.GO) { }
    return (uint16_t)(((uint16_t)ADRESH << 8) | ADRESL);
}

static uint16_t adc_average(uint8_t channel)
{
    uint8_t i;
    uint32_t sum = 0;
    for (i = 0; i < 8; i++) {
        sum += adc_read(channel);
    }
    return (uint16_t)((sum + 4UL) / 8UL);
}

static uint16_t tap_mv(uint16_t raw)
{
    uint32_t mv = ((uint32_t)raw * ADC_REF_MV + 511UL) / 1023UL;
    mv = mv * (DIVIDER_TOP_OHM + DIVIDER_BOTTOM_OHM) / DIVIDER_BOTTOM_OHM;
    return (uint16_t)mv;
}

static int16_t ntc_temperature(uint16_t raw)
{
    uint8_t i;
    if (raw > ntc_adc[0] || raw < ntc_adc[8]) {
        return -127; /* missing, shorted or outside calibrated range */
    }
    for (i = 0; i < 8; i++) {
        if (raw >= ntc_adc[i + 1]) {
            return (int16_t)(ntc_c[i] +
                ((int32_t)(ntc_adc[i] - raw) * (ntc_c[i + 1] - ntc_c[i])) /
                (ntc_adc[i] - ntc_adc[i + 1]));
        }
    }
    return 70;
}

static uint32_t magnitude(int32_t value)
{
    return (uint32_t)(value < 0 ? -value : value);
}

static void bms_sample(bms_reading_t *b)
{
    uint16_t tap1 = tap_mv(adc_average(0));
    uint16_t tap2 = tap_mv(adc_average(1));
    uint16_t tap3 = tap_mv(adc_average(3));
    uint16_t current_adc = adc_average(4);
    uint16_t ntc_raw = adc_average(2);
    int32_t current_sensor_mv = (int32_t)current_adc * ADC_REF_MV / 1023L;
    uint16_t avg_cell_mv;

    b->pack_mv = tap3;
    b->cell1_mv = tap1;
    b->cell2_mv = tap2 >= tap1 ? tap2 - tap1 : 0;
    b->cell3_mv = tap3 >= tap2 ? tap3 - tap2 : 0;
    b->current_ma = (current_sensor_mv - ACS_ZERO_MV) * 1000L / ACS_MV_PER_A;
    b->temperature_c = ntc_temperature(ntc_raw);
    b->power_mw = (uint32_t)b->pack_mv * magnitude(b->current_ma) / 1000UL;

    /* Rough voltage-only SOC indicator, not coulomb counting or a calibrated SOC.
     * Under load, lithium-ion voltage is not a reliable charge percentage. */
    avg_cell_mv = (uint16_t)(b->pack_mv / 3U);
    if (avg_cell_mv <= 3000U) b->soc_est_pct = 0;
    else if (avg_cell_mv >= 4200U) b->soc_est_pct = 100;
    else b->soc_est_pct = (uint8_t)((avg_cell_mv - 3000U) / 12U);

    b->status = STATUS_NORMAL;
    if (tap1 < 2000U || tap2 <= tap1 || tap3 <= tap2 ||
        b->temperature_c == -127 || current_adc < 10U || current_adc > 1013U) {
        b->status = STATUS_SENSOR_FAULT;
    } else if (b->cell1_mv < 3000U || b->cell2_mv < 3000U ||
               b->cell3_mv < 3000U || b->cell1_mv > 4250U ||
               b->cell2_mv > 4250U || b->cell3_mv > 4250U ||
               magnitude(b->current_ma) >= 4500UL || b->temperature_c >= 60) {
        b->status = STATUS_HIGH_RISK;
    } else if (b->cell1_mv < 3300U || b->cell2_mv < 3300U ||
               b->cell3_mv < 3300U || b->cell1_mv > 4150U ||
               b->cell2_mv > 4150U || b->cell3_mv > 4150U ||
               magnitude(b->current_ma) >= 3600UL || b->temperature_c >= 45) {
        b->status = STATUS_WARNING;
    }
}

static const char *status_name(status_t status)
{
    switch (status) {
        case STATUS_WARNING:      return "WARNING";
        case STATUS_HIGH_RISK:    return "HIGH RISK";
        case STATUS_SENSOR_FAULT: return "SENSOR FAULT";
        default:                  return "NORMAL";
    }
}

static void lcd_voltage(char *line, const char *label, uint16_t mv)
{
    sprintf(line, "%s %u.%03u V", label,
            (unsigned)(mv / 1000U), (unsigned)(mv % 1000U));
}

static void lcd_show(uint8_t page, const bms_reading_t *b)
{
    char line1[17] = "";
    char line2[17] = "";
    uint32_t current_abs = magnitude(b->current_ma);

    switch (page) {
        case 0:
            sprintf(line1, "CELL 1");
            lcd_voltage(line2, "C1", b->cell1_mv);
            break;
        case 1:
            lcd_voltage(line1, "C2", b->cell2_mv);
            lcd_voltage(line2, "C1+C2", b->cell1_mv + b->cell2_mv);
            break;
        case 2:
            lcd_voltage(line1, "C3", b->cell3_mv);
            lcd_voltage(line2, "PACK", b->pack_mv);
            break;
        case 3:
            sprintf(line1, "I %c%lu.%03lu A", b->current_ma < 0 ? '-' : '+',
                    (unsigned long)(current_abs / 1000UL),
                    (unsigned long)(current_abs % 1000UL));
            sprintf(line2, "%s", status_name(b->status));
            break;
        case 4:
            sprintf(line1, "POWER");
            sprintf(line2, "%lu.%03lu W", (unsigned long)(b->power_mw / 1000UL),
                    (unsigned long)(b->power_mw % 1000UL));
            break;
        case 5:
            if (b->temperature_c == -127) sprintf(line1, "TEMP N/A");
            else sprintf(line1, "TEMP %d C", (int)b->temperature_c);
            sprintf(line2, "%s", status_name(b->status));
            break;
        default:
            sprintf(line1, "SOC EST %u%%", (unsigned)b->soc_est_pct);
            sprintf(line2, "SOH N/A"); /* requires a measured capacity test */
            break;
    }
    lcd_line(0, line1);
    lcd_line(1, line2);
}

static void uart_send(const bms_reading_t *b)
{
    char field[40];
    sprintf(field, "BMS,%u,%u,%u,%u,", (unsigned)b->cell1_mv,
            (unsigned)b->cell2_mv, (unsigned)b->cell3_mv,
            (unsigned)b->pack_mv);
    uart_text(field);
    sprintf(field, "%ld,", (long)b->current_ma);
    uart_text(field);
    if (b->temperature_c == -127) uart_text("NA,");
    else {
        sprintf(field, "%d,", (int)b->temperature_c);
        uart_text(field);
    }
    sprintf(field, "%u,NA,", (unsigned)b->soc_est_pct);
    uart_text(field);
    uart_text(status_name(b->status));
    uart_text("\r\n");
}

void main(void)
{
    bms_reading_t reading;
    uint8_t page = 0;

    LATB = 0;
    LATD = 0;
    TRISBbits.TRISB0 = 0;
    TRISBbits.TRISB1 = 0;
    TRISD = 0;
    adc_init();
    lcd_init();
    uart_init();

    while (1) {
        bms_sample(&reading);
        lcd_show(page, &reading);
        uart_send(&reading);
        page = (uint8_t)((page + 1U) % 7U);
        __delay_ms(1000);
        __delay_ms(1000);
    }
}
