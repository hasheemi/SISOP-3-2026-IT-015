// include konstant dan library dari arena
#include "arena.h"

// inisiasi variabel global
int msgid, shmid, semid;
SharedMem* shm;
int my_pid;
int my_user_idx = -1;
char my_username[MAX_USERNAME];

// terminal
struct termios orig_termios;

void set_raw_mode() {
  struct termios raw;
  tcgetattr(STDIN_FILENO, &raw);
  orig_termios = raw;
  raw.c_lflag &= ~(ICANON | ECHO);
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 1;
  tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}

void restore_terminal() { tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios); }

// display helper
void clear_screen() {
  printf("\033[2J\033[H");
  fflush(stdout);
}

void print_banner() {
  // cek apakah figlet tersedia
  int has_figlet = system("command -v figlet > /dev/null 2>&1");

  if (has_figlet == 0) {
    system("figlet \"BATTLE OF ETERION\"");
  } else {
    printf(" ____  ____  ____  ____  __  __  _  _ \n");
    printf("( ___)(_  _)( ___)(  _ \\(  )(  )( \\( )\n");
    printf(" )__)   )(   )__)  )   / )(__)(  )  ( \n");
    printf("(____) (__) (____)(___)(______)(___) \n\n");
  }
}

// print health bar format
void print_health_bar(int hp, int max_hp) {
  int bar_len = 20;
  int filled = (max_hp > 0) ? (hp * bar_len / max_hp) : 0;
  if (filled < 0) filled = 0;
  printf("[");
  for (int i = 0; i < bar_len; i++) {
    if (i < filled)
      printf("\033[32m=\033[0m");
    else
      printf(" ");
  }
  printf("] %d/%d", hp, max_hp);
}

// IPC helper , send dan recieve
Message send_and_recv(Message* msg) {
  msgsnd(msgid, msg, sizeof(Message) - sizeof(long), 0);
  Message resp;
  msgrcv(msgid, &resp, sizeof(Message) - sizeof(long), (long)my_pid, 0);
  return resp;
}

// buat tampilan menu
void show_main_menu() {
  clear_screen();
  print_banner();
  printf("1. Register\n");
  printf("2. Login\n");
  printf("3. Exit\n");
  printf("Choice: ");
  fflush(stdout);
}

// fungsi register , usernmae dan password
int hndl_register() {
  char username[MAX_USERNAME], password[MAX_PASSWORD];
  printf("\n=== CREATE ACCOUNT ===\n");
  printf("Username: ");
  scanf("%s", username);
  printf("Password: ");
  scanf("%s", password);

  Message msg;
  memset(&msg, 0, sizeof(msg));
  msg.mtype = MSG_REGISTER;
  msg.sender_pid = my_pid;
  strncpy(msg.username, username, MAX_USERNAME - 1);
  strncpy(msg.password, password, MAX_PASSWORD - 1);

  Message resp = send_and_recv(&msg);
  printf("%s\n", resp.response);
  sleep(1);
  return resp.status;
}

// fungsi login
int hndl_login() {
  char username[MAX_USERNAME], password[MAX_PASSWORD];
  printf("\n=== LOGIN ===\n");
  printf("Username: ");
  scanf("%s", username);
  printf("Password: ");
  scanf("%s", password);

  Message msg;
  memset(&msg, 0, sizeof(msg));
  msg.mtype = MSG_LOGIN;
  msg.sender_pid = my_pid;
  strncpy(msg.username, username, MAX_USERNAME - 1);
  strncpy(msg.password, password, MAX_PASSWORD - 1);

  Message resp = send_and_recv(&msg);
  printf("%s\n", resp.response);
  sleep(1);
  // cek jumlah user
  if (resp.status) {
    strncpy(my_username, username, MAX_USERNAME - 1);
    my_user_idx = resp.user_idx;
  }
  return resp.status;
}

