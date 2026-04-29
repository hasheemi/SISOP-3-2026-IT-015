// include semua library
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
// include konstat di protokol
#include "protokol.h"

// buat struct untuk client
typedef struct {
  int fd;          // file descriptor socket
  char name[64];   // nama user
  int is_admin;    // 1 jika The Knights
  int registered;  // 1 jika sudah kirim nama
} Client;

static Client clients[MAX_CLIENTS];
static int client_count = 0;
static int server_fd = -1;
static time_t server_start_time;
static volatile int running = 1;

// utility funcion
// cari cliend berdasarkan fd kemudian return index
int find_client(int fd) {
  for (int i = 0; i < client_count; i++) {
    if (clients[i].fd == fd) return i;
  }
  return -1;
}

// cek apakah nama ada di clienr , nama exits return boolean 0 1
int is_name_exists(const char* name) {
  for (int i = 0; i < client_count; i++) {
    if (clients[i].registered && strcmp(clients[i].name, name) == 0) return 1;
  }
  return 0;
}

// hapus client dari array client
void remove_client(int idx) {
  clients[idx] = clients[client_count - 1];
  client_count--;
}

// fungsi broadcast
//  kirim pesan ke semua client yang sudah registered, kecuali exclude_fd
//  konsep socket all subsriber
void broadcast(Message* msg, int exclude_fd) {
  for (int i = 0; i < client_count; i++) {
    if (clients[i].fd != exclude_fd && clients[i].registered &&
        !clients[i].is_admin) {  // jika bukan exclude dan bukan admin
      // send message ke socket
      send(clients[i].fd, msg, sizeof(Message), 0);
    }
  }
}

// RPC handler

void make_admin_console(int admin_fd) {
  // define object message
  Message resp;
  memset(&resp, 0, sizeof(resp));
  resp.type = MSG_SYSTEM;
  strcpy(resp.sender, "System");

  // print list menu
  snprintf(resp.content, BUFFER_SIZE,
           "\n=== THE KNIGHTS CONSOLE ===\n"
           "1. Check Active Entites (Users)\n"
           "2. Check Server Uptime\n"
           "3. Execute Emergency Shutdown\n"
           "4. Disconnect\n"
           "Command >> ");
  // kirim ke socket
  send(admin_fd, &resp, sizeof(resp), 0);
}

// handle semua command admin
void handle_rpc(int admin_fd, const char* cmd) {
  Message resp;
  memset(&resp, 0, sizeof(resp));
  resp.type = MSG_RPC;
  strcpy(resp.sender, "Admin");

  char log_buf[BUFFER_SIZE];

  if (strcmp(cmd, "1") == 0) {
    // menu 1 : hitung user aktif (admin tidak dihitung)
    int count = 0;
    char user_list[BUFFER_SIZE] = "Active users: ";
    // loop semua client di array
    for (int i = 0; i < client_count; i++) {
      if (!clients[i].is_admin && clients[i].registered) {
        if (count > 0) strcat(user_list, ", ");
        strcat(user_list, clients[i].name);
        count++;
      }
    }
    char tmp[32];
    snprintf(tmp, sizeof(tmp), " (%d total)", count);
    strcat(user_list, tmp);
    snprintf(resp.content, BUFFER_SIZE, "%s", user_list);
    write_log("Admin", "RPC_GET_USERS");
  } else if (strcmp(cmd, "2") == 0) {
    // menu 2 : hitung waktu uptime
    time_t now = time(NULL);
    long elapsed = (long)(now - server_start_time);
    // logika waktu mulai - waktu sekarang
    // format
    snprintf(resp.content, BUFFER_SIZE,
             "Server uptime: %ld seconds (%ldm %lds)", elapsed, elapsed / 60,
             elapsed % 60);

    write_log("Admin", "RPC_GET_UPTIME");
  } else if (strcmp(cmd, "3") == 0) {
    // menu 3 : emergency shutdown
    snprintf(resp.content, BUFFER_SIZE, "[EMERGENCY SHUTDOWN INITIATED]");
    send(admin_fd, &resp, sizeof(resp), 0);
    write_log("Admin", "RPC_SHUTDOWN");
    write_log("System", "EMERGENCY SHUTDOWN INITIATED");

    // beritahu semua client bahwa server akan mati menggunakan broadcast
    Message shutdown_msg;
    memset(&shutdown_msg, 0, sizeof(shutdown_msg));
    shutdown_msg.type = MSG_SYSTEM;
    strcpy(shutdown_msg.sender, "System");
    strcpy(shutdown_msg.content, "[System] Server is shutting down...");
    broadcast(&shutdown_msg, -1);

    // ubah state running
    running = 0;
    return;
  } else if (strcmp(cmd, "4") == 0) {
    // menu 4 : admin leave
    snprintf(resp.content, BUFFER_SIZE,
             "[System] Disconnecting from The Wired...");
    send(admin_fd, &resp, sizeof(resp), 0);

    int idx = find_client(admin_fd);
    if (idx >= 0) remove_client(idx);
    close(admin_fd);
    return;
  } else {
    // handle menu selain
    snprintf(resp.content, BUFFER_SIZE, "Unknown command.");
  }

  send(admin_fd, &resp, sizeof(resp), 0);

  // tampilkan menu terus menurus
  make_admin_console(admin_fd);
}

