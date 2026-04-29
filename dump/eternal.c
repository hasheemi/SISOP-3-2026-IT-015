#include <termios.h>

#include "arena.h"

// Global variables
int msgid;
pid_t my_pid;
char current_user[32];
int is_logged_in = 0;

// Function to get password input without echo
void get_password(char* password, int size) {
  struct termios oldt, newt;
  tcgetattr(STDIN_FILENO, &oldt);
  newt = oldt;
  newt.c_lflag &= ~ECHO;
  tcsetattr(STDIN_FILENO, TCSANOW, &newt);

  fgets(password, size, stdin);
  password[strcspn(password, "\n")] = 0;

  tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
}

// Send message to server
int send_message(const char* command, const char* data) {
  Message msg;
  msg.msg_type = 1;  // Server type
  strcpy(msg.command, command);
  strcpy(msg.data, data);
  msg.client_pid = my_pid;

  return msgsnd(msgid, &msg, sizeof(Message) - sizeof(long), 0);
}

// Receive message from server
int receive_message(Message* msg) {
  return msgrcv(msgid, msg, sizeof(Message) - sizeof(long), my_pid, 0);
}

// Register new account
void register_account() {
  char username[32], password[32];

  printf("\n========================================\n");
  printf("         REGISTER NEW ACCOUNT          \n");
  printf("========================================\n");
  printf("Username: ");
  fgets(username, sizeof(username), stdin);
  username[strcspn(username, "\n")] = 0;

  printf("Password: ");
  get_password(password, sizeof(password));
  printf("\n");

  char data[256];
  snprintf(data, sizeof(data), "%s|%s", username, password);

  if (send_message(CMD_REGISTER, data) == -1) {
    printf("[ERROR] Failed to send message\n");
    return;
  }

  Message response;
  if (receive_message(&response) == -1) {
    printf("[ERROR] Failed to receive response\n");
    return;
  }

  if (strcmp(response.command, RESP_SUCCESS) == 0) {
    printf("\n✓ Registration successful! Please login.\n");
  } else if (strcmp(response.command, RESP_USER_EXISTS) == 0) {
    printf("\n✗ Username already exists!\n");
  } else {
    printf("\n✗ Registration failed!\n");
  }
}

// Login to account
void login_account() {
  char username[32], password[32];

  printf("\n========================================\n");
  printf("              LOGIN                     \n");
  printf("========================================\n");
  printf("Username: ");
  fgets(username, sizeof(username), stdin);
  username[strcspn(username, "\n")] = 0;

  printf("Password: ");
  get_password(password, sizeof(password));
  printf("\n");

  char data[256];
  snprintf(data, sizeof(data), "%s|%s", username, password);

  if (send_message(CMD_LOGIN, data) == -1) {
    printf("[ERROR] Failed to send message\n");
    return;
  }

  Message response;
  if (receive_message(&response) == -1) {
    printf("[ERROR] Failed to receive response\n");
    return;
  }

  if (strcmp(response.command, RESP_SUCCESS) == 0) {
    printf("\n✓ Login successful! Welcome, %s!\n", username);
    strcpy(current_user, username);
    is_logged_in = 1;

    // Parse and show player stats from response data
    int gold, level, xp;
    sscanf(response.data, "%d|%d|%d", &gold, &level, &xp);
    printf("\n--- Your Stats ---\n");
    printf("Gold: %d\n", gold);
    printf("Level: %d\n", level);
    printf("XP: %d\n", xp);
    printf("------------------\n");
  } else if (strcmp(response.command, RESP_WRONG_PASS) == 0) {
    printf("\n✗ Wrong password!\n");
  } else if (strcmp(response.command, RESP_ALREADY_LOGGED) == 0) {
    printf("\n✗ Account already logged in elsewhere!\n");
  } else {
    printf("\n✗ Login failed! Username not found.\n");
  }
}

// Logout
void logout() {
  if (!is_logged_in) {
    printf("You are not logged in!\n");
    return;
  }

  send_message(CMD_LOGOUT, current_user);
  is_logged_in = 0;
  memset(current_user, 0, sizeof(current_user));
  printf("✓ Logged out successfully!\n");
}

// View player status
void view_status() {
  if (!is_logged_in) {
    printf("Please login first!\n");
    return;
  }

  send_message(CMD_STATUS, current_user);

  Message response;
  if (receive_message(&response) == -1) {
    printf("[ERROR] Failed to receive response\n");
    return;
  }

  if (strcmp(response.command, RESP_SUCCESS) == 0) {
    printf("\n========================================\n");
    printf("         PLAYER STATUS                 \n");
    printf("========================================\n");
    printf("%s\n", response.data);
    printf("========================================\n");
  } else {
    printf("Failed to get status\n");
  }
}

