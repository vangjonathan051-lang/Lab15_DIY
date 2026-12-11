/**********************************************
*  Filename: Poll.c
*  Description: Poll data and vote math. See Poll.h.
*  Author: Jonathan Vang
*  Course: CPE-2600 Systems Programming, Section [XXX]
*  Date: 12/8/2026
***********************************************/
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "Poll.h"
 
#define BAR_WIDTH 20        // a full bar (100%) is 20 '#'
 
static struct candidate cand[MAX_CANDIDATES];
static int ncand = 0;           // number of candidates
static char **voters = NULL;            // heap array of heap strings (names that voted)
static int nvoters = 0;
 static int capvoters = 0;   // number of voters and capacity of the voters array
static pthread_mutex_t pollLock = PTHREAD_MUTEX_INITIALIZER;   // protects all of the above
 
// ---- helpers: the caller already holds pollLock -------------------------
static int total(void)
{
  int t = 0;
  for (int i = 0; i < ncand; i++) t += cand[i].votes;
  return t;
}
 
static int percent(int votes, int all)
{
  return (all > 0) ? (votes * 100 + all / 2) / all : 0;      // rounded
}
 
static int used(const char *name)       // has this name voted? (ignores case)
{
  for (int i = 0; i < nvoters; i++)
  {
    if (strcasecmp(voters[i], name) == 0) return 1;
  }
  return 0;
}
 
static int rememberVoter(const char *name)   // grow the array as needed (realloc)
{
  if (nvoters == capvoters)
  {
    int ncap = (capvoters == 0) ? 16 : capvoters * 2;
    char **tmp = realloc(voters, (size_t)ncap * sizeof(*voters));
    if (tmp == NULL) return -1;
    voters = tmp;
    capvoters = ncap;
  }
  voters[nvoters] = strdup(name);
  return (voters[nvoters++] == NULL) ? -1 : 0;
}
 
// ---- names, candidates, votes ------------------------------------------
int validName(const char *name)
{
  size_t n = strlen(name);
  if (n == 0 || n >= NAME_LEN) return 0;
  if (isspace((unsigned char)name[0]) || isspace((unsigned char)name[n - 1])) return 0;
  for (const char *p = name; *p; p++)
  {
    if (!isprint((unsigned char)*p) || *p == '|') return 0;
  }
  return 1;
}
 
poll_status_t addCandidate(const char *name, int *id)
{
  if (!validName(name)) return POLL_BADNAME;
  pthread_mutex_lock(&pollLock);
  poll_status_t st = POLL_OK;
  if (ncand >= MAX_CANDIDATES) st = POLL_FULL;
  for (int i = 0; i < ncand && st == POLL_OK; i++)
  {
    if (strcasecmp(cand[i].name, name) == 0) st = POLL_EXISTS;
  }
  if (st == POLL_OK)
  {
    cand[ncand].id = ncand + 1;
    snprintf(cand[ncand].name, NAME_LEN, "%s", name);
    cand[ncand].votes = 0;
    *id = ++ncand;
  }
  pthread_mutex_unlock(&pollLock);
  return st;
}
 
int vote(int candidateNumber)           // raw vote: one more for this candidate
{
  int rc = -1;
  pthread_mutex_lock(&pollLock);
  if (candidateNumber >= 1 && candidateNumber <= ncand)
  {
    cand[candidateNumber - 1].votes += 1;
    rc = 0;
  }
  pthread_mutex_unlock(&pollLock);
  return rc;
}
 
// check the name AND count the vote under ONE lock, so two terminals using
// the same name at the same moment cannot both succeed
poll_status_t castVote(const char *voter, int candidateNumber)
{
  if (!validName(voter)) return POLL_BADNAME;
  pthread_mutex_lock(&pollLock);
  poll_status_t st = POLL_OK;
  if (candidateNumber < 1 || candidateNumber > ncand) st = POLL_BADID;
  else if (used(voter)) st = POLL_DUPLICATE;
  else if (rememberVoter(voter) < 0) st = POLL_FULL;     // out of memory
  else cand[candidateNumber - 1].votes += 1;
  pthread_mutex_unlock(&pollLock);
  return st;
}
 
