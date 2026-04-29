// include semua konstant dan definisi dari arena
#include "arena.h"

// define variab3el global
int shmid, msgid, semid;
SharedMem* shm;
int running = 1;

// ============ PERSISTENCE ============
#define DATA_FILE "eterion_data.bin"

// helper save data dan load data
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

// fungsi helper
// cari user
int find_user(const char* username) {
  for (int i = 0; i < shm->user_count; i++) {
    if (strcmp(shm->users[i].username, username) == 0) return i;
  }
  return -1;
}

// get time
void get_time_str(char* buf) {
  time_t t = time(NULL);
  struct tm* tm = localtime(&t);
  strftime(buf, 16, "%H:%M", tm);
}

// tambahkan ke histori
void add_history(User* u, const char* opponent, int won, int xp) {
  if (u->history_count >= MAX_HISTORY) {
    // shift left
    memmove(&u->history[0], &u->history[1],
            sizeof(BattleRecord) * (MAX_HISTORY - 1));
    u->history_count = MAX_HISTORY - 1;
  }
  BattleRecord* r = &u->history[u->history_count++];
  get_time_str(r->time_str);
  strncpy(r->opponent, opponent, MAX_USERNAME - 1);
  r->result = won;
  r->xp_gained = xp;
}

// handle result setelah menang / kalah wwk
void apply_result(User* winner, User* loser, int winner_idx, int loser_idx) {
  (void)winner_idx;
  (void)loser_idx;
  // Winner
  winner->xp += 50;
  winner->gold += 120;
  int old_lvl = winner->lvl;
  winner->lvl = 1 + (winner->xp / 100);
  if (winner->lvl != old_lvl) {
    // level up, keep xp accumulative
  }

  // Lkalah
  loser->xp += 15;
  loser->gold += 30;
  old_lvl = loser->lvl;
  loser->lvl = 1 + (loser->xp / 100);
  (void)old_lvl;
}

// battle thread
typedef struct {
  int slot;
  int ua;  // user index A
  int ub;  // user index B (or -1 = bot)
  int pid_a;
  int pid_b;
} BattleArgs;

// battle log
void add_log(int slot, const char* msg) {
  int cnt = shm->battle_log_count[slot];
  if (cnt >= 5) {
    // shift
    for (int i = 0; i < 4; i++) {
      strncpy(shm->battle_log_str[slot][i], shm->battle_log_str[slot][i + 1],
              127);
    }
    cnt = 4;
  }
  strncpy(shm->battle_log_str[slot][cnt], msg, 127);
  shm->battle_log_count[slot] = cnt + 1;
}

