#include "arena.h"

// Global variables
int msgid;
int shmid;
SharedArena* arena;
volatile int server_running = 1;

// Forward declarations
void* fight_bot_timeout(void* arg);
void process_matchmaking();
void fight_bot(const char* username, pid_t client_pid);
void simulate_battle(const char* player1, const char* player2, pid_t pid1,
                     pid_t pid2);

// Weapon data structure
typedef struct {
  char name[32];
  int damage;
} Weapon;

// Available weapons
Weapon weapons[] = {{"Iron Sword", 15},    {"Steel Blade", 25},
                    {"Dragon Slayer", 40}, {"Excalibur", 60},
                    {"Frostfang", 35},     {"Thunder Hammer", 45}};
int weapon_count = 6;

// Timeout data structure
typedef struct {
  char username[32];
  pid_t client_pid;
  int msgid;
  SharedArena* arena;
} TimeoutData;

// Get highest weapon damage for a player
int get_highest_weapon_damage(Player* player) {
  int weapon_idx = (player->level - 1) % weapon_count;
  return weapons[weapon_idx].damage;
}

// Add battle history
void add_battle_history(SharedArena* arena, const char* username,
                        const char* opponent, const char* result,
                        int gold_earned, int xp_earned) {
  sem_wait(&arena->shm_sem);

  if (arena->history_count < 1000) {
    BattleHistory* history = &arena->histories[arena->history_count++];
    strcpy(history->username, username);
    strcpy(history->opponent, opponent);
    strcpy(history->result, result);
    history->gold_earned = gold_earned;
    history->xp_earned = xp_earned;
    history->battle_time = time(NULL);
  }

  sem_post(&arena->shm_sem);
  save_data_to_file(arena);
}

// Update player stats after battle
void update_player_stats(SharedArena* arena, Player* player, int won,
                         int gold_earned, int xp_earned) {
  sem_wait(&arena->shm_sem);

  player->gold += gold_earned;
  player->xp += xp_earned;

  // Update level based on XP (every 100 XP = level up)
  int new_level = 1 + (player->xp / 100);
  if (new_level > player->level) {
    printf("[LEVEL UP] %s reached level %d!\n", player->username, new_level);
    player->level = new_level;
  }

  // Update weapon damage
  player->weapon_damage = get_highest_weapon_damage(player);

  sem_post(&arena->shm_sem);
  save_data_to_file(arena);
}

