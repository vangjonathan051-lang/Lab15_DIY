/**********************************************
*  Filename: Client.c
*  Description: TCP voting terminal. Each screen ("window") is a STATE: it
*               shows its own options and returns the next state. Every state
*               can go back to the main menu; the main menu has the exit.
*  Author: Jonathan Vang
*  Course: CPE-2600 Systems Programming, Section [XXX]
*  Date: 12/8/2026
*  Note: gcc -o Client Client.c  
        Or with Makefile: make
*        ./Server
*        ./Client [ip] [port]
***********************************************/
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "Poll.h"

// define some constants
#define SERVER_IP "127.0.0.1"
#define SERVER_PORT 8080
#define INPUT 128

// the states (windows); window 1 is MENU
enum state { MENU, VOTE_NAME, VOTE_PICK, VOTE_CONFIRM, JOIN_NAME, JOIN_CONFIRM, RESULTS, QUIT };

// Global variables for the client program
int sock;                  // connection to the server
char name[INPUT];          // name typed by the voter / new candidate
char list[MAX];            // candidate list from the server ("1: Alice\n2: Bob\n")
int nlist, pick;           // candidates in the list; the number chosen

// Function prototypes for the client program
int client_init(const char *ip, int port);
void request(const char *req, char *reply);
int ask(const char *prompt, char *buf, size_t n);
int askNumber(const char *prompt, int *out);
int askConfirm(const char *yes, const char *no);
int listLine(int number, char *out, size_t n);
enum state menuState(void);
enum state voteNameState(void);
enum state votePickState(void);
enum state voteConfirmState(void);
enum state joinNameState(void);
enum state joinConfirmState(void);
enum state resultsState(void);

int main(int argc, char **argv)
{
  char reply[MAX];
  if (client_init((argc > 1) ? argv[1] : SERVER_IP, (argc > 2) ? atoi(argv[2]) : SERVER_PORT) < 0)
  {
    printf("could not connect to the voting server\n");
    return 1;
  }
  // table of function pointers, one per state: run a window, get the next one
  enum state (*const states[])(void) =
  {
    menuState, voteNameState, votePickState, voteConfirmState,
    joinNameState, joinConfirmState, resultsState
  };
  enum state s = MENU;
  while (s != QUIT) s = states[s]();

  request("EXIT", reply);
  printf("\nGoodbye...\n");
  close(sock);
  return 0;
}

int client_init(const char *ip, int port)
{
  struct sockaddr_in server_addr;
  sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  memset(&server_addr, 0, sizeof(server_addr));
  server_addr.sin_family = AF_INET;
  inet_pton(AF_INET, ip, &server_addr.sin_addr);
  server_addr.sin_port = htons((unsigned short)port);
  return connect(sock, (struct sockaddr *)&server_addr, sizeof(server_addr));
}

// send one request and wait for the reply (both are exactly MAX bytes)
void request(const char *req, char *reply)
{
  char out[MAX];
  memset(out, 0, MAX);
  strncpy(out, req, MAX - 1);
  write(sock, out, MAX);
  if (recv(sock, reply, MAX, MSG_WAITALL) != MAX)
  {
    printf("\nserver closed the connection\n");
    exit(1);
  }
  reply[MAX - 1] = '\0';
}

// print a prompt and read one line; strips the newline. 0 if input ended.
int ask(const char *prompt, char *buf, size_t n)
{
  printf("%s", prompt);
  fflush(stdout);
  if (fgets(buf, (int)n, stdin) == NULL) return 0;
  buf[strcspn(buf, "\r\n")] = '\0';
  return 1;
}

// read a whole number: 1 = ok, 0 = not a number, -1 = input ended
int askNumber(const char *prompt, int *out)
{
  char line[INPUT], *end;
  if (!ask(prompt, line, sizeof(line))) return -1;
  long v = strtol(line, &end, 10);
  if (end == line || *end != '\0') return 0;
  *out = (int)v;
  return 1;
}

// show  1: yes / 2: no / 0: back  and return 1, 2 or 0 (-1 if input ended)
int askConfirm(const char *yes, const char *no)
{
  int n, r;
  do
  {
    printf("1: %s\n2: %s\n0: back to main menu\n\n", yes, no);
    r = askNumber("Enter: ", &n);
    if (r < 0) return -1;
    if (r == 1 && n >= 0 && n <= 2) return n;
    printf("!! Please enter 1, 2 or 0\n\n");
  } while (1);
}

// copy line "number" of list ("2: Bob Martinez") into out
int listLine(int number, char *out, size_t n)
{
  const char *p = list;
  for (int i = 1; *p != '\0'; i++)
  {
    const char *nl = strchr(p, '\n');
    if (i == number)
    {
      snprintf(out, n, "%.*s", (int)(nl - p), p);
      return 0;
    }
    p = nl + 1;
  }
  return -1;
}