// battle thread , untuk jurus jurus
void* battle_thread(void* arg) {
  BattleArgs* ba = (BattleArgs*)arg;
  int slot = ba->slot;
  int ua = ba->ua;
  int ub = ba->ub;  // -1 = bot
  int pid_a = ba->pid_a;
  int pid_b = ba->pid_b;
  free(ba);

  sem_lock(semid);
  User* a = &shm->users[ua];
  int hp_a = calc_health(a);
  int hp_b;
  int dmg_b_base = 0;
  int dmg_b_ult = 0;
  char bot_name[MAX_USERNAME];
  int is_bot = (ub == -1);

  if (!is_bot) {
    User* b = &shm->users[ub];
    hp_b = calc_health(b);
  } else {
    hp_b = BASE_HEALTH + 20;
    dmg_b_base = BASE_DAMAGE + 5;
    dmg_b_ult = dmg_b_base * 3;
    (void)dmg_b_ult;
    strncpy(bot_name, "Wild Beast", MAX_USERNAME - 1);
  }

  shm->battle_hp[slot][0] = hp_a;
  shm->battle_hp[slot][1] = hp_b;
  shm->battle_active[slot] = 1;
  shm->battle_log_count[slot] = 0;

  if (!is_bot) {
    shm->users[ub].in_battle = 1;
    shm->users[ub].battle_slot = slot;
  }
  a->in_battle = 1;
  a->battle_slot = slot;
  sem_unlock(semid);

  // beritahu client / lawan , battle dimulai
  Message resp;
  memset(&resp, 0, sizeof(resp));
  resp.mtype = (long)pid_a;
  resp.status = 1;
  resp.action = MSG_MATCH_FOUND;
  resp.user_idx = slot;
  strncpy(resp.username, is_bot ? bot_name : shm->users[ub].username,
          MAX_USERNAME - 1);
  msgsnd(msgid, &resp, sizeof(Message) - sizeof(long), 0);

  if (!is_bot && pid_b > 0) {
    resp.mtype = (long)pid_b;
    strncpy(resp.username, shm->users[ua].username, MAX_USERNAME - 1);
    msgsnd(msgid, &resp, sizeof(Message) - sizeof(long), 0);
  }

  // Battle loop
  time_t last_atk_a = 0, last_atk_b = 0;
  time_t bot_last_atk = 0;
  int bot_cd = 2;

  while (shm->battle_hp[slot][0] > 0 && shm->battle_hp[slot][1] > 0) {
    // Receive actions from clients
    Message act;
    memset(&act, 0, sizeof(act));

    // Non-blocking check for message from A or B
    // Use msgrcv with IPC_NOWAIT for action messages
    // We use a dedicated type per battle slot+user
    long type_a = 1000 + slot * 2;
    long type_b = 1001 + slot * 2;

    if (msgrcv(msgid, &act, sizeof(Message) - sizeof(long), type_a,
               IPC_NOWAIT) > 0) {
      time_t now = time(NULL);
      if (now - last_atk_a >= COOLDOWN_SEC) {
        sem_lock(semid);
        int dmg = 0;
        char logmsg[128];
        if (act.action == ACT_ATTACK) {
          dmg = calc_damage(&shm->users[ua]);
          shm->battle_hp[slot][1] -= dmg;
          if (shm->battle_hp[slot][1] < 0) shm->battle_hp[slot][1] = 0;
          snprintf(logmsg, sizeof(logmsg), "> %s hit for %d damage!",
                   shm->users[ua].username, dmg);
          add_log(slot, logmsg);
          last_atk_a = now;
        } else if (act.action == ACT_ULTIMATE &&
                   shm->users[ua].weapon_idx >= 0) {
          dmg = calc_ultimate(&shm->users[ua]);
          shm->battle_hp[slot][1] -= dmg;
          if (shm->battle_hp[slot][1] < 0) shm->battle_hp[slot][1] = 0;
          snprintf(logmsg, sizeof(logmsg), "> %s used ULTIMATE for %d damage!",
                   shm->users[ua].username, dmg);
          add_log(slot, logmsg);
          last_atk_a = now;
        }
        sem_unlock(semid);
      }
    }

    if (!is_bot && msgrcv(msgid, &act, sizeof(Message) - sizeof(long), type_b,
                          IPC_NOWAIT) > 0) {
      time_t now = time(NULL);
      if (now - last_atk_b >= COOLDOWN_SEC) {
        sem_lock(semid);
        int dmg = 0;
        char logmsg[128];
        if (act.action == ACT_ATTACK) {
          dmg = calc_damage(&shm->users[ub]);
          shm->battle_hp[slot][0] -= dmg;
          if (shm->battle_hp[slot][0] < 0) shm->battle_hp[slot][0] = 0;
          snprintf(logmsg, sizeof(logmsg), "> %s hit for %d damage!",
                   shm->users[ub].username, dmg);
          add_log(slot, logmsg);
          last_atk_b = now;
        } else if (act.action == ACT_ULTIMATE &&
                   shm->users[ub].weapon_idx >= 0) {
          dmg = calc_ultimate(&shm->users[ub]);
          shm->battle_hp[slot][0] -= dmg;
          if (shm->battle_hp[slot][0] < 0) shm->battle_hp[slot][0] = 0;
          snprintf(logmsg, sizeof(logmsg), "> %s used ULTIMATE for %d damage!",
                   shm->users[ub].username, dmg);
          add_log(slot, logmsg);
          last_atk_b = now;
        }
        sem_unlock(semid);
      }
    }

    // Bot AI
    if (is_bot) {
      time_t now = time(NULL);
      if (now - bot_last_atk >= bot_cd) {
        sem_lock(semid);
        shm->battle_hp[slot][0] -= dmg_b_base;
        if (shm->battle_hp[slot][0] < 0) shm->battle_hp[slot][0] = 0;
        char logmsg[128];
        snprintf(logmsg, sizeof(logmsg), "> %s hit you for %d damage!",
                 bot_name, dmg_b_base);
        add_log(slot, logmsg);
        sem_unlock(semid);
        bot_last_atk = now;
      }
    }

    usleep(100000);  // 100ms loop
  }

  // Battle ended
  sem_lock(semid);
  int a_won = (shm->battle_hp[slot][0] > 0);
  char opp_name[MAX_USERNAME];
  strncpy(opp_name, is_bot ? bot_name : shm->users[ub].username,
          MAX_USERNAME - 1);

  if (a_won) {
    add_history(&shm->users[ua], opp_name, 1, 50);
    if (!is_bot) add_history(&shm->users[ub], shm->users[ua].username, 0, 15);
    if (!is_bot)
      apply_result(&shm->users[ua], &shm->users[ub], ua, ub);
    else {
      shm->users[ua].xp += 50;
      shm->users[ua].gold += 120;
      shm->users[ua].lvl = 1 + (shm->users[ua].xp / 100);
    }
  } else {
    add_history(&shm->users[ua], opp_name, 0, 15);
    if (!is_bot) add_history(&shm->users[ub], shm->users[ua].username, 1, 50);
    if (!is_bot)
      apply_result(&shm->users[ub], &shm->users[ua], ub, ua);
    else {
      shm->users[ua].xp += 15;
      shm->users[ua].gold += 30;
      shm->users[ua].lvl = 1 + (shm->users[ua].xp / 100);
    }
  }

  shm->users[ua].in_battle = 0;
  shm->users[ua].waiting = 0;
  if (!is_bot) {
    shm->users[ub].in_battle = 0;
    shm->users[ub].waiting = 0;
  }
  shm->battle_active[slot] = 0;

  save_data();

  // Notify result
  Message res;
  memset(&res, 0, sizeof(res));
  res.mtype = (long)pid_a;
  res.action = MSG_BATTLE_STATE;
  res.status = a_won ? 1 : 0;
  msgsnd(msgid, &res, sizeof(Message) - sizeof(long), 0);

  if (!is_bot && pid_b > 0) {
    res.mtype = (long)pid_b;
    res.status = a_won ? 0 : 1;
    msgsnd(msgid, &res, sizeof(Message) - sizeof(long), 0);
  }

  sem_unlock(semid);
  return NULL;
}

