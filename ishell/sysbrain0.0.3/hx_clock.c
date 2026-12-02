/*
 * hx_clock.c — Monotonic clock for HelloX using SYSCALL_GETCLOCKCOUNTER.
 *
 * Replaces libcurl's Curl_now() which depends on gettimeofday/time(NULL)
 * that may not advance in the HelloX VM environment.
 */
#include "curl_setup.h"
#include "timeval.h"

struct curltime Curl_now(void)
{
  struct curltime now;
  unsigned long high = 0;
  unsigned long low;

  low = GetClockCounter(&high);

  /* Combine high/low into microsecond-ish units.
   * The clock counter runs at CPU frequency.
   * On a modern-ish VM (2 GHz = 2e9 ticks/sec),
   * we approximate as: ticks / 2000 = microseconds
   * Gives ~500us resolution (good enough for timeout purposes). */
  {
    unsigned long long ticks = ((unsigned long long)high << 32) | low;
    unsigned long long usecs = ticks / 2000ULL; /* approx: 2GHz → 2000 ticks/µs */
    now.tv_sec  = (time_t)(usecs / 1000000ULL);
    now.tv_usec = (int)(usecs % 1000000ULL);
  }

  return now;
}
