#ifndef SKY_SELFTEST_H
#define SKY_SELFTEST_H
// Two in-process fake clients join, swap a craft, the world is saved and loaded back.
// dataDir may be NULL (memory only) or a writable directory (also exercises the file store).
// Returns 0 = ok; on failure prints what failed.
int server_selftest(const char *dataDir);
#endif