// Simulate battle between two players
void simulate_battle(const char* player1_name, const char* player2_name,
                     pid_t pid1, pid_t pid2) {
  printf("[BATTLE] Battle started: %s vs %s\n", player1_name, player2_name);

  // Get players
  Player* p1 = find_player(arena, player1_name);
  Player* p2 = find_player(arena, player2_name);

  if (!p1 || !p2) {
    printf("[ERROR] Player not found for battle\n");
    return;
  }

  // Calculate HP and Damage
  int p1_hp = calculate_health(p1->xp) + 50;
  int p2_hp = calculate_health(p2->xp) + 50;
  int p1_damage = calculate_damage(p1->xp, p1->weapon_damage);
  int p2_damage = calculate_damage(p2->xp, p2->weapon_damage);

  printf("[BATTLE] %s: HP=%d, DMG=%d\n", player1_name, p1_hp, p1_damage);
  printf("[BATTLE] %s: HP=%d, DMG=%d\n", player2_name, p2_hp, p2_damage);

  // Simulate turn-based combat
  int p1_cur_hp = p1_hp;
  int p2_cur_hp = p2_hp;
  int turn = 0;
  int round_num = 1;

  while (p1_cur_hp > 0 && p2_cur_hp > 0) {
    usleep(500000);  // 0.5 second delay

    if (turn % 2 == 0) {
      // Player 1 attacks
      int damage = p1_damage + (rand() % 20);
      p2_cur_hp -= damage;
      printf("[ROUND %d] %s deals %d damage to %s! (HP: %d)\n", round_num,
             player1_name, damage, player2_name, p2_cur_hp > 0 ? p2_cur_hp : 0);
    } else {
      // Player 2 attacks
      int damage = p2_damage + (rand() % 20);
      p1_cur_hp -= damage;
      printf("[ROUND %d] %s deals %d damage to %s! (HP: %d)\n", round_num,
             player2_name, damage, player1_name, p1_cur_hp > 0 ? p1_cur_hp : 0);
    }

    turn++;
    round_num++;
  }

  // Determine winner
  int p1_won = (p2_cur_hp <= 0);

  // Calculate rewards
  int p1_gold, p1_xp, p2_gold, p2_xp;

  if (p1_won) {
    p1_gold = 120;
    p1_xp = 50;
    p2_gold = 30;
    p2_xp = 15;

    printf("\n[WINNER] %s WINS the battle!\n", player1_name);
    printf("[REWARD] %s: +%d Gold, +%d XP\n", player1_name, p1_gold, p1_xp);
    printf("[REWARD] %s: +%d Gold, +%d XP\n", player2_name, p2_gold, p2_xp);

    // Add history
    add_battle_history(arena, player1_name, player2_name, "Win", p1_gold,
                       p1_xp);
    add_battle_history(arena, player2_name, player1_name, "Lose", p2_gold,
                       p2_xp);

    // Update stats
    update_player_stats(arena, p1, 1, p1_gold, p1_xp);
    update_player_stats(arena, p2, 0, p2_gold, p2_xp);

    // Send result to clients
    Message result_msg;

    result_msg.msg_type = pid1;
    strcpy(result_msg.command, "BATTLE_RESULT");
    snprintf(result_msg.data, sizeof(result_msg.data),
             "VICTORY! +%d Gold, +%d XP\nGold: %d, Level: %d, XP: %d", p1_gold,
             p1_xp, p1->gold, p1->level, p1->xp);
    msgsnd(msgid, &result_msg, sizeof(Message) - sizeof(long), 0);

    result_msg.msg_type = pid2;
    strcpy(result_msg.command, "BATTLE_RESULT");
    snprintf(result_msg.data, sizeof(result_msg.data),
             "DEFEAT! +%d Gold, +%d XP\nGold: %d, Level: %d, XP: %d", p2_gold,
             p2_xp, p2->gold, p2->level, p2->xp);
    msgsnd(msgid, &result_msg, sizeof(Message) - sizeof(long), 0);

  } else {
    p1_gold = 30;
    p1_xp = 15;
    p2_gold = 120;
    p2_xp = 50;

    printf("\n[WINNER] %s WINS the battle!\n", player2_name);
    printf("[REWARD] %s: +%d Gold, +%d XP\n", player1_name, p1_gold, p1_xp);
    printf("[REWARD] %s: +%d Gold, +%d XP\n", player2_name, p2_gold, p2_xp);

    add_battle_history(arena, player1_name, player2_name, "Lose", p1_gold,
                       p1_xp);
    add_battle_history(arena, player2_name, player1_name, "Win", p2_gold,
                       p2_xp);

    update_player_stats(arena, p1, 0, p1_gold, p1_xp);
    update_player_stats(arena, p2, 1, p2_gold, p2_xp);

    Message result_msg;

    result_msg.msg_type = pid1;
    strcpy(result_msg.command, "BATTLE_RESULT");
    snprintf(result_msg.data, sizeof(result_msg.data),
             "DEFEAT! +%d Gold, +%d XP\nGold: %d, Level: %d, XP: %d", p1_gold,
             p1_xp, p1->gold, p1->level, p1->xp);
    msgsnd(msgid, &result_msg, sizeof(Message) - sizeof(long), 0);

    result_msg.msg_type = pid2;
    strcpy(result_msg.command, "BATTLE_RESULT");
    snprintf(result_msg.data, sizeof(result_msg.data),
             "VICTORY! +%d Gold, +%d XP\nGold: %d, Level: %d, XP: %d", p2_gold,
             p2_xp, p2->gold, p2->level, p2->xp);
    msgsnd(msgid, &result_msg, sizeof(Message) - sizeof(long), 0);
  }
}