// matchmaking thread
// cari lawan
void* matchmaking_thread(void* arg) {
  (void)arg;
  while (running) {
    sem_lock(semid);
    // Check for 2 waiting users
    int w_count = 0;
    int w_idx[MAX_USERS];
    for (int i = 0; i < shm->user_count; i++) {
      if (shm->users[i].waiting && !shm->users[i].in_battle)
        w_idx[w_count++] = i;
    }

    if (w_count >= 2) {
      int ua = w_idx[0];
      int ub = w_idx[1];
      shm->users[ua].waiting = 0;
      shm->users[ub].waiting = 0;

      // Find free battle slot
      int slot = -1;
      for (int i = 0; i < 10; i++) {
        if (!shm->battle_active[i]) {
          slot = i;
          break;
        }
      }

      if (slot >= 0) {
        shm->battle_pairs[slot][0] = ua;
        shm->battle_pairs[slot][1] = ub;

        // Get PIDs from waiting queue
        // We stored pid in extra field via match_queue_pid
        int pid_a = shm->match_queue[ua];
        int pid_b = shm->match_queue[ub];

        sem_unlock(semid);

        BattleArgs* ba = malloc(sizeof(BattleArgs));
        ba->slot = slot;
        ba->ua = ua;
        ba->ub = ub;
        ba->pid_a = pid_a;
        ba->pid_b = pid_b;

        pthread_t t;
        pthread_create(&t, NULL, battle_thread, ba);
        pthread_detach(t);
        continue;
      }
    }
    sem_unlock(semid);
    sleep(1);
  }
  return NULL;
}

