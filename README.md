# Praktikum Sistem Operasi Modul 3

### Soal 1

#### Penjelasan

Pada soal pertama kita diminta membuat aplikasi **chat real-time** berbasis socket TCP, mirip kayak IRC jadul tapi versi C. Ada dua program yang harus dibuat: `wired` (server) dan `navi` (client). Server bisa menampung banyak client sekaligus menggunakan `select()`, dan ada fitur khusus untuk admin bernama **"The Knights"** yang bisa eksekusi command via RPC. mirip seperti Whatsapp sih tapi bersi terminal.

---

**Struktur pesan (protokol.h)**

```c
// Tipe pesan
#define MSG_CHAT 1    // pesan chat biasa
#define MSG_SYSTEM 2  // pesan sistem (connect/disconnect)
#define MSG_RPC 3     // perintah admin
#define MSG_AUTH 4    // autentikasi admin
#define MSG_NAME 5    // registrasi nama user

// Struct pesan yang dikirim lewat socket
typedef struct {
  int type;
  char sender[64];
  char content[BUFFER_SIZE];
} Message;
```

Semua komunikasi antara client dan server menggunakan struct `Message` yang sama, dibedakan berdasarkan field `type`. Ini biar server bisa tahu harus ngapain waktu dapat pesan apakah itu chat biasa, registrasi nama, atau command admin.

---

**Fungsi logging (protokol.h)**

```c
static inline void write_log(const char* level, const char* content) {
  FILE* f = fopen(LOG_FILE, "a");
  if (!f) return;

  time_t now = time(NULL);
  struct tm* t = localtime(&now);

  fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d] [%s] [%s]\n",
          t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
          t->tm_hour, t->tm_min, t->tm_sec,
          level, content);

  fclose(f);
}
```

Fungsi logging dibuat sebagai `static inline` di header supaya bisa dipakai langsung di `wired.c` tanpa perlu deklarasi ulang. Format log-nya sudah mengandung timestamp lengkap, level (System/User/Admin), dan isi pesannya. Contoh output `history.log`:

```
[2026-05-02 16:23:00] [System] [User 'The Knights' connected]
[2026-05-02 16:23:02] [Admin] [RPC_GET_USERS]
[2026-05-02 16:23:22] [Admin] [RPC_GET_UPTIME]
```

---

**Server loop utama dengan select() (wired.c)**

```c
while (running) {
    FD_ZERO(&read_fds);
    FD_SET(server_fd, &read_fds);
    max_fd = server_fd;

    for (int i = 0; i < client_count; i++) {
        FD_SET(clients[i].fd, &read_fds);
        if (clients[i].fd > max_fd) max_fd = clients[i].fd;
    }

    int activity = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
    if (activity < 0 || !running) break;

    // koneksi baru masuk
    if (FD_ISSET(server_fd, &read_fds)) {
        int new_fd = accept(server_fd, (struct sockaddr*)&client_addr, &addrlen);
        if (new_fd >= 0 && client_count < MAX_CLIENTS) {
            clients[client_count].fd = new_fd;
            clients[client_count].registered = 0;
            client_count++;
        }
    }

    // pesan dari client yang sudah ada
    for (int i = 0; i < client_count; i++) {
        int fd = clients[i].fd;
        if (!FD_ISSET(fd, &read_fds)) continue;

        Message msg;
        int bytes = recv(fd, &msg, sizeof(Message), 0);
        if (bytes <= 0) {
            disconnect_client(fd);
            i--;
            continue;
        }
        // ... handle pesan
    }
}
```

Ini inti dari server menggunakan `select()` bukan multithreading, jadi satu proses bisa nge-monitor banyak file descriptor sekaligus. `FD_SET` mendaftarkan semua fd yang mau dipantau, lalu `select()` akan block sampai ada aktivitas di salah satunya. Kalau `server_fd` yang aktif berarti ada koneksi baru, kalau fd client yang aktif berarti ada pesan masuk.

---

**Server fungsi broadcast (wired.c)**