void hndl_logout() {
  Message msg;
  memset(&msg, 0, sizeof(msg));
  msg.mtype = MSG_LOGOUT;
  msg.sender_pid = my_pid;
  strncpy(msg.username, my_username, MAX_USERNAME - 1);
  msgsnd(msgid, &msg, sizeof(Message) - sizeof(long), 0);
  my_user_idx = -1;
  my_username[0] = '\0';
}

// ============ BATTLE ============
void show_battle_screen(int slot, const char* opp_name, int max_hp_a,
                        int max_hp_b) {
  clear_screen();
  printf("========== ARENA ==========\n");

  User* u = &shm->users[my_user_idx];
  int hp_a = shm->battle_hp[slot][0];
  int hp_b = shm->battle_hp[slot][1];
  int is_a = (shm->battle_pairs[slot][0] == my_user_idx);

  int my_hp = is_a ? hp_a : hp_b;
  int opp_hp = is_a ? hp_b : hp_a;
  int my_max = is_a ? max_hp_a : max_hp_b;
  int opp_max = is_a ? max_hp_b : max_hp_a;

  printf("%-20s Lvl %d\n", my_username, u->lvl);
  printf("HP: ");
  print_health_bar(my_hp, my_max);
  printf("\n\n            VS\n\n");

  printf("%-20s Lvl %d | Weapon: %s\n", opp_name, 1, "?");
  printf("HP: ");
  print_health_bar(opp_hp, opp_max);
  printf("\n\n--- Combat Log ---\n");

  int cnt = shm->battle_log_count[slot];
  int start = cnt - 5;
  if (start < 0) start = 0;
  for (int i = start; i < cnt; i++) {
    printf("%s\n", shm->battle_log_str[slot][i]);
  }
  // pad to 5 lines
  for (int i = cnt; i < start + 5; i++) printf("\n");

  printf("\nCD: Atk(%.0fs) | Ult(%s)\n", (double)COOLDOWN_SEC,
         u->weapon_idx >= 0 ? "ready" : "no weapon");
  printf("[a] Attack  [u] Ultimate\n");
  fflush(stdout);
}

