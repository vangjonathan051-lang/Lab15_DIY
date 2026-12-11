# Lab15_DIY
Lab 15 – TCP Voting Machine

Author: Jonathan Vang
Course: CPE-2600 Systems Programming
Assignment: Lab 15 Final Project

Purpose

A voting machine that collects votes from several terminals at once over TCP. One terminal runs the Server; each voter runs a Client (same laptop or another machine). A voter can vote for a candidate (one vote per name), join the race as a new candidate (maximum 10), or show results as a percentage bar graph with the total number of voters at the bottom.

The results are rebuilt from the current numbers every time they are shown, so the graph always includes the latest vote and the latest new candidate. The server console shows only the date, who voted for whom, and new candidates; the same lines are appended to transaction_log.txt.

Build and run
make            # builds Server and Client (no warnings)
make test       # end-to-end test with 12 simultaneous terminals
make clean
./Server [port]            # terminal 1 (default port 8080)
./Client [ip] [port]       # terminal 2, 3, 4 ...  (default 127.0.0.1 8080)

The race starts empty (or as saved in poll.txt from the last run), so the first people use 2: join the race to become candidates.

Client screens (a state machine)

Each "window" is a state. A state shows its own options, reads one choice and moves to the next state. Every state has a way back to Window 1 (the main menu), and Window 1 has the exit that ends the program.

 Window 1  ──1──► VOTE: name ──► VOTE: pick ──► VOTE: confirm ──┐  (1 = cast the vote)
  main     ──2──► JOIN: name ──► JOIN: confirm ─────────────────┤  (1 = join)
  menu     ──3──► RESULTS (1 = refresh) ────────────────────────┤
           ──4──► exit program        every state: 0 = back ◄───┘

Window 1 – main menu

Please choose an option:

1: vote for candidate
2: join the race
3: show results
4: exit program

Enter:

Vote (3 states). A name that already voted gets !! Name has already been entered and returns to Window 1.

VOTE
Please enter your name (0 = back to main menu): Joe Shmo

    1: Alice Johnson
    2: Bob Martinez
    3: Carol Nguyen

0: back to main menu

Enter Candidate Number: 2

You picked 2: Bob Martinez

1: yes, cast my vote
2: no, pick again
0: back to main menu

Enter: 1

Thank you for voting.

Join the race (2 states). With 10 candidates: !! You are too late for entry, try again next year.

JOIN THE RACE
Please enter your Name (0 = back to main menu): Jack Is Backy

Join the race as "Jack Is Backy"?

1: yes, join the race
2: no, change the name
0: back to main menu

Enter: 1

New Candidate (Jack Is Backy),
    you are candidate #4

Results

Results:
#1  Alice Johnson         : ##########            50%
#2  Bob Martinez          : ##########            50%
#3  Carol Nguyen          :                        0%
#4  Dave Dunn             :                        0%

Total voters: 2

1: refresh results
0: back to main menu

Exit (option 4 on Window 1; end of input also exits): Goodbye...

(Typing 0 as a name means "back", so a name that is just 0 cannot be used.)

Server output
Voting server ready (3 candidates)
Tue Dec 08 23:36:14 2026 | NEW CANDIDATE: Jack Is Backy (id 4)
Tue Dec 08 23:36:20 2026 | Joe Shmo voted for Candidate #2 (Bob Martinez)

Rejected attempts (used names, bad numbers) are never printed.

Course topics used

Topics from the course schedule that this project uses, with where and why.

C syntax, types, functions; building programs. The program is split over several files. Poll.h declares the poll functions, Poll.c defines them, and Server.c / Client.c include the header. An enum gives readable result codes instead of magic numbers:

c
typedef enum { POLL_OK, POLL_DUPLICATE, POLL_BADID, POLL_FULL, POLL_EXISTS, POLL_BADNAME } poll_status_t;
poll_status_t castVote(const char *voter, int candidateNumber);

Makefiles. A target lists its dependencies and the command that rebuilds it; only out-of-date files are rebuilt. One pattern rule compiles every .c ($< is the source, $@ the target):

make
Server: Server.o Poll.o
	$(CC) $(CFLAGS) -o $@ $^ -pthread
%.o: %.c Poll.h
	$(CC) $(CFLAGS) -c $< -o $@

Pointers, arrays, strings. A request like VOTE|Joe Shmo|2 is split in place by overwriting the | with '\0', so one buffer becomes several strings (Server.c: handle_request):

c
char *arg = strchr(req, '|');          // pointer to the first '|'
if (arg != NULL) *arg++ = '\0';        // req = "VOTE", arg = "Joe Shmo|2"

