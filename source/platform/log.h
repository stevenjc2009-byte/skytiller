// log.h - tiny diagnostic log: svcOutputDebugString (shows in the emulator log);
// the autotest log also receives every line.
#ifndef SKY_LOG_H
#define SKY_LOG_H

#define LOG_LINE_LEN 96

void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// Optional sink called with every formatted line (autotest uses it).
void log_set_sink(void (*sink)(const char *line));

#endif