void hndl_battle() {
  clear_screen();
  print_banner();
  printf("Searching for an opponent...");
  fflush(stdout);

  // Send battle request
  Message msg;
  memset(&msg, 0, sizeof(msg));
  msg.mtype = MSG_BATTLE_REQ;
  msg.sender_pid = my_pid;
  msg.extra = 0;  // start search
  strncpy(msg.username, my_username, MAX_USERNAME - 1);
  Message resp = send_and_recv(&msg);

  if (!resp.status) {
    printf("\nFailed to start battle.\n");
    sleep(2);
    return;
  }

  // Wait for match or timeout
  int found = 0;
  int slot = -1;
  char opp_name[MAX_USERNAME] = "Wild Beast";

  for (int t = MATCHMAKING_TIMEOUT; t > 0; t--) {
    // Check for match found message
    Message check;
    if (msgrcv(msgid, &check, sizeof(Message) - sizeof(long), (long)my_pid,
               IPC_NOWAIT) > 0) {
      if (check.action == MSG_MATCH_FOUND) {
        slot = check.user_idx;
        strncpy(opp_name, check.username, MAX_USERNAME - 1);
        found = 1;
        break;
      }
    }
    printf("\rSearching for an opponent... [%2d s]  ", t);
    fflush(stdout);
    sleep(1);
  }

  if (!found) {
    // Request bot match
    memset(&msg, 0, sizeof(msg));
    msg.mtype = MSG_BATTLE_REQ;
    msg.sender_pid = my_pid;
    msg.extra = 1;  // timeout, want bot
    strncpy(msg.username, my_username, MAX_USERNAME - 1);
    resp = send_and_recv(&msg);

    // Wait for match found
    Message check;
    int waited = 0;
    while (waited < 5) {
      if (msgrcv(msgid, &check, sizeof(Message) - sizeof(long), (long)my_pid,
                 IPC_NOWAIT) > 0) {
        if (check.action == MSG_MATCH_FOUND) {
          slot = check.user_idx;
          strncpy(opp_name, check.username, MAX_USERNAME - 1);
          found = 1;
          break;
        }
      }
      sleep(1);
      waited++;
    }
  }

  if (!found || slot < 0) {
    printf("\nCould not start battle.\n");
    sleep(2);
    return;
  }

  // Get max HP values
  User* u = &shm->users[my_user_idx];
  int max_hp_me = calc_health(u);
  int max_hp_opp = BASE_HEALTH + 20;  // approximate; for bot or player

  int opp_idx = shm->battle_pairs[slot][1];
  if (opp_idx >= 0 && opp_idx != my_user_idx) {
    max_hp_opp = calc_health(&shm->users[opp_idx]);
  }

  // Set terminal to raw for keyboard input
  set_raw_mode();

  int is_a = (shm->battle_pairs[slot][0] == my_user_idx);
  int max_hp_a = is_a ? max_hp_me : max_hp_opp;
  int max_hp_b = is_a ? max_hp_opp : max_hp_me;

  while (shm->battle_active[slot]) {
    show_battle_screen(slot, opp_name, max_hp_a, max_hp_b);

    // Read key (non-blocking)
    char c = 0;
    int n = read(STDIN_FILENO, &c, 1);

    if (n > 0) {
      if (c == 'a' || c == 'A') {
        Message act;
        memset(&act, 0, sizeof(act));
        act.mtype = MSG_BATTLE_ACT;
        act.sender_pid = my_pid;
        act.action = ACT_ATTACK;
        act.extra = slot;
        strncpy(act.username, my_username, MAX_USERNAME - 1);
        msgsnd(msgid, &act, sizeof(Message) - sizeof(long), 0);
      } else if (c == 'u' || c == 'U') {
        if (u->weapon_idx >= 0) {
          Message act;
          memset(&act, 0, sizeof(act));
          act.mtype = MSG_BATTLE_ACT;
          act.sender_pid = my_pid;
          act.action = ACT_ULTIMATE;
          act.extra = slot;
          strncpy(act.username, my_username, MAX_USERNAME - 1);
          msgsnd(msgid, &act, sizeof(Message) - sizeof(long), 0);
        }
      }
    }

    // Check for battle end message
    Message end_check;
    if (msgrcv(msgid, &end_check, sizeof(Message) - sizeof(long), (long)my_pid,
               IPC_NOWAIT) > 0) {
      if (end_check.action == MSG_BATTLE_STATE) {
        restore_terminal();
        clear_screen();
        show_battle_screen(slot, opp_name, max_hp_a, max_hp_b);
        if (end_check.status) {
          printf("\n\n=== VICTORY ===\n");
        } else {
          printf("\n\n=== DEFEAT ===\n");
        }
        printf("Battle ended. Press [ENTER] to continue...");
        fflush(stdout);
        // Restore normal input
        struct termios t2;
        tcgetattr(STDIN_FILENO, &t2);
        t2.c_lflag |= (ICANON | ECHO);
        t2.c_cc[VMIN] = 1;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &t2);
        getchar();
        getchar();
        return;
      }
    }

    usleep(200000);  // refresh 5fps
  }

  restore_terminal();

  // Battle ended without receiving message (race), wait briefly
  clear_screen();
  Message end_msg;
  int got_result = 0;
  for (int i = 0; i < 10; i++) {
    if (msgrcv(msgid, &end_msg, sizeof(Message) - sizeof(long), (long)my_pid,
               IPC_NOWAIT) > 0) {
      if (end_msg.action == MSG_BATTLE_STATE) {
        got_result = 1;
        break;
      }
    }
    usleep(100000);
  }
  if (got_result) {
    if (end_msg.status)
      printf("\n=== VICTORY ===\n");
    else
      printf("\n=== DEFEAT ===\n");
  }
  printf("Battle ended. Press [ENTER] to continue...");
  fflush(stdout);
  getchar();
  getchar();
}