```c
void broadcast(Message* msg, int exclude_fd) {
  for (int i = 0; i < client_count; i++) {
    if (clients[i].fd != exclude_fd && clients[i].registered &&
        !clients[i].is_admin) {
      send(clients[i].fd, msg, sizeof(Message), 0);
    }
  }
}
```

Broadcast ngirim pesan ke semua client yang sudah terdaftar, kecuali pengirim aslinya (exclude_fd) dan admin. Admin sengaja diexclude dari broadcast karena punya console sendiri.

---

**Server registrasi nama dan autentikasi admin (wired.c)**

```c
if (strcmp(msg.sender, ADMIN_NAME) == 0 &&
    strcmp(msg.content, ADMIN_PASS) == 0) {
    // login admin berhasil
    strncpy(clients[i].name, ADMIN_NAME, 64);
    clients[i].registered = 1;
    clients[i].is_admin = 1;
    snprintf(resp.content, BUFFER_SIZE,
             "[System] Authentication Successful. Granted Admin privileges.");
    send(fd, &resp, sizeof(resp), 0);
    make_admin_console(fd);
} else {
    if (is_name_exists(msg.sender)) {
        snprintf(resp.content, BUFFER_SIZE,
                 "[System] The identity '%s' is already synchronized in The Wired.",
                 msg.sender);
        send(fd, &resp, sizeof(resp), 0);
        // tidak disconnect, biarkan client retry
    } else {
        strncpy(clients[i].name, msg.sender, 64);
        clients[i].registered = 1;
        // welcome + broadcast join
    }
}
```

Waktu client baru konek, server langsung cek nama yang dikirim. Kalau namanya `"The Knights"` dan passwordnya cocok, langsung dikasih privilege admin. Kalau nama biasa tapi sudah ada yang pakai, client disuruh pilih nama lain tanpa disconnect.

---

**Server RPC handler untuk admin (wired.c)**

```c
void handle_rpc(int admin_fd, const char* cmd) {
  Message resp;
  memset(&resp, 0, sizeof(resp));
  resp.type = MSG_RPC;

  if (strcmp(cmd, "1") == 0) {
    // hitung user aktif
    int count = 0;
    char user_list[BUFFER_SIZE] = "Active users: ";
    for (int i = 0; i < client_count; i++) {
      if (!clients[i].is_admin && clients[i].registered) {
        if (count > 0) strcat(user_list, ", ");
        strcat(user_list, clients[i].name);
        count++;
      }
    }
    write_log("Admin", "RPC_GET_USERS");
  } else if (strcmp(cmd, "2") == 0) {
    // hitung uptime
    time_t now = time(NULL);
    long elapsed = (long)(now - server_start_time);
    snprintf(resp.content, BUFFER_SIZE,
             "Server uptime: %ld seconds (%ldm %lds)", elapsed, elapsed / 60, elapsed % 60);
    write_log("Admin", "RPC_GET_UPTIME");
  } else if (strcmp(cmd, "3") == 0) {
    // emergency shutdown
    Message shutdown_msg;
    strcpy(shutdown_msg.content, "[System] Server is shutting down...");
    broadcast(&shutdown_msg, -1);
    running = 0;
    write_log("Admin", "RPC_SHUTDOWN");
    return;
  } else if (strcmp(cmd, "4") == 0) {
    // admin disconnect
    int idx = find_client(admin_fd);
    if (idx >= 0) remove_client(idx);
    close(admin_fd);
    return;
  }

  send(admin_fd, &resp, sizeof(resp), 0);
  make_admin_console(admin_fd); // tampilkan menu lagi
}
```

RPC (Remote Procedure Call) di sini maksudnya admin bisa eksekusi "command" dari jarak jauh ke server. Ada 4 command: lihat user aktif, cek uptime, emergency shutdown (matiin server + kick semua user), dan disconnect.

---

**Client registrasi identitas (navi.c)**