// handle client disconnect
void disconnect_client(int fd) {
  int idx = find_client(fd);
  if (idx < 0) return;

  char name[64];
  strncpy(name, clients[idx].name, 64);
  int iss_admin = clients[idx].is_admin;

  remove_client(idx);
  close(fd);

  char log_buf[BUFFER_SIZE];
  snprintf(log_buf, BUFFER_SIZE, "User '%s' disconnected", name);
  write_log("System", log_buf);

  if (!iss_admin) {
    // broadcast ke semua bahwa user ini offline
    Message msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = MSG_SYSTEM;
    strcpy(msg.sender, "System");
    // kirim pesan semacam notifikasi ke semua user bahwa user ini disconnect
    snprintf(msg.content, BUFFER_SIZE, "[System] User '%s' disconnected", name);
    broadcast(&msg, -1);
  }
}

// main function
int main() {
  struct sockaddr_in addr;
  int opt = 1;
  fd_set read_fds;
  int max_fd;

  // waktu start server
  server_start_time = time(NULL);

  //  buat socket TCP
  server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
    perror("socket");
    exit(1);
  }

  setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  // bind ke port
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = INADDR_ANY;
  addr.sin_port = htons(PORT);

  if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
    perror("bind");
    exit(1);
  }

  // listen ke server fd
  if (listen(server_fd, 10) < 0) {
    perror("listen");
    exit(1);
  }

  write_log("System", "SERVER ONLINE");
  printf("[System] The Wired is online. Listening on port %d...\n", PORT);

  // loop utama
  // menggunakan select()

  while (running) {
    // Siapkan fd_set: masukkan server_fd + semua client fd
    FD_ZERO(&read_fds);
    FD_SET(server_fd, &read_fds);
    max_fd = server_fd;

    for (int i = 0; i < client_count; i++) {
      FD_SET(clients[i].fd, &read_fds);
      if (clients[i].fd > max_fd) max_fd = clients[i].fd;
    }

    // Tunggu sampai ada aktivitas (koneksi baru atau pesan masuk)
    int activity = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
    if (activity < 0 || !running) break;

    // ── Koneksi baru masuk ──
    if (FD_ISSET(server_fd, &read_fds)) {
      struct sockaddr_in client_addr;
      socklen_t addrlen = sizeof(client_addr);
      int new_fd = accept(server_fd, (struct sockaddr*)&client_addr, &addrlen);
      if (new_fd >= 0 && client_count < MAX_CLIENTS) {
        clients[client_count].fd = new_fd;
        clients[client_count].registered = 0;
        clients[client_count].is_admin = 0;
        memset(clients[client_count].name, 0, 64);
        client_count++;
      }
    }

    // ── Pesan dari client yang sudah ada ──
    for (int i = 0; i < client_count; i++) {
      int fd = clients[i].fd;
      if (!FD_ISSET(fd, &read_fds)) continue;

      Message msg;
      int bytes = recv(fd, &msg, sizeof(Message), 0);

      // Client disconnect (bytes <= 0)
      if (bytes <= 0) {
        disconnect_client(fd);
        i--;  // karena array bergeser
        continue;
      }

      // registrasu nama
      if (!clients[i].registered) {
        if (msg.type == MSG_NAME) {
          Message resp;
          memset(&resp, 0, sizeof(resp));
          resp.type = MSG_SYSTEM;
          strcpy(resp.sender, "System");

          // is admin or nnot
          if (strcmp(msg.sender, ADMIN_NAME) == 0 &&
              strcmp(msg.content, ADMIN_PASS) == 0) {
            // set admin, login admin berhasil
            strncpy(clients[i].name, ADMIN_NAME, 64);
            clients[i].registered = 1;
            clients[i].is_admin = 1;

            char log_buf[BUFFER_SIZE];
            snprintf(log_buf, BUFFER_SIZE, "User '%s' connected", ADMIN_NAME);
            write_log("System", log_buf);

            // pesan sukses
            snprintf(resp.content, BUFFER_SIZE,
                     "[System] Authentication Successful. Granted Admin "
                     "privileges.");
            send(fd, &resp, sizeof(resp), 0);

            make_admin_console(fd);
          } else {
            // handle nama user biasa
            if (is_name_exists(msg.sender)) {
              snprintf(resp.content, BUFFER_SIZE,
                       "[System] The identity '%s' is already synchronized in "
                       "The Wired.",
                       msg.sender);
              send(fd, &resp, sizeof(resp), 0);
              // Minta nama lagi (tidak disconnect, biarkan client retry)
            } else {
              strncpy(clients[i].name, msg.sender, 64);
              clients[i].registered = 1;

              char log_buf[BUFFER_SIZE];
              snprintf(log_buf, BUFFER_SIZE, "User '%s' connected", msg.sender);
              write_log("System", log_buf);

              snprintf(resp.content, BUFFER_SIZE,
                       "--- Welcome to The Wired, %s ---", msg.sender);
              send(fd, &resp, sizeof(resp), 0);

              // broadcast ke semua bahwa ada user  join
              Message join_msg;
              memset(&join_msg, 0, sizeof(join_msg));
              join_msg.type = MSG_SYSTEM;
              strcpy(join_msg.sender, "System");
              snprintf(join_msg.content, BUFFER_SIZE,
                       "[System] User '%s' joined The Wired.", msg.sender);
              broadcast(&join_msg, fd);
            }
          }
        }
        continue;
      }

      // admin rpc command
      if (clients[i].is_admin) {
        // Hapus newline dari command
        char cmd[BUFFER_SIZE];
        strncpy(cmd, msg.content, BUFFER_SIZE);
        cmd[strcspn(cmd, "\n")] = '\0';
        handle_rpc(fd, cmd);
        i = -1;  // reset loop karena mungkin ada disconnect
        // Restart loop (i++ akan jadi 0)
        // Atau kita pakai break dan ulangi select
        break;
      }

      // handle admin chat biasa
      if (msg.type == MSG_CHAT) {
        // cek /exit
        if (strcmp(msg.content, "/exit") == 0) {
          Message bye;
          memset(&bye, 0, sizeof(bye));
          bye.type = MSG_SYSTEM;
          strcpy(bye.sender, "System");
          strcpy(bye.content, "[System] Disconnecting from The Wired...");
          send(fd, &bye, sizeof(bye), 0);

          disconnect_client(fd);
          i--;
          continue;
        }

        // Log pesan chat
        char log_buf[BUFFER_SIZE];
        snprintf(log_buf, BUFFER_SIZE, "[%s]: %s", clients[i].name,
                 msg.content);
        write_log("User", log_buf);

        // broadcast ke semua kecuali pengirim
        broadcast(&msg, fd);
      }
    }
  }

  // tutup semua koneksi
  for (int i = 0; i < client_count; i++) close(clients[i].fd);
  close(server_fd);
  printf("[System] The Wired is offline.\n");
  return 0;
}