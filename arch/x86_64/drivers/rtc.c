/* rtc.c — CMOS gerçek zaman saatinin okunması. */
#include "rtc.h"
#include "string.h"
#include "x86_64.h"

#define CMOS_INDEX 0x70
#define CMOS_DATA  0x71

#define RTC_SECOND   0x00
#define RTC_MINUTE   0x02
#define RTC_HOUR     0x04
#define RTC_DAY      0x07
#define RTC_MONTH    0x08
#define RTC_YEAR     0x09
#define RTC_STATUS_A 0x0A
#define RTC_STATUS_B 0x0B

#define RTC_UPDATING 0x80  /* Durum A */
#define RTC_BINARY   0x04  /* Durum B */
#define RTC_24_HOUR  0x02  /* Durum B */
#define RTC_PM       0x80  /* 12 saat kipinde saat alanı */
#define RTC_READ_LIMIT 10000

static uint8_t cmos_read(uint8_t reg)
{
    outb(CMOS_INDEX, reg);
    return inb(CMOS_DATA);
}

static bool rtc_read_sample(struct arch_rtc_sample *sample)
{
    if (cmos_read(RTC_STATUS_A) & RTC_UPDATING)
        return false;

    sample->second = cmos_read(RTC_SECOND);
    sample->minute = cmos_read(RTC_MINUTE);
    sample->hour   = cmos_read(RTC_HOUR);
    sample->day    = cmos_read(RTC_DAY);
    sample->month  = cmos_read(RTC_MONTH);
    sample->year   = cmos_read(RTC_YEAR);
    sample->mode   = cmos_read(RTC_STATUS_B);

    /* Okuma sırasında başlayan veya tamamlanan bir güncellemeyi yakala. */
    return !(cmos_read(RTC_STATUS_A) & RTC_UPDATING) &&
           cmos_read(RTC_SECOND) == sample->second;
}

static uint8_t bcd_to_binary(uint8_t value)
{
    uint8_t tens = value >> 4;
    uint8_t ones = value & 0x0F;
    return tens <= 9 && ones <= 9 ? tens * 10 + ones : UINT8_MAX;
}

static bool rtc_decode(struct arch_rtc_sample sample, struct arch_datetime *out)
{
    bool hour_24 = (sample.mode & RTC_24_HOUR) != 0;
    bool pm = !hour_24 && (sample.hour & RTC_PM);
    if (!hour_24)
        sample.hour &= (uint8_t)~RTC_PM;

    if (!(sample.mode & RTC_BINARY)) {
        sample.second = bcd_to_binary(sample.second);
        sample.minute = bcd_to_binary(sample.minute);
        sample.hour   = bcd_to_binary(sample.hour);
        sample.day    = bcd_to_binary(sample.day);
        sample.month  = bcd_to_binary(sample.month);
        sample.year   = bcd_to_binary(sample.year);
    }

    if (!hour_24) {
        if (sample.hour < 1 || sample.hour > 12)
            return false;
        /* 12 AM = 00:00, 12 PM = 12:00. */
        sample.hour = sample.hour % 12 + (pm ? 12 : 0);
    }

    if (sample.second > 59 || sample.minute > 59 || sample.hour > 23 ||
        sample.day < 1 || sample.day > 31 || sample.month < 1 ||
        sample.month > 12 || sample.year > 99)
        return false;

    *out = (struct arch_datetime){
        .year = 2000 + sample.year, .month = sample.month, .day = sample.day,
        .hour = sample.hour, .minute = sample.minute, .second = sample.second,
    };
    return true;
}

bool arch_rtc_read_with_raw(struct arch_datetime *out, struct arch_rtc_sample *raw)
{
    /* UIP takılı kalırsa veya örnekler uyuşmazsa sınırlı sayıda dene. */
    for (int i = 0; i < RTC_READ_LIMIT; i++) {
        struct arch_rtc_sample first, second;
        if (rtc_read_sample(&first) && rtc_read_sample(&second) &&
            memcmp(&first, &second, sizeof(first)) == 0) {
            if (!rtc_decode(second, out))
                return false;
            if (raw)
                *raw = second;
            return true;
        }
    }
    return false;
}

bool arch_rtc_read(struct arch_datetime *out)
{
    return arch_rtc_read_with_raw(out, NULL);
}