// ============ ARMORY ============
void hndl_armory() {
  while (1) {
    clear_screen();
    User* u = &shm->users[my_user_idx];
    printf("==== ARMORY ====\n");
    printf("Gold: %d\n", u->gold);
    for (int i = 0; i < WEAPON_COUNT; i++) {
      printf("%d. %-15s | %5d G | +%3d Dmg\n", i + 1, WEAPON_NAMES[i],
             WEAPON_PRICES[i], WEAPON_BONUS[i]);
    }
    printf("0. Back | Choice: ");
    fflush(stdout);

    int choice;
    scanf("%d", &choice);
    if (choice == 0) return;
    if (choice < 1 || choice > WEAPON_COUNT) continue;

    Message msg;
    memset(&msg, 0, sizeof(msg));
    msg.mtype = MSG_ARMORY_BUY;
    msg.sender_pid = my_pid;
    msg.extra = choice - 1;
    strncpy(msg.username, my_username, MAX_USERNAME - 1);

    Message resp = send_and_recv(&msg);
    printf("%s\n", resp.response);
    sleep(1);
  }
}

// tampilan battle history
void hndl_history() {
  clear_screen();
  // get data user
  User* u = &shm->users[my_user_idx];
  // tampilan tabel
  printf("==== BATTLE HISTORY ====\n");
  printf("%-8s %-15s %-6s %-5s\n", "Time", "Opponent", "Res", "XP");
  printf("-------------------------------------------\n");

  if (u->history_count == 0) {
    printf("No battles yet.\n");
  } else {
    for (int i = u->history_count - 1; i >= 0; i--) {
      BattleRecord* r = &u->history[i];
      printf("%-8s %-15s %-6s +%d XP\n", r->time_str, r->opponent,
             r->result ? "\033[32mWIN\033[0m" : "\033[31mLOSS\033[0m",
             r->xp_gained);
    }
  }
  printf("\nPress any key...");
  fflush(stdout);
  getchar();
  getchar();
}

// game menu
void game_menu() {
  while (1) {
    clear_screen();
    print_banner();

    User* u = &shm->users[my_user_idx];
    printf("---------- PROFILE ----------\n");
    printf("Name: %-15s Lvl: %d\n", my_username, u->lvl);
    printf("Gold: %-15d XP : %d\n", u->gold, u->xp);
    printf("-----------------------------\n\n");
    printf("1. Battle\n");
    printf("2. Armory\n");
    printf("3. History\n");
    printf("4. Logout\n");
    printf("\n> Choice: ");
    fflush(stdout);

    int choice;
    scanf("%d", &choice);

    // handle pilihan menu
    if (choice == 1)
      hndl_battle();
    else if (choice == 2)
      hndl_armory();
    else if (choice == 3)
      hndl_history();
    else if (choice == 4) {
      hndl_logout();
      return;
    }
  }
}

// main function
int main() {
  my_pid = getpid();

  // konnect to IPC
  shmid = shmget(SHM_KEY, sizeof(SharedMem), 0666);
  if (shmid < 0) {
    printf("Orion are you there?\n");
    return 1;
  }
  shm = (SharedMem*)shmat(shmid, NULL, 0);
  if (shm == (void*)-1) {
    printf("Orion are you there?\n");
    return 1;
  }

  msgid = msgget(MSG_KEY, 0666);
  if (msgid < 0) {
    printf("Orion are you there?\n");
    return 1;
  }

  semid = semget(SEM_KEY, 1, 0666);
  if (semid < 0) {
    printf("Orion are you there?\n");
    return 1;
  }

  // loop forever sampe break
  while (1) {
    show_main_menu();
    int choice;
    scanf("%d", &choice);

    if (choice == 1) {
      hndl_register();
    } else if (choice == 2) {
      if (hndl_login()) {
        game_menu();
      }
    } else if (choice == 3) {
      if (my_user_idx >= 0) hndl_logout();
      printf("Goodbye!\n");
      break;
    }
  }

  shmdt(shm);
  return 0;
}
