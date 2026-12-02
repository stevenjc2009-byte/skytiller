// log.c - see log.h
#include "log.h"

#include <3ds.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void (*s_sink)(const char *line);

void log_set_sink(void (*sink)(const char *line)) { s_sink = sink; }

void log_printf(const char *fmt, ...)
{
    char dst[LOG_LINE_LEN];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dst, LOG_LINE_LEN, fmt, ap);
    va_end(ap);
    svcOutputDebugString(dst, (s32)strlen(dst));
    if (s_sink) s_sink(dst);
}