```c
void register_identity() {
  Message msg, resp;

  while (1) {
    printf("Enter your name: ");
    if (!fgets(my_name, 64, stdin)) exit(0);
    my_name[strcspn(my_name, "\n")] = '\0';

    memset(&msg, 0, sizeof(msg));
    msg.type = MSG_NAME;
    strncpy(msg.sender, my_name, 64);

    if (strcmp(my_name, ADMIN_NAME) == 0) {
      char pass[64];
      printf("Enter Password: ");
      fgets(pass, 64, stdin);
      pass[strcspn(pass, "\n")] = '\0';
      strncpy(msg.content, pass, BUFFER_SIZE);
      is_admin = 1;
    }

    send(sock_fd, &msg, sizeof(msg), 0);

    int bytes = recv(sock_fd, &resp, sizeof(Message), 0);
    if (bytes <= 0) { printf("[System] Server disconnected.\n"); exit(0); }

    printf("%s\n", resp.content);

    // jika nama sudah ada, coba lagi
    if (strstr(resp.content, "already synchronized")) {
      is_admin = 0;
      continue;
    }

    // jika admin gagal auth, coba lagi
    if (is_admin && !strstr(resp.content, "Successful")) {
      is_admin = 0;
      continue;
    }

    break;
  }
}
```

Client loop terus minta nama sampai berhasil diterima server. Kalau nama sudah dipakai orang lain, retry. Kalau coba masuk sebagai admin tapi password salah, juga retry.

---

**Client dua thread sender & receiver (navi.c)**

```c
void* receiver_thread(void* arg) {
  Message msg;
  while (connected) {
    int bytes = recv(sock_fd, &msg, sizeof(Message), 0);
    if (bytes <= 0) { connected = 0; break; }

    if (msg.type == MSG_SYSTEM || msg.type == MSG_RPC) {
      printf("\n%s\n", msg.content);
    } else if (msg.type == MSG_CHAT) {
      printf("\n[%s]: %s\n", msg.sender, msg.content);
    }

    if (!is_admin) { printf("> "); fflush(stdout); }
  }
  return NULL;
}

void* sender_thread(void* arg) {
  char buf[BUFFER_SIZE];
  Message msg;

  while (connected) {
    if (!is_admin) printf("> ");
    fflush(stdout);
    if (!fgets(buf, BUFFER_SIZE, stdin)) break;
    buf[strcspn(buf, "\n")] = '\0';
    if (strlen(buf) == 0) continue;

    memset(&msg, 0, sizeof(msg));
    msg.type = is_admin ? MSG_RPC : MSG_CHAT;
    strncpy(msg.sender, my_name, 64);
    strncpy(msg.content, buf, BUFFER_SIZE);
    send(sock_fd, &msg, sizeof(msg), 0);

    if (strcmp(buf, "/exit") == 0) { connected = 0; break; }
  }
  return NULL;
}
```

Client pakai dua thread terpisah satu khusus terima pesan, satu khusus kirim. Ini supaya user bisa ngetik sekaligus terima pesan masuk dari orang lain tanpa blocking. Keduanya jalan paralel, dan kalau salah satu selesai (misalnya `/exit`), yang lain di-cancel.

---

**Cara menjalankan**

```bash
# Compile
gcc -o wired wired.c -lpthread
gcc -o navi navi.c -lpthread

# Jalankan server dulu
./wired

# Di terminal lain, jalankan client
./navi

# Login sebagai admin
# Enter your name: The Knights
# Enter Password: protocol7
```

---

#### Output

**Screenshot Wired Dinyalakan**
![](./assets/Screenshot_2026-05-03_19-20-39.png)

**Screenshot Contoh Chat**
![](./assets/Screenshot_2026-05-03_19-23-02.png)

![](./assets/Screenshot_2026-05-03_19-23-28.png)

![](./assets/Screenshot_2026-05-03_19-23-52.png)

![](./assets/Screenshot_2026-05-03_19-24-14.png)

**Screenshot Log**
![](./assets/Screenshot_2026-05-03_19-24-56.png)

#### Kendala

- Awalnya server pakai `pthread` untuk tiap client, tapi akhirnya diganti `select()` supaya lebih efisien dan tidak perlu spawning thread terus-terusan

---

### Soal 2

#### Penjelasan

Soal kedua adalah game **Battle of Eterion** game RPG battle berbasis terminal yang menggunakan 3 mekanisme IPC sekaligus: **Shared Memory**, **Message Queue**, dan **Semaphore**. Ada dua program: `orion` (server/game engine) dan `eternal` (client/player).