int hasVoted(const char *voter)
{
  pthread_mutex_lock(&pollLock);
  int u = used(voter);
  pthread_mutex_unlock(&pollLock);
  return u;
}
 
int percentVotes(int votes)
{
  pthread_mutex_lock(&pollLock);
  int p = percent(votes, total());
  pthread_mutex_unlock(&pollLock);
  return p;
}
 
// ---- text for the screens -----------------------------------------------
int candidateCount(void)
{
  pthread_mutex_lock(&pollLock);
  int n = ncand;
  pthread_mutex_unlock(&pollLock);
  return n;
}
 
int candidateName(int id, char *buf, size_t n)
{
  int rc = -1;
  pthread_mutex_lock(&pollLock);
  if (id >= 1 && id <= ncand)
  {
    snprintf(buf, n, "%s", cand[id - 1].name);
    rc = 0;
  }
  pthread_mutex_unlock(&pollLock);
  return rc;
}
 
int candidateList(char *buf, size_t n)
{
  int off = 0;
  buf[0] = '\0';
  pthread_mutex_lock(&pollLock);
  for (int i = 0; i < ncand && off < (int)n; i++)
  {
    off += snprintf(buf + off, n - (size_t)off, "%d: %s\n", cand[i].id, cand[i].name);
  }
  pthread_mutex_unlock(&pollLock);
  return off;
}
 
// the graph is rebuilt from the current numbers every time it is asked for,
// so it always includes the latest vote and the latest new candidate
int PollResults(char *buf, size_t n)
{
  int off = 0;
  buf[0] = '\0';
  pthread_mutex_lock(&pollLock);
  int all = total();
  for (int i = 0; i < ncand && off < (int)n; i++)
  {
    int p = percent(cand[i].votes, all);
    int bar = p / (100 / BAR_WIDTH);
    if (cand[i].votes > 0 && bar == 0){

     bar = 1;            // always show one #
    }
    char bars[BAR_WIDTH + 1];
    memset(bars, '#', (size_t)bar);
    bars[bar] = '\0';
    off += snprintf(buf + off, n - (size_t)off, "#%-2d %-22.22s: %-*s %3d%%\n",
                    cand[i].id, cand[i].name, BAR_WIDTH, bars, p);
  }
  if (off < (int)n) off += snprintf(buf + off, n - (size_t)off, "\nTotal voters: %d\n", all);
  pthread_mutex_unlock(&pollLock);
  return off;
}
 
// ---- file: "C <id> <votes> <name>" and "V <voter>" lines ----------------
int pollSave(const char *path)
{
  pthread_mutex_lock(&pollLock);
  FILE *f = fopen(path, "w");
  if (f != NULL)
  {
    for (int i = 0; i < ncand; i++) fprintf(f, "C %d %d %s\n", cand[i].id, cand[i].votes, cand[i].name);
    for (int i = 0; i < nvoters; i++) fprintf(f, "V %s\n", voters[i]);
    fclose(f);
  }
  pthread_mutex_unlock(&pollLock);
  return (f == NULL) ? -1 : 0;
}
 
int pollLoad(const char *path)
{
  FILE *f = fopen(path, "r");
  char line[256], name[NAME_LEN];
  int id, votes;
  if (f == NULL) return -1;
  pthread_mutex_lock(&pollLock);
  while (fgets(line, sizeof(line), f) != NULL)
  {
    if (sscanf(line, "C %d %d %31[^\n]", &id, &votes, name) == 3 && ncand < MAX_CANDIDATES)
    {
      cand[ncand].id = ncand + 1;
      snprintf(cand[ncand].name, NAME_LEN, "%s", name);
      cand[ncand++].votes = votes;
    }
    else if (sscanf(line, "V %31[^\n]", name) == 1) rememberVoter(name);
  }
  int n = ncand;
  pthread_mutex_unlock(&pollLock);
  fclose(f);
  return n;
}