// Fight against bot
void fight_bot(const char* username, pid_t client_pid) {
  printf("[BOT MATCH] %s is fighting against a monster\n", username);

  Player* player = find_player(arena, username);
  if (!player) {
    Message response;
    response.msg_type = client_pid;
    strcpy(response.command, RESP_FAIL);
    strcpy(response.data, "Player not found");
    msgsnd(msgid, &response, sizeof(Message) - sizeof(long), 0);
    return;
  }

  // Bot stats
  char bot_name[] = "Shadow Monster";
  int bot_xp = player->xp - 20 + (rand() % 40);
  if (bot_xp < 0) bot_xp = 10;
  int bot_hp = calculate_health(bot_xp) + 40;
  int bot_damage = calculate_damage(bot_xp, 10);
  int player_hp = calculate_health(player->xp) + 50;
  int player_damage = calculate_damage(player->xp, player->weapon_damage);

  printf("[BOT MATCH] %s: HP=%d, DMG=%d\n", username, player_hp, player_damage);
  printf("[BOT MATCH] Monster: HP=%d, DMG=%d\n", bot_hp, bot_damage);

  // Send match found message
  Message match_msg;
  match_msg.msg_type = client_pid;
  strcpy(match_msg.command, "MATCH_FOUND");
  snprintf(match_msg.data, sizeof(match_msg.data), "%s|1", bot_name);
  msgsnd(msgid, &match_msg, sizeof(Message) - sizeof(long), 0);

  // Wait for client to be ready (35 seconds matchmaking)
  sleep(35);

  // Simulate battle
  printf("[BOT BATTLE] Battle started: %s vs %s\n", username, bot_name);

  int round_num = 1;
  int player_cur_hp = player_hp;
  int bot_cur_hp = bot_hp;
  int turn = 0;

  while (player_cur_hp > 0 && bot_cur_hp > 0) {
    usleep(500000);

    if (turn % 2 == 0) {
      // Player attacks
      int damage = player_damage + (rand() % 15);
      bot_cur_hp -= damage;
      printf("[ROUND %d] You deal %d damage to Monster! (HP: %d)\n", round_num,
             damage, bot_cur_hp > 0 ? bot_cur_hp : 0);
    } else {
      // Bot attacks
      int damage = bot_damage + (rand() % 15);
      player_cur_hp -= damage;
      printf("[ROUND %d] Monster deals %d damage to you! (HP: %d)\n", round_num,
             damage, player_cur_hp > 0 ? player_cur_hp : 0);
    }
    turn++;
    round_num++;
  }

  int player_won = (bot_cur_hp <= 0);
  int gold_earned, xp_earned;

  if (player_won) {
    gold_earned = 80;
    xp_earned = 35;
    printf("\n[WINNER] You defeated the Monster!\n");
  } else {
    gold_earned = 20;
    xp_earned = 10;
    printf("\n[LOSER] You were defeated by the Monster!\n");
  }

  add_battle_history(arena, username, bot_name, player_won ? "Win" : "Lose",
                     gold_earned, xp_earned);
  update_player_stats(arena, player, player_won, gold_earned, xp_earned);

  Message result_msg;
  result_msg.msg_type = client_pid;
  strcpy(result_msg.command, "BATTLE_RESULT");
  char result_data[512];
  snprintf(result_data, sizeof(result_data),
           "%s! +%d Gold, +%d XP\nGold: %d, Level: %d, XP: %d",
           player_won ? "VICTORY" : "DEFEAT", gold_earned, xp_earned,
           player->gold, player->level, player->xp);
  strcpy(result_msg.data, result_data);
  msgsnd(msgid, &result_msg, sizeof(Message) - sizeof(long), 0);
}

// Process matchmaking queue
void process_matchmaking() {
  sem_wait(&arena->match_sem);

  if (arena->match_queue_count >= 2) {
    // Pair first two players in queue
    MatchEntry* p1 = &arena->match_queue[0];
    MatchEntry* p2 = &arena->match_queue[1];

    printf("[MATCHMAKING] Pairing %s with %s\n", p1->username, p2->username);

    // Send match found to both clients
    Message match_msg;

    match_msg.msg_type = p1->client_pid;
    strcpy(match_msg.command, "MATCH_FOUND");
    snprintf(match_msg.data, sizeof(match_msg.data), "%s|0", p2->username);
    msgsnd(msgid, &match_msg, sizeof(Message) - sizeof(long), 0);

    match_msg.msg_type = p2->client_pid;
    strcpy(match_msg.command, "MATCH_FOUND");
    snprintf(match_msg.data, sizeof(match_msg.data), "%s|0", p1->username);
    msgsnd(msgid, &match_msg, sizeof(Message) - sizeof(long), 0);

    // Remove from queue
    for (int i = 2; i < arena->match_queue_count; i++) {
      arena->match_queue[i - 2] = arena->match_queue[i];
    }
    arena->match_queue_count -= 2;

    sem_post(&arena->match_sem);

    // Wait 35 seconds then simulate battle
    sleep(35);
    simulate_battle(p1->username, p2->username, p1->client_pid, p2->client_pid);
  } else {
    sem_post(&arena->match_sem);
  }
}