// View battle history
void view_history() {
  if (!is_logged_in) {
    printf("Please login first!\n");
    return;
  }

  send_message(CMD_HISTORY, current_user);

  Message response;
  if (receive_message(&response) == -1) {
    printf("[ERROR] Failed to receive response\n");
    return;
  }

  if (strcmp(response.command, RESP_SUCCESS) == 0) {
    printf("\n========================================\n");
    printf("         BATTLE HISTORY                \n");
    printf("========================================\n");
    printf("%s\n", response.data);
    printf("========================================\n");
  } else {
    printf("No battle history found.\n");
  }
}

// Battle matchmaking animation
void matchmaking_animation(int seconds) {
  printf("\n[MATCHMAKING] Looking for opponent...\n");
  for (int i = seconds; i > 0; i--) {
    printf("\r[%d seconds remaining] ", i);
    fflush(stdout);
    sleep(1);
  }
  printf("\r[MATCHMAKING COMPLETE]              \n");
}

// Battle simulation
void start_battle() {
  if (!is_logged_in) {
    printf("Please login first!\n");
    return;
  }

  printf("\n========================================\n");
  printf("              BATTLE ARENA              \n");
  printf("========================================\n");

  // Send battle request
  if (send_message(CMD_BATTLE, current_user) == -1) {
    printf("[ERROR] Failed to send battle request\n");
    return;
  }

  // Wait for matchmaking response
  Message response;
  if (receive_message(&response) == -1) {
    printf("[ERROR] Failed to receive matchmaking response\n");
    return;
  }

  if (strcmp(response.command, "MATCH_FOUND") == 0) {
    char opponent[32];
    int is_bot;
    sscanf(response.data, "%[^|]|%d", opponent, &is_bot);

    printf("\n✓ Match found!\n");
    printf("Opponent: %s %s\n", opponent, is_bot ? "(BOT)" : "");

    // Matchmaking animation (35 seconds wait)
    matchmaking_animation(35);

    // Battle simulation
    printf("\n[ BATTLE STARTED! ]\n");
    printf("Fighting against %s...\n\n", opponent);

    // Simulate battle (simple RNG for demo)
    sleep(2);
    int won = rand() % 2;

    printf("\n=== BATTLE RESULT ===\n");
    if (won) {
      printf("🎉 VICTORY! You defeated %s!\n", opponent);
    } else {
      printf("💀 DEFEAT! You were defeated by %s!\n", opponent);
    }

    // Wait for battle result from server
    Message result_msg;
    if (receive_message(&result_msg) == -1) {
      printf("[ERROR] Failed to receive battle result\n");
    } else if (strcmp(result_msg.command, "BATTLE_RESULT") == 0) {
      printf("\n%s\n", result_msg.data);
    }

    printf("\nBattle ended. Press [ENTER] to continue...");
    getchar();
  } else {
    printf("\n✗ Failed to start battle. Please try again.\n");
  }
}

// Main menu (not logged in)
void main_menu() {
  int choice;
  do {
    printf("\n========================================\n");
    printf("        ETERION BATTLE ARENA           \n");
    printf("========================================\n");
    printf("  1. Register\n");
    printf("  2. Login\n");
    printf("  3. Exit\n");
    printf("========================================\n");
    printf("Choice: ");
    scanf("%d", &choice);
    getchar();  // clear buffer

    switch (choice) {
      case 1:
        register_account();
        break;
      case 2:
        login_account();
        break;
      case 3:
        printf("Goodbye!\n");
        break;
      default:
        printf("Invalid choice!\n");
    }
  } while (choice != 3 && !is_logged_in);
}

// Battle menu (after login)
void battle_menu() {
  int choice;
  do {
    printf("\n========================================\n");
    printf("        BATTLE MENU - %s               \n", current_user);
    printf("========================================\n");
    printf("  1. Battle\n");
    printf("  2. View Status\n");
    printf("  3. View History\n");
    printf("  4. Logout\n");
    printf("  5. Exit Game\n");
    printf("========================================\n");
    printf("Choice: ");
    scanf("%d", &choice);
    getchar();

    switch (choice) {
      case 1:
        start_battle();
        break;
      case 2:
        view_status();
        break;
      case 3:
        view_history();
        break;
      case 4:
        logout();
        return;
      case 5:
        logout();
        printf("Thank you for playing!\n");
        exit(0);
      default:
        printf("Invalid choice!\n");
    }
  } while (1);
}

// Signal handler for clean exit
void cleanup(int sig) {
  if (is_logged_in) {
    send_message(CMD_LOGOUT, current_user);
  }
  printf("\n[Eternal] Disconnected from arena.\n");
  exit(0);
}

// Main function
int main() {
  srand(time(NULL));
  my_pid = getpid();

  printf("\n");
  printf("  ⭐  ETERNAL CLIENT  ⭐\n");
  printf("Connecting to Orion server...\n");

  // Connect to message queue
  msgid = get_msg_queue();
  if (msgid == -1) {
    printf("[FATAL] Cannot connect to message queue. Is Orion running?\n");
    return 1;
  }

  printf("✓ Connected to Orion server!\n");

  // Set signal handler
  signal(SIGINT, cleanup);

  // Show main menu
  main_menu();

  // If logged in, show battle menu
  if (is_logged_in) {
    battle_menu();
  }

  return 0;
}