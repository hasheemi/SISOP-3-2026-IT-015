#ifndef ARENA_H
#define ARENA_H

#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

// ==================== IPC KEYS ====================
#define SHM_KEY 0x00001234
#define MSG_KEY 0x00005678
#define SEM_KEY 0x00009012

// ==================== STRUCTURES ====================

// Player data structure
typedef struct {
  char username[32];
  char password[32];
  int gold;
  int level;
  int xp;
  int is_logged_in;   // 1 if logged in
  int weapon_damage;  // highest weapon damage
  pid_t client_pid;   // PID of logged in client
} Player;

// Battle history entry
typedef struct {
  char username[32];
  char opponent[32];
  char result[16];  // "Win" or "Lose"
  int gold_earned;
  int xp_earned;
  time_t battle_time;
} BattleHistory;

// Matchmaking queue entry
typedef struct {
  char username[32];
  pid_t client_pid;
  long timestamp;
} MatchEntry;

// Message queue structure
typedef struct {
  long msg_type;
  char command[64];
  char data[256];
  pid_t client_pid;
} Message;

// Shared memory structure for all players
typedef struct {
  Player players[100];
  int player_count;
  BattleHistory histories[1000];
  int history_count;
  MatchEntry match_queue[100];
  int match_queue_count;
  sem_t shm_sem;
  sem_t match_sem;
} SharedArena;

// ==================== COMMANDS ====================
#define CMD_REGISTER "REGISTER"
#define CMD_LOGIN "LOGIN"
#define CMD_LOGOUT "LOGOUT"
#define CMD_BATTLE "BATTLE"
#define CMD_STATUS "STATUS"
#define CMD_HISTORY "HISTORY"
#define CMD_EXIT "EXIT"

#define RESP_SUCCESS "SUCCESS"
#define RESP_FAIL "FAIL"
#define RESP_ALREADY_LOGGED "ALREADY_LOGGED"
#define RESP_USER_EXISTS "USER_EXISTS"
#define RESP_WRONG_PASS "WRONG_PASS"
#define RESP_NOT_FOUND "NOT_FOUND"

// ==================== HELPER FUNCTIONS ====================

// Get shared memory
static inline SharedArena* get_shared_arena() {
  int shmid = shmget(SHM_KEY, sizeof(SharedArena), IPC_CREAT | 0666);
  if (shmid == -1) {
    perror("shmget");
    return NULL;
  }
  SharedArena* arena = (SharedArena*)shmat(shmid, NULL, 0);
  if (arena == (void*)-1) {
    perror("shmat");
    return NULL;
  }
  return arena;
}

// Initialize shared memory (call from server only)
static inline void init_shared_arena(SharedArena* arena) {
  memset(arena, 0, sizeof(SharedArena));
  sem_init(&arena->shm_sem, 1, 1);
  sem_init(&arena->match_sem, 1, 1);
  arena->player_count = 0;
  arena->history_count = 0;
  arena->match_queue_count = 0;
}

// Get message queue
static inline int get_msg_queue() {
  int msgid = msgget(MSG_KEY, IPC_CREAT | 0666);
  if (msgid == -1) {
    perror("msgget");
    return -1;
  }
  return msgid;
}

// Find player by username
static inline Player* find_player(SharedArena* arena, const char* username) {
  for (int i = 0; i < arena->player_count; i++) {
    if (strcmp(arena->players[i].username, username) == 0) {
      return &arena->players[i];
    }
  }
  return NULL;
}

// Calculate level based on XP (every 100 XP = level up)
static inline int calculate_level(int xp) { return 1 + (xp / 100); }

// Calculate health based on XP
static inline int calculate_health(int xp) { return 100 + (xp / 10); }

// Calculate damage based on XP and weapon
static inline int calculate_damage(int xp, int weapon_damage) {
  return 10 + (xp / 20) + weapon_damage;
}

// Calculate XP needed for next level (sudah ada di arena.h)
static inline int xp_to_next_level(int xp) { return 100 - (xp % 100); }

// Function declarations (implemented in orion.c)
void save_data_to_file(SharedArena* arena);
void load_data_from_file(SharedArena* arena);

#endif