// Timeout function for bot match
void* fight_bot_timeout(void* arg) {
  TimeoutData* data = (TimeoutData*)arg;

  // Wait 35 seconds
  sleep(35);

  // Check if player is still in queue (not matched with another player)
  int still_in_queue = 0;
  int queue_index = -1;

  sem_wait(&data->arena->match_sem);

  for (int i = 0; i < data->arena->match_queue_count; i++) {
    if (strcmp(data->arena->match_queue[i].username, data->username) == 0) {
      still_in_queue = 1;
      queue_index = i;
      break;
    }
  }

  if (still_in_queue && queue_index >= 0) {
    // Remove from queue
    for (int i = queue_index; i < data->arena->match_queue_count - 1; i++) {
      data->arena->match_queue[i] = data->arena->match_queue[i + 1];
    }
    data->arena->match_queue_count--;

    sem_post(&data->arena->match_sem);

    // Fight bot
    printf("[MATCHMAKING] No opponent found for %s, fighting bot\n",
           data->username);
    fight_bot(data->username, data->client_pid);
  } else {
    sem_post(&data->arena->match_sem);
  }

  free(data);
  return NULL;
}

// Handle register request
void handle_register(Message* msg) {
  char username[32], password[32];
  sscanf(msg->data, "%[^|]|%s", username, password);

  printf("[REGISTER] Request from %s\n", username);

  Message response;
  response.msg_type = msg->client_pid;

  sem_wait(&arena->shm_sem);

  // Check if username exists
  Player* existing = find_player(arena, username);
  if (existing != NULL) {
    strcpy(response.command, RESP_USER_EXISTS);
    strcpy(response.data, "Username already exists");
    printf("[REGISTER] Failed: %s already exists\n", username);
  } else {
    // Create new player
    Player* new_player = &arena->players[arena->player_count++];
    strcpy(new_player->username, username);
    strcpy(new_player->password, password);
    new_player->gold = 150;
    new_player->level = 1;
    new_player->xp = 0;
    new_player->is_logged_in = 0;
    new_player->client_pid = -1;
    new_player->weapon_damage = get_highest_weapon_damage(new_player);

    strcpy(response.command, RESP_SUCCESS);
    strcpy(response.data, "Registration successful");
    printf("[REGISTER] Success: %s created\n", username);

    // Save to persistent storage
    save_data_to_file(arena);
  }

  sem_post(&arena->shm_sem);
  msgsnd(msgid, &response, sizeof(Message) - sizeof(long), 0);
}

// Handle login request
void handle_login(Message* msg) {
  char username[32], password[32];
  sscanf(msg->data, "%[^|]|%s", username, password);

  printf("[LOGIN] Request from %s (PID: %d)\n", username, msg->client_pid);

  Message response;
  response.msg_type = msg->client_pid;

  sem_wait(&arena->shm_sem);

  Player* player = find_player(arena, username);

  if (player == NULL) {
    strcpy(response.command, RESP_NOT_FOUND);
    strcpy(response.data, "Username not found");
    printf("[LOGIN] Failed: %s not found\n", username);
  } else if (strcmp(player->password, password) != 0) {
    strcpy(response.command, RESP_WRONG_PASS);
    strcpy(response.data, "Wrong password");
    printf("[LOGIN] Failed: wrong password for %s\n", username);
  } else if (player->is_logged_in) {
    strcpy(response.command, RESP_ALREADY_LOGGED);
    strcpy(response.data, "Account already logged in");
    printf("[LOGIN] Failed: %s already logged in\n", username);
  } else {
    player->is_logged_in = 1;
    player->client_pid = msg->client_pid;

    strcpy(response.command, RESP_SUCCESS);
    snprintf(response.data, sizeof(response.data), "%d|%d|%d", player->gold,
             player->level, player->xp);
    printf("[LOGIN] Success: %s logged in\n", username);

    // Save to persistent storage
    save_data_to_file(arena);
  }

  sem_post(&arena->shm_sem);
  msgsnd(msgid, &response, sizeof(Message) - sizeof(long), 0);
}

// Handle logout request
void handle_logout(Message* msg) {
  char username[32];
  strcpy(username, msg->data);

  printf("[LOGOUT] Request from %s\n", username);

  sem_wait(&arena->shm_sem);

  Player* player = find_player(arena, username);
  if (player && player->is_logged_in) {
    player->is_logged_in = 0;
    player->client_pid = -1;
    printf("[LOGOUT] Success: %s logged out\n", username);
    save_data_to_file(arena);
  }

  sem_post(&arena->shm_sem);
}