// ---- the states: show options, read a choice, RETURN THE NEXT STATE ------

// Window 1: main menu
enum state menuState(void)
{
  int n;
  printf("\nPlease choose an option:\n\n1: vote for candidate\n2: join the race\n");
  printf("3: show results\n4: exit program\n\n");
  int r = askNumber("Enter: ", &n);
  if (r < 0) return QUIT;
  if (r == 1 && n == 1) return VOTE_NAME;
  if (r == 1 && n == 2) return JOIN_NAME;
  if (r == 1 && n == 3) return RESULTS;
  if (r == 1 && n == 4) return QUIT;
  printf("!! Please enter 1, 2, 3 or 4\n");
  return MENU;
}

// vote, step 1: your name (0 = back)
enum state voteNameState(void)
{
  char req[MAX], reply[MAX];
  printf("\nVOTE\n");
  if (!ask("Please enter your name (0 = back to main menu): ", name, sizeof(name))) return QUIT;
  if (strcmp(name, "0") == 0) return MENU;
  snprintf(req, MAX, "LIST|%s", name);
  request(req, reply);
  if (strncmp(reply, "OK|", 3) != 0)            // e.g. "Name has already been entered"
  {
    printf("!! %s\n", strchr(reply, '|') + 1);
    return MENU;
  }
  snprintf(list, MAX, "%s", reply + 3);
  nlist = 0;
  for (const char *p = list; *p != '\0'; p++) nlist += (*p == '\n');
  return VOTE_PICK;
}

// vote, step 2: pick a candidate (0 = back)
enum state votePickState(void)
{
  char line[INPUT];
  int n;
  printf("\n");
  for (int i = 1; i <= nlist; i++)
  {
    listLine(i, line, sizeof(line));
    printf("    %s\n", line);
  }
  printf("\n0: back to main menu\n\n");
  int r = askNumber("Enter Candidate Number: ", &n);
  if (r < 0) return QUIT;
  if (r == 1 && n == 0) return MENU;
  if (r == 1 && n >= 1 && n <= nlist)
  {
    pick = n;
    return VOTE_CONFIRM;
  }
  printf("!! Please pick a number from the list\n");
  return VOTE_PICK;
}

// vote, step 3: are you sure?
enum state voteConfirmState(void)
{
  char chosen[INPUT], req[MAX], reply[MAX];
  listLine(pick, chosen, sizeof(chosen));
  printf("\nYou picked %s\n\n", chosen);
  int c = askConfirm("yes, cast my vote", "no, pick again");
  if (c < 0) return QUIT;
  if (c == 0) return MENU;
  if (c == 2) return VOTE_PICK;
  snprintf(req, MAX, "VOTE|%s|%d", name, pick);
  request(req, reply);
  printf(reply[0] == 'O' ? "\n%s\n" : "\n!! %s\n", strchr(reply, '|') + 1);
  return MENU;
}

// join, step 1: the new candidate's name (0 = back)
enum state joinNameState(void)
{
  printf("\nJOIN THE RACE\n");
  if (!ask("Please enter your Name (0 = back to main menu): ", name, sizeof(name))) return QUIT;
  return (strcmp(name, "0") == 0) ? MENU : JOIN_CONFIRM;
}

// join, step 2: are you sure?
enum state joinConfirmState(void)
{
  char req[MAX], reply[MAX];
  printf("\nJoin the race as \"%s\"?\n\n", name);
  int c = askConfirm("yes, join the race", "no, change the name");
  if (c < 0) return QUIT;
  if (c == 0) return MENU;
  if (c == 2) return JOIN_NAME;
  snprintf(req, MAX, "JOIN|%s", name);
  request(req, reply);
  if (reply[0] == 'O') printf("\nNew Candidate (%s),\n    you are candidate #%s\n", name, reply + 3);
  else printf("\n!! %s\n", strchr(reply, '|') + 1);        // e.g. "You are too late..."
  return MENU;
}

// results: the server rebuilds the graph from the latest votes every time
enum state resultsState(void)
{
  char reply[MAX];
  int n;
  request("RESULTS", reply);
  printf("\nResults:\n%s\n1: refresh results\n0: back to main menu\n\n", reply + 3);
  int r = askNumber("Enter: ", &n);
  if (r < 0) return QUIT;
  if (r == 1 && n == 1) return RESULTS;
  if (r == 1 && n == 0) return MENU;
  printf("!! Please enter 1 or 0\n");
  return RESULTS;
}