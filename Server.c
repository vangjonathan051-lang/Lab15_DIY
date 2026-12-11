/**********************************************
*  Filename: Server.c
*  Description: TCP voting server. One thread per terminal. The console shows
*               ONLY the date, who voted for whom, and new candidates.
*  Author: Jonathan Vang
*  Course: CPE-2600 Systems Programming, Section [XXX]
*  Date: 12/8/2026
*  Note: gcc -o Server Server.c Poll.c -pthread  
*        Or with Makefile: make
*        ./Server [port]
*        ./Client [ip] [port]
***********************************************/
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "Poll.h"

// define some constants
#define SERVER_PORT 8080
#define STATE_FILE "poll.txt"                 // saved poll (loaded at start)
#define LOG_FILE "transaction_log.txt"

// Global variables for the server program
int mysock;
volatile sig_atomic_t g_stop = 0;             // set by Ctrl-C
pthread_mutex_t outLock = PTHREAD_MUTEX_INITIALIZER;   // one thread prints/logs at a time

// Function prototypes for the server program
int server_init(int port);
void announce(const char *fmt, ...);
const char *message(poll_status_t st);
int handle_request(char *req, char *reply);
void *client_thread(void *arg);

void on_stop(int sig)
{
  (void)sig;
  g_stop = 1;
}

// Main function for the server program
int main(int argc, char **argv)
{
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_stop;                    // no SA_RESTART: accept() returns on Ctrl-C
  sigaction(SIGINT, &sa, NULL);
  sigaction(SIGTERM, &sa, NULL);
  signal(SIGPIPE, SIG_IGN);                   // a client that vanished must not kill us

  setvbuf(stdout, NULL, _IOLBF, 0);           // show each line at once, even if redirected
  pollLoad(STATE_FILE);
  server_init((argc > 1) ? atoi(argv[1]) : SERVER_PORT);
  printf("Voting server ready (%d candidates)\n", candidateCount());

  while (!g_stop)                             // loops while accepting terminals
  {
    int csock = accept(mysock, NULL, NULL);
    if (csock < 0) continue;
    int *arg = malloc(sizeof(int));           // handed to the thread, which frees it
    pthread_t tid;
    *arg = csock;
    pthread_create(&tid, NULL, client_thread, arg);
    pthread_detach(tid);                      // thread cleans up after itself
  }
  close(mysock);
  pollSave(STATE_FILE);
  printf("Server shutting down. Poll saved to %s\n", STATE_FILE);
  return 0;
}

// Initialize the server socket and set it up for listening
int server_init(int port)
{
  struct sockaddr_in server_addr;
  int opt = 1;
  mysock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (mysock < 0)
  {
    printf("socket call failed\n");
    exit(1);
  }
  setsockopt(mysock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)); // allow quick restart
  memset(&server_addr, 0, sizeof(server_addr));
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
  server_addr.sin_port = htons((unsigned short)port);
  if (bind(mysock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
  {
    printf("bind failed\n");
    exit(1);
  }
  listen(mysock, 5);                          // queue length of 5
  return 0;
}

// print "<date> | <text>" on the console and append it to the log file
void announce(const char *fmt, ...)
{
  char text[200], when[40];
  time_t now = time(NULL);
  struct tm tmv;
  va_list ap;

  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  localtime_r(&now, &tmv);                    // thread-safe version of localtime
  strftime(when, sizeof(when), "%a %b %d %H:%M:%S %Y", &tmv);

  pthread_mutex_lock(&outLock);
  printf("%s | %s\n", when, text);
  FILE *f = fopen(LOG_FILE, "a");
  if (f != NULL)
  {
    fprintf(f, "%s | %s\n", when, text);
    fclose(f);
  }
  pthread_mutex_unlock(&outLock);
}

const char *message(poll_status_t st)
{
  switch (st)
  {
    case POLL_DUPLICATE: return "Name has already been entered";
    case POLL_BADID:     return "That candidate number is not on the ballot";
    case POLL_FULL:      return "You are too late for entry, try again next year";
    case POLL_EXISTS:    return "That name is already in the race";
    case POLL_BADNAME:   return "Invalid name (1-31 characters, no '|')";
    default:             return "Error";
  }
}

// request is "<COMMAND>|<args>"; the reply starts with OK| or ERR|.
// returns 1 if the client is leaving
int handle_request(char *req, char *reply)
{
  char *arg = strchr(req, '|');
  if (arg != NULL) *arg++ = '\0';
  else arg = "";

  if (strcmp(req, "LIST") == 0)               // LIST|<name>: may this name vote?
  {
    if (!validName(arg)) snprintf(reply, MAX, "ERR|%s", message(POLL_BADNAME));
    else if (hasVoted(arg)) snprintf(reply, MAX, "ERR|%s", message(POLL_DUPLICATE));
    else if (candidateCount() == 0) snprintf(reply, MAX, "ERR|There are no candidates yet - join the race first");
    else
    {
      strcpy(reply, "OK|");
      candidateList(reply + 3, MAX - 3);
    }
  }
  else if (strcmp(req, "VOTE") == 0)          // VOTE|<name>|<candidate number>
  {
    char *num = strchr(arg, '|'), cname[NAME_LEN];
    if (num == NULL)
    {
      snprintf(reply, MAX, "ERR|malformed request");
      return 0;
    }
    *num++ = '\0';
    int id = atoi(num);
    poll_status_t st = castVote(arg, id);
    if (st == POLL_OK)
    {
      candidateName(id, cname, sizeof(cname));
      announce("%s voted for Candidate #%d (%s)", arg, id, cname);
      pollSave(STATE_FILE);
      snprintf(reply, MAX, "OK|Thank you for voting.");
    }
    else snprintf(reply, MAX, "ERR|%s", message(st));
  }
  else if (strcmp(req, "JOIN") == 0)          // JOIN|<name>
  {
    int id = 0;
    poll_status_t st = addCandidate(arg, &id);
    if (st == POLL_OK)
    {
      announce("NEW CANDIDATE: %s (id %d)", arg, id);
      pollSave(STATE_FILE);
      snprintf(reply, MAX, "OK|%d", id);
    }
    else snprintf(reply, MAX, "ERR|%s", message(st));
  }
  else if (strcmp(req, "RESULTS") == 0)       // current graph + total voters
  {
    strcpy(reply, "OK|");
    PollResults(reply + 3, MAX - 3);
  }
  else if (strcmp(req, "EXIT") == 0)
  {
    snprintf(reply, MAX, "OK|Goodbye");
    return 1;
  }
  else snprintf(reply, MAX, "ERR|Unknown command");
  return 0;
}

// one thread per connected terminal
void *client_thread(void *arg)
{
  int csock = *(int *)arg;
  char req[MAX], reply[MAX];
  free(arg);
  while (recv(csock, req, MAX, MSG_WAITALL) == MAX)   // wait for a full MAX bytes
  {
    req[MAX - 1] = '\0';                           // make sure it is a string
    memset(reply, 0, MAX);
    int done = handle_request(req, reply);
    write(csock, reply, MAX);                         // write back to client
    if (done) break;
  }
  close(csock);
  return NULL;
}
