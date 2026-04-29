#include "protokol.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

// isikan fungsi log yang lengkap
void write_log(const char* level, const char* content) {
  FILE* f = fopen(LOG_FILE, "a");
  if (!f) return;

  time_t now = time(NULL);
  struct tm* t = localtime(&now);

  // format waktu
  fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%s]\n", t->tm_year + 1900,
          t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec, level,
          content);

  fclose(f);
}