// Handle status request
void handle_status(Message* msg) {
  char username[32];
  strcpy(username, msg->data);

  printf("[STATUS] Request for %s\n", username);

  Message response;
  response.msg_type = msg->client_pid;

  sem_wait(&arena->shm_sem);

  Player* player = find_player(arena, username);

  if (player && player->is_logged_in) {
    strcpy(response.command, RESP_SUCCESS);
    int damage = calculate_damage(player->xp, player->weapon_damage);
    int health = calculate_health(player->xp) + 50;
    int xp_to_next = 100 - (player->xp % 100);
    snprintf(response.data, sizeof(response.data),
             "=== PLAYER STATUS ===\n"
             "Username    : %s\n"
             "Gold        : %d\n"
             "Level       : %d\n"
             "XP          : %d/%d (need %d more)\n"
             "Base Damage : %d\n"
             "Weapon      : %s\n"
             "Weapon DMG  : %d\n"
             "Total Damage: %d\n"
             "Health      : %d\n"
             "====================",
             player->username, player->gold, player->level, player->xp % 100,
             100, xp_to_next, calculate_damage(player->xp, 0),
             weapons[(player->level - 1) % weapon_count].name,
             player->weapon_damage, damage, health);
  } else {
    strcpy(response.command, RESP_FAIL);
    strcpy(response.data, "Player not found or not logged in");
  }

  sem_post(&arena->shm_sem);
  msgsnd(msgid, &response, sizeof(Message) - sizeof(long), 0);
}

// Handle history request
void handle_history(Message* msg) {
  char username[32];
  strcpy(username, msg->data);

  printf("[HISTORY] Request for %s\n", username);

  Message response;
  response.msg_type = msg->client_pid;

  sem_wait(&arena->shm_sem);

  char history_text[2048] = "";
  int found = 0;
  int count = 0;

  // Show last 5 battles (to avoid buffer overflow)
  for (int i = arena->history_count - 1; i >= 0 && count < 5; i--) {
    if (strcmp(arena->histories[i].username, username) == 0) {
      found = 1;
      char entry[512];
      char time_str[64];
      struct tm* tm_info = localtime(&arena->histories[i].battle_time);
      strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);

      snprintf(entry, sizeof(entry), "[%s] VS %s: %s | +%dG +%dXP\n", time_str,
               arena->histories[i].opponent, arena->histories[i].result,
               arena->histories[i].gold_earned, arena->histories[i].xp_earned);
      strcat(history_text, entry);
      count++;
    }
  }

  if (found) {
    strcpy(response.command, RESP_SUCCESS);
    snprintf(response.data, sizeof(response.data),
             "=== BATTLE HISTORY (%d battles) "
             "===\n%s\n==============================",
             count, history_text);
  } else {
    strcpy(response.command, RESP_FAIL);
    strcpy(response.data, "No battle history found");
  }

  sem_post(&arena->shm_sem);
  msgsnd(msgid, &response, sizeof(Message) - sizeof(long), 0);
}

// Handle battle request
void handle_battle(Message* msg) {
  char username[32];
  strcpy(username, msg->data);

  printf("[BATTLE] Request from %s\n", username);

  sem_wait(&arena->match_sem);

  // Check if player is already in queue
  int already_in_queue = 0;
  for (int i = 0; i < arena->match_queue_count; i++) {
    if (strcmp(arena->match_queue[i].username, username) == 0) {
      already_in_queue = 1;
      break;
    }
  }

  if (!already_in_queue) {
    // Check if player is logged in
    Player* player = find_player(arena, username);
    if (!player || !player->is_logged_in) {
      sem_post(&arena->match_sem);
      Message response;
      response.msg_type = msg->client_pid;
      strcpy(response.command, RESP_FAIL);
      strcpy(response.data, "You must be logged in to battle");
      msgsnd(msgid, &response, sizeof(Message) - sizeof(long), 0);
      return;
    }

    // Add to matchmaking queue
    MatchEntry* entry = &arena->match_queue[arena->match_queue_count++];
    strcpy(entry->username, username);
    entry->client_pid = msg->client_pid;
    entry->timestamp = time(NULL);

    printf("[MATCHMAKING] %s added to queue (total: %d)\n", username,
           arena->match_queue_count);

    // If queue has 2 or more players, process matchmaking
    if (arena->match_queue_count >= 2) {
      // Process matchmaking in a separate thread to avoid blocking
      pthread_t match_thread;
      pthread_create(&match_thread, NULL, (void* (*)(void*))process_matchmaking,
                     NULL);
      pthread_detach(match_thread);
    } else {
      // Set timeout for bot match
      TimeoutData* data = malloc(sizeof(TimeoutData));
      strcpy(data->username, username);
      data->client_pid = msg->client_pid;
      data->msgid = msgid;
      data->arena = arena;

      pthread_t timeout_thread;
      pthread_create(&timeout_thread, NULL, fight_bot_timeout, data);
      pthread_detach(timeout_thread);
    }
  }

  sem_post(&arena->match_sem);
}