Server (`orion`) mengelola semua state game di shared memory, menerima perintah dari client lewat message queue, dan menggunakan semaphore untuk mencegah race condition. Client (`eternal`) adalah antarmuka player register, login, battle, beli senjata, dan lihat history.

---

**Struktur data utama (arena.h)**

```c
#define SHM_KEY 0x00001534
#define MSG_KEY 0x00007628
#define SEM_KEY 0x00006032

typedef struct {
  char username[MAX_USERNAME];
  char password[MAX_PASSWORD];
  int gold;
  int lvl;
  int xp;
  int weapon_idx;   // -1 = no weapon, 0-4 = weapon index
  int logged_in;
  int in_battle;
  int waiting;      // 1 = sedang cari lawan
  int battle_slot;
  BattleRecord history[MAX_HISTORY];
  int history_count;
} User;

typedef struct {
  User users[MAX_USERS];
  int user_count;
  int battle_pairs[10][2];    // pasangan player per slot battle
  int battle_hp[10][2];       // HP masing-masing
  int battle_active[10];      // 1 = sedang battle
  char battle_log_str[10][5][128];
  int battle_log_count[10];
  int match_queue[MAX_USERS]; // antrian matchmaking
} SharedMem;
```

`SharedMem` adalah struct besar yang disimpan di shared memory semua data game ada di sini. Dengan shared memory, server dan semua client bisa baca-tulis data yang sama tanpa perlu serialisasi. `battle_pairs` menyimpan pasangan player per slot, maksimal 10 pertarungan simultan.

---

**Semaphore helper (arena.h)**

```c
static inline void sem_lock(int semid) {
  struct sembuf sb = {0, -1, 0};
  semop(semid, &sb, 1);
}

static inline void sem_unlock(int semid) {
  struct sembuf sb = {0, 1, 0};
  semop(semid, &sb, 1);
}
```

Semaphore dipakai sebagai mutex cukup 1 semaphore dengan nilai awal 1. `sem_lock` decrement (lock), `sem_unlock` increment (release). Setiap kali mau akses atau modifikasi data di shared memory, harus di-wrap dengan `sem_lock` dan `sem_unlock` supaya tidak ada dua proses yang nulis barengan.

---

**Server inisialisasi IPC (orion.c)**

```c
int main() {
  // buat shared memory
  shmid = shmget(SHM_KEY, sizeof(SharedMem), IPC_CREAT | 0666);
  shm = (SharedMem*)shmat(shmid, NULL, 0);
  memset(shm, 0, sizeof(SharedMem));

  // buat message queue
  msgid = msgget(MSG_KEY, IPC_CREAT | 0666);

  // buat semaphore dan set nilai awal 1
  semid = semget(SEM_KEY, 1, IPC_CREAT | 0666);
  semctl(semid, 0, SETVAL, 1);

  load_data(); // load data dari file bin jika ada

  // start matchmaking thread
  pthread_t mm_thread;
  pthread_create(&mm_thread, NULL, matchmaking_thread, NULL);
  pthread_detach(mm_thread);

  // loop utama terima message
  while (running) {
    Message msg;
    for (long t = 1; t <= 9; t++) {
      if (msgrcv(msgid, &msg, sizeof(Message) - sizeof(long), t, IPC_NOWAIT) > 0) {
        handle_message(&msg);
        break;
      }
    }
    if (!got) usleep(10000);
  }
}
```

Server membuat semua IPC resource saat startup. Setelah itu loop terus polling message queue untuk semua tipe pesan (tipe 1-9). Ada juga matchmaking thread yang jalan background untuk matchup player yang lagi nunggu lawan.

---

**Server handle register dan login (orion.c)**

