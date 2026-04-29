#ifndef ARENA_H
#define ARENA_H

// include semua library
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

// define IPC Key
#define SHM_KEY 0x00001534
#define MSG_KEY 0x00007628
#define SEM_KEY 0x00006032

// define game config
#define MAX_USERS 50
#define MAX_USERNAME 32
#define MAX_PASSWORD 32
#define MAX_HISTORY 100
#define BASE_DAMAGE 10
#define BASE_HEALTH 100
#define MATCHMAKING_TIMEOUT 35
#define COOLDOWN_SEC 1

// define message type
#define MSG_REGISTER 1
#define MSG_LOGIN 2
#define MSG_LOGOUT 3
#define MSG_BATTLE_REQ 4
#define MSG_BATTLE_ACT 5
#define MSG_ARMORY_BUY 6
#define MSG_RESPONSE 10
#define MSG_BATTLE_STATE 11
#define MSG_MATCH_FOUND 12

// battle action
#define ACT_ATTACK 1
#define ACT_ULTIMATE 2
#define ACT_SURRENDER 3

// senjataaa
#define WEAPON_COUNT 5
static const char* WEAPON_NAMES[] = {"Wood Sword", "Iron Sword", "Steel Axe",
                                     "Demon Blade", "God Slayer"};
static const int WEAPON_PRICES[] = {100, 300, 600, 1500, 5000};
static const int WEAPON_BONUS[] = {5, 15, 30, 60, 150};

// struct battle history
typedef struct {
  char time_str[16];
  char opponent[MAX_USERNAME];
  int result;  // 1=WIN, 0=LOSS
  int xp_gained;
} BattleRecord;

// struct user
typedef struct {
  char username[MAX_USERNAME];
  char password[MAX_PASSWORD];
  int gold;
  int lvl;
  int xp;
  int weapon_idx;   // -1 = no weapon, 0-4 = weapon index
  int logged_in;    // 0 or 1
  int in_battle;    // 0 or 1
  int waiting;      // 1 = searching for match
  int battle_slot;  // which battle slot
  BattleRecord history[MAX_HISTORY];
  int history_count;
} User;

// strcut shared memory
typedef struct {
  User users[MAX_USERS];
  int user_count;
  // Battle slots: max 10 simultaneous battles
  // battle_pairs[i][0] = user idx A, battle_pairs[i][1] = user idx B
  int battle_pairs[10][2];
  int battle_hp[10][2];       // HP of each fighter in slot
  int battle_active[10];      // 1 = battle ongoing
  int battle_log[10][5][64];  // last 5 log entries per slot
  int battle_log_count[10];
  char battle_log_str[10][5][128];
  int match_queue[MAX_USERS];  // user indices waiting for match
  int match_queue_size;
} SharedMem;

// struct message
typedef struct {
  long mtype;
  int sender_pid;
  char username[MAX_USERNAME];
  char password[MAX_PASSWORD];
  int action;
  int extra;  // weapon index for buy, etc
  char response[256];
  int status;  // 0=fail, 1=ok
  int user_idx;
} Message;

// Semaphore helper, anti race cond wellll
static inline int sem_get() { return semget(SEM_KEY, 1, IPC_CREAT | 0666); }
static inline void sem_lock(int semid) {
  struct sembuf sb = {0, -1, 0};
  semop(semid, &sb, 1);
}
static inline void sem_unlock(int semid) {
  struct sembuf sb = {0, 1, 0};
  semop(semid, &sb, 1);
}

// fungsi kalkulasi, damage, health dan jutsu ulti
static inline int calc_damage(User* u) {
  int bonus = (u->weapon_idx >= 0) ? WEAPON_BONUS[u->weapon_idx] : 0;
  return BASE_DAMAGE + (u->xp / 50) + bonus;
}

static inline int calc_health(User* u) { return BASE_HEALTH + (u->xp / 10); }

static inline int calc_ultimate(User* u) { return calc_damage(u) * 3; }

#endif
