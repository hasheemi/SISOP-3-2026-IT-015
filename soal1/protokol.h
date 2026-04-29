#ifndef PROTOKOL_H
#define PROTOKOL_H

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

// Fungsi logging , masih definisi
void write_log(const char* level, const char* content);

#endif