```c
if (msg->mtype == MSG_REGISTER) {
    sem_lock(semid);
    if (find_user(msg->username) >= 0) {
        strncpy(resp.response, "Username already exists!", 255);
    } else if (shm->user_count >= MAX_USERS) {
        strncpy(resp.response, "Server full!", 255);
    } else {
        User* u = &shm->users[shm->user_count];
        memset(u, 0, sizeof(User));
        strncpy(u->username, msg->username, MAX_USERNAME - 1);
        strncpy(u->password, msg->password, MAX_PASSWORD - 1);
        u->gold = 150;  // modal awal
        u->lvl = 1;
        u->weapon_idx = -1;
        shm->user_count++;
        resp.status = 1;
        strncpy(resp.response, "Account created!", 255);
        save_data();
    }
    sem_unlock(semid);
}
```

Semua operasi yang menyentuh shared memory selalu di-lock dulu. Register langsung nulis data user baru ke `shm->users`, dan setelah sukses langsung `save_data()` ke file binary supaya data tidak hilang kalau server di-restart.

---

**Server battle thread (orion.c)**

```c
void* battle_thread(void* arg) {
  BattleArgs* ba = (BattleArgs*)arg;
  int slot = ba->slot;
  int ua = ba->ua;
  int ub = ba->ub;  // -1 = bot
  free(ba);

  sem_lock(semid);
  int hp_a = calc_health(&shm->users[ua]);
  int hp_b = (ub == -1) ? BASE_HEALTH + 20 : calc_health(&shm->users[ub]);

  shm->battle_hp[slot][0] = hp_a;
  shm->battle_hp[slot][1] = hp_b;
  shm->battle_active[slot] = 1;
  sem_unlock(semid);

  // notify kedua player bahwa battle dimulai
  Message resp;
  resp.mtype = (long)pid_a;
  resp.action = MSG_MATCH_FOUND;
  resp.user_idx = slot;
  msgsnd(msgid, &resp, sizeof(Message) - sizeof(long), 0);

  // battle loop
  while (shm->battle_hp[slot][0] > 0 && shm->battle_hp[slot][1] > 0) {
    // cek aksi dari player A
    if (msgrcv(msgid, &act, ..., type_a, IPC_NOWAIT) > 0) {
      if (now - last_atk_a >= COOLDOWN_SEC) {
        sem_lock(semid);
        int dmg = calc_damage(&shm->users[ua]);
        shm->battle_hp[slot][1] -= dmg;
        add_log(slot, logmsg);
        last_atk_a = now;
        sem_unlock(semid);
      }
    }
    usleep(100000);  // loop 10fps
  }

  // battle selesai, kasih reward dan notify
  sem_lock(semid);
  apply_result(winner, loser, ...);
  shm->battle_active[slot] = 0;
  save_data();
  sem_unlock(semid);
}
```

Setiap battle dijalankan di thread terpisah. Loop battle berjalan 10fps (100ms), di setiap iterasi dicek apakah ada aksi dari player. Ada cooldown 1 detik per serangan supaya tidak bisa spam attack. Kalau salah satu HP habis, battle selesai dan reward langsung diterapkan.

---

**Kalkulasi damage, HP, dan ultimate (arena.h)**

```c
static inline int calc_damage(User* u) {
  int bonus = (u->weapon_idx >= 0) ? WEAPON_BONUS[u->weapon_idx] : 0;
  return BASE_DAMAGE + (u->xp / 50) + bonus;
}

static inline int calc_health(User* u) { return BASE_HEALTH + (u->xp / 10); }

static inline int calc_ultimate(User* u) { return calc_damage(u) * 3; }
```

Scaling damage dan HP sederhana tapi cukup bikin progression terasa makin banyak XP, makin kuat. Ultimate damage-nya 3x damage biasa, worth banget kalau punya senjata bagus.

---

**Senjata yang tersedia (arena.h)**

```c
#define WEAPON_COUNT 5
static const char* WEAPON_NAMES[] = {"Wood Sword", "Iron Sword", "Steel Axe",
                                     "Demon Blade", "God Slayer"};
static const int WEAPON_PRICES[] = {100, 300, 600, 1500, 5000};
static const int WEAPON_BONUS[]  = {  5,  15,  30,   60,  150};
```

Ada 5 senjata dari Wood Sword yang murah sampai God Slayer yang mahal. Damage bonus dihitung additive dengan base damage. Sistem weapon ini disimpan per-user di shared memory.

---

