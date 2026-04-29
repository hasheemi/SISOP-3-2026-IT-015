#ifndef PROTOKOL_H
#define PROTOKOL_H

#include <stdio.h>
#include <string.h>
#include <time.h>

// definisikan konstant
#define PORT 8080
#define MAX_CLIENTS 100
#define BUFFER_SIZE 1024
#define ADMIN_NAME "The Knights"
#define ADMIN_PASS "protocol7"
#define LOG_FILE "history.log"

// Tipe pesan
#define MSG_CHAT 1    // pesan chat biasa
#define MSG_SYSTEM 2  // pesan sistem (connect/disconnect)
#define MSG_RPC 3     // perintah admin
#define MSG_AUTH 4    // autentikasi admin
#define MSG_NAME 5    // registrasi nama user

// Struct pesan yang dikirim lewat socket - Message
typedef struct {
  int type;
  char sender[64];
  char content[BUFFER_SIZE];
} Message;

// Fungsi logging 
static inline void write_log(const char* level, const char* content) {
  FILE* f = fopen(LOG_FILE, "a");
  if (!f) return;

  time_t now = time(NULL);
  struct tm* t = localtime(&now);

  fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%s]\n",
          t->tm_year + 1900,
          t->tm_mon + 1,
          t->tm_mday,
          t->tm_hour,
          t->tm_min,
          t->tm_sec,
          level,
          content);

  fclose(f);
}
#endif
