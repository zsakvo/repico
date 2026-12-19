#include "lunar.h"
#include <stdio.h>

bool lunar_date(int32_t day, char out[96])
{
    static const uint32_t years[] = {
#include "months.inc"
    };
    static const char *const names[] = {"正","二","三","四","五","六","七","八","九","十","冬","腊"};
    static const char *const digit[] = {"一","二","三","四","五","六","七","八","九","十"};
    static const char stems[][4] = {"甲","乙","丙","丁","戊","己","庚","辛","壬","癸"};
    static const char branches[][4] = {"子","丑","寅","卯","辰","巳","午","未","申","酉","戌","亥"};
    out[0] = 0;
    if (day < -25537 || day > 47846) return false;
    day += 25537; // Gregorian 1900-01-31 = lunar 1900-01-01.
    for (int y = 0; y <= 200; ++y) {
        uint32_t bits = years[y];
        int leap = bits >> 13;
        for (int m = 0; m < 12 + !!leap; ++m) {
            int n = 29 + ((bits >> m) & 1);
            if (day < n) {
                int number = m - (leap && m >= leap);
                const char *prefix = day < 10 ? "初" : day < 19 ? "十" :
                                     day == 19 ? "二" : day == 29 ? "三" : "廿";
                // Lunar 1900 is 庚子. Change the year only when 正月初一 arrives.
                snprintf(out,96,"%s%s年 %s%s月%s%s",stems[(y+6)%10],branches[y%12],
                         leap && m == leap ? "闰" : "",names[number],prefix,digit[day % 10]);
                return true;
            }
            day -= n;
        }
    }
    return false;
}