**Client matchmaking dan battle loop (eternal.c)**

```c
void hndl_battle() {
  // kirim request battle
  msg.mtype = MSG_BATTLE_REQ;
  msg.extra = 0;  // start search
  Message resp = send_and_recv(&msg);

  // tunggu match ditemukan, timeout 35 detik
  for (int t = MATCHMAKING_TIMEOUT; t > 0; t--) {
    Message check;
    if (msgrcv(msgid, &check, ..., (long)my_pid, IPC_NOWAIT) > 0) {
      if (check.action == MSG_MATCH_FOUND) {
        slot = check.user_idx;
        found = 1;
        break;
      }
    }
    printf("\rSearching... [%2d s]", t);
    sleep(1);
  }

  // kalau timeout, minta lawan bot
  if (!found) {
    msg.extra = 1;  // minta bot
    send_and_recv(&msg);
  }

  // set terminal ke raw mode untuk input keyboard
  set_raw_mode();

  while (shm->battle_active[slot]) {
    show_battle_screen(slot, opp_name, max_hp_a, max_hp_b);

    char c = 0;
    read(STDIN_FILENO, &c, 1);  // non-blocking

    if (c == 'a' || c == 'A') {
      // kirim aksi attack
      act.mtype = MSG_BATTLE_ACT;
      act.action = ACT_ATTACK;
      act.extra = slot;
      msgsnd(msgid, &act, sizeof(Message) - sizeof(long), 0);
    } else if (c == 'u' || c == 'U') {
      // kirim aksi ultimate
      act.action = ACT_ULTIMATE;
      msgsnd(msgid, &act, ...);
    }

    usleep(200000);  // refresh 5fps
  }

  restore_terminal();
}
```

Client cari lawan dulu selama maksimal 35 detik. Kalau nggak ketemu, otomatis lawan bot. Selama battle, terminal di-set ke raw mode supaya bisa baca input single keystroke (`a` untuk attack, `u` untuk ultimate) tanpa harus tekan Enter. Display di-refresh 5fps.

---

**Persistensi data (orion.c)**

```c
#define DATA_FILE "eterion_data.bin"

void save_data() {
  FILE* f = fopen(DATA_FILE, "wb");
  if (!f) return;
  fwrite(&shm->user_count, sizeof(int), 1, f);
  fwrite(shm->users, sizeof(User), shm->user_count, f);
  fclose(f);
}

void load_data() {
  FILE* f = fopen(DATA_FILE, "rb");
  if (!f) return;
  fread(&shm->user_count, sizeof(int), 1, f);
  fread(shm->users, sizeof(User), shm->user_count, f);
  fclose(f);
  // reset login/battle state on startup
  for (int i = 0; i < shm->user_count; i++) {
    shm->users[i].logged_in = 0;
    shm->users[i].in_battle = 0;
    shm->users[i].waiting = 0;
  }
}
```

Data user disimpan ke file binary `eterion_data.bin` setiap kali ada perubahan penting (register, battle selesai, beli senjata). Waktu server restart, data di-load ulang ke shared memory. Login/battle state di-reset supaya nggak ada ghost session.

---

**Cara menjalankan**

```bash
# Compile
make

# Jalankan server dulu di terminal sendiri
./orion

# Di terminal lain, jalankan client (bisa banyak terminal sekaligus)
./eternal

# Kalau mau hapus IPC resources setelah selesai
make clear_ipc
```

---

#### Output

**Screenshot Server orion Menyala**
![](./assets/Screenshot_2026-05-03_19-28-00.png)

**Screenshot Client eternal saat pertama**
![](./assets/Screenshot_2026-05-03_19-28-57.png)

**Screenshot Battle History**
![](./assets/sns.jpg)

**Screenshot Game battle**
![](./assets/Screenshot_2026-05-03_19-30-13.png)

**Screenshot Armory**
![](./assets/Screenshot_2026-05-03_19-30-46.png)

#### Kendala

- Game logic yang tergabung dengan server menjadikkan dia susah dibaca dan didokumentasikan
- Masalah ketika user memaksa ctrl + c , beberapa ada yang tidak terhandle