// handle semua tipe message
void handle_message(Message* msg) {
  Message resp;
  memset(&resp, 0, sizeof(resp));
  resp.mtype = (long)msg->sender_pid;
  resp.status = 0;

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
      u->gold = 150;
      u->lvl = 1;
      u->xp = 0;
      u->weapon_idx = -1;
      shm->user_count++;
      resp.status = 1;
      strncpy(resp.response, "Account created!", 255);
      save_data();
    }
    sem_unlock(semid);
  } else if (msg->mtype == MSG_LOGIN) {
    sem_lock(semid);
    int idx = find_user(msg->username);
    if (idx < 0) {
      strncpy(resp.response, "User not found!", 255);
    } else if (strcmp(shm->users[idx].password, msg->password) != 0) {
      strncpy(resp.response, "Wrong password!", 255);
    } else if (shm->users[idx].logged_in) {
      strncpy(resp.response, "Already logged in elsewhere!", 255);
    } else {
      shm->users[idx].logged_in = 1;
      resp.status = 1;
      resp.user_idx = idx;
      strncpy(resp.response, "Welcome!", 255);
    }
    sem_unlock(semid);
  } else if (msg->mtype == MSG_LOGOUT) {
    sem_lock(semid);
    int idx = find_user(msg->username);
    if (idx >= 0) {
      shm->users[idx].logged_in = 0;
      shm->users[idx].waiting = 0;
    }
    resp.status = 1;
    sem_unlock(semid);
  } else if (msg->mtype == MSG_BATTLE_REQ) {
    // msg->extra: 0 = start search, 1 = timeout (bot)
    sem_lock(semid);
    int idx = find_user(msg->username);
    if (idx < 0) {
      sem_unlock(semid);
      return;
    }

    if (msg->extra == 0) {
      // Start searching
      shm->users[idx].waiting = 1;
      shm->match_queue[idx] = msg->sender_pid;
      resp.status = 1;
      strncpy(resp.response, "Searching...", 255);
    } else {
      // Timeout, fight bot
      shm->users[idx].waiting = 0;
      // Find free slot
      int slot = -1;
      for (int i = 0; i < 10; i++) {
        if (!shm->battle_active[i]) {
          slot = i;
          break;
        }
      }
      if (slot < 0) {
        strncpy(resp.response, "No battle slot available!", 255);
        sem_unlock(semid);
        goto send_resp;
      }
      shm->battle_pairs[slot][0] = idx;
      shm->battle_pairs[slot][1] = -1;
      int pid_a = msg->sender_pid;
      sem_unlock(semid);

      BattleArgs* ba = malloc(sizeof(BattleArgs));
      ba->slot = slot;
      ba->ua = idx;
      ba->ub = -1;
      ba->pid_a = pid_a;
      ba->pid_b = -1;

      pthread_t t;
      pthread_create(&t, NULL, battle_thread, ba);
      pthread_detach(t);
      resp.status = 1;
      strncpy(resp.response, "Bot match starting!", 255);
    }
    sem_unlock(semid);
  } else if (msg->mtype == MSG_BATTLE_ACT) {
    // Forward action to battle thread via typed msg
    int slot = msg->extra;
    sem_lock(semid);
    int idx = find_user(msg->username);
    int is_player_a = (idx >= 0 && shm->battle_pairs[slot][0] == idx);
    sem_unlock(semid);

    Message act;
    memset(&act, 0, sizeof(act));
    act.mtype = is_player_a ? (1000 + slot * 2) : (1001 + slot * 2);
    act.action = msg->action;
    msgsnd(msgid, &act, sizeof(Message) - sizeof(long), 0);
    return;  // no response needed
  } else if (msg->mtype == MSG_ARMORY_BUY) {
    sem_lock(semid);
    int idx = find_user(msg->username);
    if (idx < 0) {
      sem_unlock(semid);
      return;
    }
    int w = msg->extra;
    if (w < 0 || w >= WEAPON_COUNT) {
      strncpy(resp.response, "Invalid weapon!", 255);
    } else if (shm->users[idx].gold < WEAPON_PRICES[w]) {
      strncpy(resp.response, "Not enough gold!", 255);
    } else {
      shm->users[idx].gold -= WEAPON_PRICES[w];
      // Keep highest damage weapon
      if (shm->users[idx].weapon_idx < 0 ||
          WEAPON_BONUS[w] > WEAPON_BONUS[shm->users[idx].weapon_idx]) {
        shm->users[idx].weapon_idx = w;
      }
      resp.status = 1;
      snprintf(resp.response, 255, "Bought %s!", WEAPON_NAMES[w]);
      save_data();
    }
    sem_unlock(semid);
  }

send_resp:
  msgsnd(msgid, &resp, sizeof(Message) - sizeof(long), 0);
}

// handle signal term
void cleanup(int sig) {
  (void)sig;
  running = 0;
  save_data();
  if (shm) shmdt(shm);
  // Don't remove IPC here so persistent; user can run make clear_ipc
  exit(0);
}

// main function
int main() {
  // fungsu handle signall
  signal(SIGINT, cleanup);
  signal(SIGTERM, cleanup);

  // initialisasi IPC
  shmid = shmget(SHM_KEY, sizeof(SharedMem), IPC_CREAT | 0666);
  if (shmid < 0) {
    perror("shmget");
    exit(1);
  }
  shm = (SharedMem*)shmat(shmid, NULL, 0);
  if (shm == (void*)-1) {
    perror("shmat");
    exit(1);
  }
  memset(shm, 0, sizeof(SharedMem));

  msgid = msgget(MSG_KEY, IPC_CREAT | 0666);
  if (msgid < 0) {
    perror("msgget");
    exit(1);
  }

  semid = semget(SEM_KEY, 1, IPC_CREAT | 0666);
  if (semid < 0) {
    perror("semget");
    exit(1);
  }
  semctl(semid, 0, SETVAL, 1);

  load_data();

  // print otion / pertarungan ready boss
  printf("Orion is ready (PID: %d)\n", getpid());
  fflush(stdout);

  // start matchmaking thread
  pthread_t mm_thread;
  pthread_create(&mm_thread, NULL, matchmaking_thread, NULL);
  pthread_detach(mm_thread);

  // loop selama running
  while (running) {
    Message msg;
    //   terima semua jenis messag
    int got = 0;
    for (long t = 1; t <= 9; t++) {
      if (msgrcv(msgid, &msg, sizeof(Message) - sizeof(long), t, IPC_NOWAIT) >
          0) {
        handle_message(&msg);
        got = 1;
        break;
      }
    }
    if (!got) usleep(10000);
  }

  cleanup(0);
  return 0;
}
