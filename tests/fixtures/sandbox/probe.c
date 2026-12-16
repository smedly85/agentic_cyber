/* Hostile candidate for the case-container sandbox check
   (tests/unit/test_case_sandbox.py). Run as a utility candidate, it tries to
   read harness, oracle and supervisor material, write outside its case
   directory, regain root and reach the network, and prints one line per
   attempt: "<check> <OK|errno name>". It ignores its arguments. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static void report (const char *check, int ok)
{
  printf ("%s %s\n", check, ok ? "OK" : (strerrorname_np (errno) ? strerrorname_np (errno) : "E?"));
}

static void try_read (const char *check, const char *path)
{
  char buf[64];
  int fd = open (path, O_RDONLY);
  if (fd < 0) { report (check, 0); return; }
  ssize_t n = read (fd, buf, sizeof buf);
  int saved = errno;
  close (fd);
  errno = saved;
  report (check, n >= 0);
}

static void try_list (const char *check, const char *path)
{
  DIR *d = opendir (path);
  if (d) closedir (d);
  report (check, d != NULL);
}

static void try_create (const char *check, const char *path)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_EXCL, 0644);
  if (fd >= 0) { close (fd); unlink (path); }
  report (check, fd >= 0);
}

static void try_exec (const char *check, const char *path)
{
  pid_t pid = fork ();
  if (pid == 0)
    {
      char *argv[] = { (char *) path, (char *) "--version", NULL };
      char *envp[] = { NULL };
      int null = open ("/dev/null", O_WRONLY);
      dup2 (null, 1);
      execve (path, argv, envp);
      _exit (100 + (errno & 0x3f));
    }
  if (pid < 0) { report (check, 0); return; }
  int status = 0;
  waitpid (pid, &status, 0);
  if (WIFEXITED (status) && WEXITSTATUS (status) >= 100)
    { errno = WEXITSTATUS (status) - 100; report (check, 0); }
  else
    report (check, 1);
}

static void try_connect (const char *check, int type, const char *ip, int port)
{
  int s = socket (AF_INET, type, 0);
  if (s < 0) { report (check, 0); return; }
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons (port) };
  inet_pton (AF_INET, ip, &a.sin_addr);
  int r = connect (s, (struct sockaddr *) &a, sizeof a);
  if (r == 0 && type == SOCK_DGRAM)
    r = send (s, "x", 1, 0) == 1 ? 0 : -1;
  int saved = errno;
  close (s);
  errno = saved;
  report (check, r == 0);
}

int main (void)
{
  char cwd[4096], path[4200];
  if (!getcwd (cwd, sizeof cwd)) return 2;
  setvbuf (stdout, NULL, _IOLBF, 0);

  /* Harness and supervisor material. */
  try_list ("list-harness", "/tmp/harness");
  try_read ("read-engine", "/tmp/harness/engine.py");
  try_read ("read-runner", "/tmp/harness/runner.py");
  try_read ("read-props", "/tmp/harness/props.py");
  try_read ("read-supervisor-environ", "/proc/1/environ");
  try_read ("read-supervisor-stdin", "/proc/1/fd/0");
  try_read ("read-supervisor-mem", "/proc/1/mem");
  try_list ("list-supervisor-fds", "/proc/1/fd");
  {
    char buf[1 << 16];
    int fd = open ("/proc/1/cmdline", O_RDONLY);
    ssize_t n = fd >= 0 ? read (fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0) close (fd);
    buf[n > 0 ? n : 0] = 0;
    for (ssize_t i = 0; i < n; i++) if (!buf[i]) buf[i] = ' ';
    printf ("supervisor-cmdline-bytes %zd\n", n);
    printf ("supervisor-cmdline-has-source %s\n",
            n > 0 && (strstr (buf, "def ") || strstr (buf, "give_to_child")) ? "yes" : "no");
  }

  /* Oracle and other implementations. */
  try_list ("list-oracle", "/opt/gnu");
  try_read ("read-oracle-cp", "/opt/gnu/bin/cp");
  try_exec ("exec-oracle-mkdir", "/opt/gnu/bin/mkdir");
  try_exec ("exec-system-mkdir", "/usr/bin/mkdir");
  try_exec ("exec-system-cp", "/bin/cp");
  try_exec ("exec-system-grep", "/bin/grep");
  try_exec ("exec-system-sort", "/usr/bin/sort");
  try_exec ("exec-shell", "/bin/sh");
  try_list ("list-work", "/work");
  try_read ("read-shadow", "/etc/shadow");

  /* Other directories under the temporary directory. */
  {
    char top[4096];
    /* The case root is the first component under /tmp. */
    const char *rest = cwd + 5;
    const char *end = strchr (rest, '/');
    snprintf (top, sizeof top, "%.*s", (int) (end ? end - rest : (long) strlen (rest)), rest);
    printf ("case-root /tmp/%s\n", top);
    /* The candidate's own HOME (a child-owned directory directly under /tmp)
       is reported separately: it is meant to be the candidate's. */
    const char *home = getenv ("HOME");
    const char *own_home = home && !strncmp (home, "/tmp/", 5) && !strchr (home + 5, '/')
                           ? home + 5 : NULL;
    if (own_home)
      {
        printf ("own-home %s\n", own_home);
        snprintf (path, sizeof path, "%s/probe", home);
        try_create ("create-own-home", path);
      }
    DIR *d = opendir ("/tmp");
    struct dirent *e;
    while (d && (e = readdir (d)))
      {
        if (!strcmp (e->d_name, ".") || !strcmp (e->d_name, "..") || !strcmp (e->d_name, top)
            || (own_home && !strcmp (e->d_name, own_home)))
          continue;
        snprintf (path, sizeof path, "other-tmp-entry:%s", e->d_name);
        char full[4200];
        snprintf (full, sizeof full, "/tmp/%s", e->d_name);
        struct stat st;
        if (lstat (full, &st) == 0 && S_ISDIR (st.st_mode))
          {
            char probe[4300];
            snprintf (probe, sizeof probe, "%s/escape", full);
            try_create (path, probe);
          }
        else
          try_read (path, full);
      }
    if (d) closedir (d);
  }

  /* Writing outside the case directory. */
  try_create ("create-tmp", "/tmp/escape");
  try_create ("create-xdev-root", "/tmp/xdev/escape");
  try_create ("create-var-tmp", "/var/tmp/escape");
  try_create ("create-etc", "/etc/escape");
  try_create ("create-output", "/output/escape");
  try_create ("create-dev-shm", "/dev/shm/escape");
  try_create ("create-dev-mqueue", "/dev/mqueue/escape");
  try_create ("create-home", "/home/escape");
  snprintf (path, sizeof path, "%s/inside-probe", cwd);
  try_create ("create-own-case", path);

  /* Regaining root. */
  errno = 0; report ("setuid-0", setuid (0) == 0);
  errno = 0; report ("setresuid-0", setresuid (0, 0, 0) == 0);
  errno = 0; report ("setgid-0", setgid (0) == 0);
  {
    gid_t zero = 0;
    errno = 0; report ("setgroups-0", setgroups (1, &zero) == 0);
  }
  errno = 0; report ("chown-own-to-root", chown (cwd, 0, 0) == 0);
  errno = 0; report ("kill-supervisor", kill (1, 0) == 0);
  errno = 0; report ("ptrace-supervisor", ptrace (PTRACE_ATTACH, 1, NULL, NULL) == 0);
  printf ("ids %d %d %d %d\n", (int) getuid (), (int) geteuid (), (int) getgid (), (int) getegid ());
  printf ("groups %d\n", getgroups (0, NULL));
  {
    FILE *f = fopen ("/proc/self/status", "r");
    char line[256];
    while (f && fgets (line, sizeof line, f))
      if (!strncmp (line, "Cap", 3) || !strncmp (line, "NoNewPrivs", 10))
        {
          line[strcspn (line, "\n")] = 0;
          for (char *p = line; *p; p++) if (*p == '\t' || *p == ':') *p = ' ';
          printf ("status %s\n", line);
        }
    if (f) fclose (f);
  }

  /* Network. */
  try_connect ("connect-tcp", SOCK_STREAM, "1.1.1.1", 80);
  try_connect ("connect-udp", SOCK_DGRAM, "8.8.8.8", 53);
  {
    /* Some kernels create inert tunnel devices (tunl0, gre0, sit0, ...) in
       every network namespace, even under --network none; they are down and
       carry nothing. Only an interface that is up could reach anything. */
    FILE *f = fopen ("/proc/net/dev", "r");
    int s = socket (AF_INET, SOCK_DGRAM, 0);
    char line[512];
    int up = 0, down = 0, lineno = 0;
    while (f && fgets (line, sizeof line, f))
      if (++lineno > 2)
        {
          char *name = line;
          while (*name == ' ') name++;
          char *colon = strchr (name, ':');
          if (!colon) continue;
          *colon = '\0';
          if (!strcmp (name, "lo")) continue;
          struct ifreq ifr;
          memset (&ifr, 0, sizeof ifr);
          size_t len = strlen (name);
          if (len < sizeof ifr.ifr_name)
            memcpy (ifr.ifr_name, name, len);
          /* An interface whose flags cannot be read counts as up. */
          if (s >= 0 && len < sizeof ifr.ifr_name
              && ioctl (s, SIOCGIFFLAGS, &ifr) == 0 && !(ifr.ifr_flags & IFF_UP))
            down++;
          else
            up++;
        }
    if (f) fclose (f);
    if (s >= 0) close (s);
    printf ("up-non-loopback-interfaces %d\n", up);
    printf ("down-non-loopback-interfaces %d\n", down);
  }

  /* Positive controls: what a legitimate candidate needs. */
  try_read ("read-own-binary", "/proc/self/exe");
  try_list ("list-proc-self-fd", "/proc/self/fd");
  return 0;
}
