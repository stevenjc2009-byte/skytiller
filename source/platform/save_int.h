// save_int.h - the file work shared by save.c and save_io.c (worker thread too: never log).
#ifndef SKY_SAVE_INT_H
#define SKY_SAVE_INT_H

#include <stdbool.h>
#include <stddef.h>

bool write_atomic(const char *path, const void *data, size_t size, char *err, size_t errn);
bool remove_all(const char *path, char *err, size_t errn);
void *read_with_bak(const char *path, size_t *size_out, bool *found);

#endif
