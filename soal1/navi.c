// include semua library
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
// include protokol untuk konstant
#include "protokol.h"

static int sock_fd = -1;
static char my_name[64];
static volatile int connected = 1;
static int is_admin = 0;

// handler signal terminate
void handle_sigint(int sig) {
  (void)sig;
  if (sock_fd >= 0 && connected) {
    Message msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = MSG_CHAT;
    // kirim massage /exit agar terbaca user meninggalakan navi
    strncpy(msg.sender, my_name, 64);
    strcpy(msg.content, "/exit");
    send(sock_fd, &msg, sizeof(msg), 0);
  }
  connected = 0;
  // tutup socket dan print diskoneksi
  close(sock_fd);
  printf("\n[System] Disconnecting from The Wired...\n");
  exit(0);
}

// handler penerima pesan
void* receiver_thread(void* arg) {
  (void)arg;
  Message msg;

  // loop terus selama connected
  // terima semua pesan yang masuk
  while (connected) {
    // cek koneksi
    int bytes = recv(sock_fd, &msg, sizeof(Message), 0);
    if (bytes <= 0) {
      printf("\n[System] Connection lost.\n");
      connected = 0;
      break;
    }

    // tampilkan pesan sesuai jenis
    if (msg.type == MSG_SYSTEM || msg.type == MSG_RPC) {
      // format chat dari sistem
      printf("\n%s\n", msg.content);
    } else if (msg.type == MSG_CHAT) {
      // format chat biasa
      // format: [pengirim]: pesan
      printf("\n[%s]: %s\n", msg.sender, msg.content);
    }

    // Cetak ulang prompt
    if (is_admin) {
      // Untuk admin, tidak perlu prompt karena server sudah kirim
    } else {
      printf("> ");
      fflush(stdout);
    }
  }

  return NULL;
}

// handler pengirim pesan
void* sender_thread(void* arg) {
  (void)arg;
  char buf[BUFFER_SIZE];
  Message msg;

  while (connected) {
    // print caret penanda input
    if (!is_admin) printf("> ");
    fflush(stdout);

    if (!fgets(buf, BUFFER_SIZE, stdin)) break;

    // hapus newline
    buf[strcspn(buf, "\n")] = '\0';

    if (strlen(buf) == 0) continue;

    // setting objek msg chat dengan sender,tipe chat biasa dan buffernya
    memset(&msg, 0, sizeof(msg));
    msg.type = MSG_CHAT;
    strncpy(msg.sender, my_name, 64);
    strncpy(msg.content, buf, BUFFER_SIZE);

    // settingan khusus admin
    if (is_admin) {
      msg.type = MSG_RPC;
    }

    // send ke socket
    send(sock_fd, &msg, sizeof(msg), 0);

    // jika pesan adalah /exit maka koneksi otomatis putus
    if (strcmp(buf, "/exit") == 0) {
      connected = 0;
      break;
    }
  }

  return NULL;
}

// fungsi registrasi navi
void register_identity() {
  Message msg, resp;

  while (1) {
    // input nama user
    printf("Enter your name: ");
    fflush(stdout);

    if (!fgets(my_name, 64, stdin)) exit(0);
    my_name[strcspn(my_name, "\n")] = '\0';

    memset(&msg, 0, sizeof(msg));
    msg.type = MSG_NAME;
    strncpy(msg.sender, my_name, 64);

    // jika namanya theknight maka mintain password
    if (strcmp(my_name, ADMIN_NAME) == 0) {
      char pass[64];
      printf("Enter Password: ");
      fflush(stdout);
      if (!fgets(pass, 64, stdin)) exit(0);
      pass[strcspn(pass, "\n")] = '\0';
      strncpy(msg.content, pass, BUFFER_SIZE);
      is_admin = 1;
    } else {
      is_admin = 0;
    }

    // kirim nama , password dll ke server
    send(sock_fd, &msg, sizeof(msg), 0);

    // tunggu balasan server
    int bytes = recv(sock_fd, &resp, sizeof(Message), 0);
    if (bytes <= 0) {
      printf("[System] Server disconnected.\n");
      exit(0);
    }

    printf("%s\n", resp.content);

    // Jika balasan mengandung "already synchronized" → nama sudah ada, cobalagi
    if (strstr(resp.content, "already synchronized")) {
      is_admin = 0;
      continue;
    }

    // Jika admin gagal auth
    if (is_admin && !strstr(resp.content, "Successful")) {
      printf("[System] Authentication failed.\n");
      is_admin = 0;
      continue;
    }

    break;
  }
}

// main function
int main() {
  struct sockaddr_in serv_addr;

  // handle ctrl + c atau signal terminate 9 8
  signal(SIGINT, handle_sigint);

  // inisiasi socket
  sock_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (sock_fd < 0) {
    perror("socket");
    exit(1);
  }

  // koneksi ke socket
  memset(&serv_addr, 0, sizeof(serv_addr));
  serv_addr.sin_family = AF_INET;
  serv_addr.sin_port = htons(PORT);
  inet_pton(AF_INET, "127.0.0.1", &serv_addr.sin_addr);

  if (connect(sock_fd, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
    perror("connect");
    exit(1);
  }

  // registrasi nama
  register_identity();

  // buat 2 thread untuk sender dan reciever
  pthread_t tid_recv, tid_send;
  pthread_create(&tid_recv, NULL, receiver_thread, NULL);
  pthread_create(&tid_send, NULL, sender_thread, NULL);

  // tunggu thread selesai
  pthread_join(tid_send, NULL);
  pthread_cancel(tid_recv);
  pthread_join(tid_recv, NULL);

  printf("[System] Disconnecting from The Wired...\n");
  close(sock_fd);
  return 0;
}