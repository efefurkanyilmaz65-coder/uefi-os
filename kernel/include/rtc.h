/* rtc.h — RTC tanı gösterimi için ham kayıt baytları. */
#ifndef KERNEL_RTC_H
#define KERNEL_RTC_H

#include "arch.h"

struct arch_rtc_sample {
    uint8_t second, minute, hour, day, month, year, mode;
};

/* Çözülmüş zamanı ve aynı tutarlı okumadaki ham baytları döndürür.
 * Ham baytlar gerekmiyorsa raw NULL olabilir. */
bool arch_rtc_read_with_raw(struct arch_datetime *out, struct arch_rtc_sample *raw);

#endif