// Cleanup IPC resources
void cleanup_ipc() {
  printf("\n[Orion] Shutting down...\n");

  // Logout all active users
  if (arena) {
    sem_wait(&arena->shm_sem);
    for (int i = 0; i < arena->player_count; i++) {
      if (arena->players[i].is_logged_in) {
        arena->players[i].is_logged_in = 0;
        printf("[Orion] Logged out %s\n", arena->players[i].username);
      }
    }
    sem_post(&arena->shm_sem);

    save_data_to_file(arena);

    // Detach shared memory
    shmdt(arena);
  }

  // Remove shared memory
  if (shmid >= 0) {
    shmctl(shmid, IPC_RMID, NULL);
  }

  // Remove message queue
  if (msgid >= 0) {
    msgctl(msgid, IPC_RMID, NULL);
  }

  printf("[Orion] IPC resources cleaned up\n");
}

// Signal handler
void signal_handler(int sig) {
  if (sig == SIGINT || sig == SIGTERM) {
    server_running = 0;
    cleanup_ipc();
    exit(0);
  }
}

// Main server function
int main() {
  printf("\n");
  printf("  *********************************\n");
  printf("  *        ORION SERVER           *\n");
  printf("  *     ETERION BATTLE ARENA      *\n");
  printf("  *********************************\n");
  printf("\n");

  srand(time(NULL));

  // Setup signal handlers
  signal(SIGINT, signal_handler);
  signal(SIGTERM, signal_handler);

  // Create shared memory
  shmid = shmget(SHM_KEY, sizeof(SharedArena), IPC_CREAT | 0666);
  if (shmid == -1) {
    perror("shmget");
    return 1;
  }

  arena = (SharedArena*)shmat(shmid, NULL, 0);
  if (arena == (void*)-1) {
    perror("shmat");
    return 1;
  }

  // Initialize shared memory (only once)
  memset(arena, 0, sizeof(SharedArena));
  sem_init(&arena->shm_sem, 1, 1);
  sem_init(&arena->match_sem, 1, 1);
  arena->player_count = 0;
  arena->history_count = 0;
  arena->match_queue_count = 0;

  // Load persistent data
  load_data_from_file(arena);
  printf("[Orion] Loaded %d players, %d battle histories\n",
         arena->player_count, arena->history_count);

  // Create message queue
  msgid = msgget(MSG_KEY, IPC_CREAT | 0666);
  if (msgid == -1) {
    perror("msgget");
    cleanup_ipc();
    return 1;
  }

  printf("[Orion] Server started successfully!\n");
  printf("[Orion] Waiting for connections...\n");
  printf("[Orion] Press Ctrl+C to shutdown\n\n");

  // Main server loop
  while (server_running) {
    Message msg;

    // Receive message (non-blocking)
    ssize_t ret =
        msgrcv(msgid, &msg, sizeof(Message) - sizeof(long), 0, IPC_NOWAIT);

    if (ret != -1) {
      // Process received message
      if (strcmp(msg.command, CMD_REGISTER) == 0) {
        handle_register(&msg);
      } else if (strcmp(msg.command, CMD_LOGIN) == 0) {
        handle_login(&msg);
      } else if (strcmp(msg.command, CMD_LOGOUT) == 0) {
        handle_logout(&msg);
      } else if (strcmp(msg.command, CMD_STATUS) == 0) {
        handle_status(&msg);
      } else if (strcmp(msg.command, CMD_HISTORY) == 0) {
        handle_history(&msg);
      } else if (strcmp(msg.command, CMD_BATTLE) == 0) {
        handle_battle(&msg);
      } else {
        printf("[Orion] Unknown command: %s\n", msg.command);
      }
    }

    // Small delay to prevent CPU hogging
    usleep(100000);
  }

  cleanup_ipc();
  return 0;
}