snprintf builds strings safely (it never writes past the buffer), strcasecmp compares names ignoring case, and char cand[...]-style arrays hold the data.

Formatted IO. Format strings control width and alignment. One line of the bar graph (Poll.c: PollResults):

c
"#%-2d %-22.22s: %-*s %3d%%\n"   // id, name (padded AND cut to 22), bar (width 20), percent, '%'

sscanf reads values back from text; pollLoad reads C 2 5 Bob Martinez with "C %d %d %31[^\n]" (%31[^\n] = up to 31 characters that are not a newline, so names with spaces work).

Structures. struct candidate { int id; char name[NAME_LEN]; int votes; } groups one candidate's data; the poll is an array of them.

Dynamic memory. The list of names that have voted grows as people vote, so it lives on the heap and doubles when full (Poll.c: rememberVoter):

c
char **tmp = realloc(voters, (size_t)ncap * sizeof(*voters));
if (tmp == NULL) return -1;            // keep the old array if realloc fails
voters = tmp;
voters[nvoters] = strdup(name);        // heap copy of the name

Server.c also mallocs the small block handed to each client thread, which the thread frees.

Function pointers. Each client window is a function that returns the next state, and a table of function pointers runs the whole program (Client.c: main):

c
enum state { MENU, VOTE_NAME, VOTE_PICK, VOTE_CONFIRM, JOIN_NAME, JOIN_CONFIRM, RESULTS, QUIT };
enum state (*const states[])(void) = { menuState, voteNameState, votePickState, voteConfirmState,
                                       joinNameState, joinConfirmState, resultsState };
enum state s = MENU;
while (s != QUIT) s = states[s]();     // run the current window, get the next one

Adding a screen = one enum value, one function, one table entry.

File IO. pollSave writes the poll to poll.txt after every change and pollLoad reads it when the server starts, so a restart keeps all candidates, votes and used names. announce() appends each event to transaction_log.txt with fopen(..., "a") / fprintf.

Systems programming: sockets and system calls. The server does socket → bind → listen → accept; the client does socket → connect. Every message is exactly MAX (1024) bytes, sent with write and received with recv(..., MSG_WAITALL), so both sides always know where a message ends (Server.c: client_thread):

c
while (recv(csock, req, MAX, MSG_WAITALL) == MAX)   // wait for a full MAX bytes
{
  int done = handle_request(req, reply);
  write(csock, reply, MAX);                         // write back to client
  if (done) break;
}

Threads, mutex, deadlocks. accept() returns a new socket for each terminal and the server starts one thread for it, so many people can vote at once. They all share one poll, so every poll function takes a mutex. This is why two terminals typing the same name at the same instant cannot both be counted: castVote checks the name and records the vote under one lock (Poll.c):

c
pthread_mutex_lock(&pollLock);
if (candidateNumber < 1 || candidateNumber > ncand) st = POLL_BADID;
else if (used(voter)) st = POLL_DUPLICATE;
else if (rememberVoter(voter) < 0) st = POLL_FULL;
else cand[candidateNumber - 1].votes += 1;
pthread_mutex_unlock(&pollLock);

Deadlock is avoided by never holding one lock while taking another: the poll lock is released before announce() takes the console/log lock, and the helpers that assume the lock is held (total, used, percent) never lock again themselves.

Signals. Ctrl-C (SIGINT) runs a handler that only sets a flag; because the handler is installed without SA_RESTART, the blocked accept() returns and the loop ends, so the poll is saved and the server exits cleanly. SIGPIPE is ignored so a terminal that disappears cannot kill the server.

Git and GitHub. Suggested commands (all work on main):

git init
git add Poll.h Poll.c Server.c Client.c Makefile .gitignore README.md tests
git commit -m "Voting machine: poll library, server, client, tests"
git remote add origin https://github.com/<you>/Lab15.git
git branch -M main
git push -u origin main

Then add turney@msoe.edu as a collaborator on GitHub and paste the repo link in the Canvas comment. .gitignore keeps *.o, Server, Client, poll.txt and the log out of the repository.

Not used on purpose: pipes, shared memory, message queues, semaphores, timers and libraries — the voting machine does not need them.

Files
File	Purpose
Poll.h, Poll.c	Vote math: candidates, vote(), percentVotes(), graph with total voters, save/load
Server.c	TCP server, a thread per terminal, console + log output
Client.c	The voting terminal (state machine)
Makefile	Builds Server and Client; make test, make clean
tests/run_tests.sh	End-to-end test

There are no input files: the race starts empty (or from poll.txt).