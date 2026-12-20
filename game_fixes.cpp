// The Lord of the Rings: Conquest: game-specific host code.
//
// Every address belongs to default.xex 0.0.0.2 (title 45410852, media 46B1AEB5), as pinned in
// disc-manifest.json.

#include "lotrconquest_pch.h"

#include <sched.h>
#include <time.h>

#include <chrono>

// The XDK Direct3D library waits for the GPU (ring buffer space, fences) in loops that call
// sub_8212FC50 with a wait record their callers set up (+0 device, +4 reason, +20 start timebase).
// It pauses with 32 db16cyc instructions, checks for a GPU hang, and returns 1 to keep waiting.
// The pause translates to nothing, so a waiting thread would spin a whole core. A check that says
// "keep waiting" yields during the first millisecond of a wait, so short waits end as soon as the
// GPU catches up, and sleeps 0.1 ms at a time after that.
REX_EXTERN(__imp__sub_8212FC50);
REX_HOOK_RAW(sub_8212FC50) {
  using Clock = std::chrono::steady_clock;
  thread_local u32 wait_record = 0;
  thread_local u32 wait_started_tb = 0;
  thread_local Clock::time_point wait_started;
  const u32 record = ctx.r3.u32;
  __imp__sub_8212FC50(ctx, base);
  if (ctx.r3.u32 == 0) {
    return;
  }
  const u32 started_tb = REX_LOAD_U32(record + 20);
  const auto now = Clock::now();
  if (record != wait_record || started_tb != wait_started_tb) {
    wait_record = record;
    wait_started_tb = started_tb;
    wait_started = now;
  }
  if (now - wait_started < std::chrono::milliseconds(1)) {
    sched_yield();
  } else {
    const timespec pause = {0, 100000};
    nanosleep(&pause, nullptr);
  }
}

// Reads an occlusion query's result. The game's object holds the D3D query at +0, the result at +4
// and its state at +20: 2 asked, 3 something was visible, 4 nothing was. The original calls
// D3DQuery::GetData (sub_82130950) up to 65,536 times in a row while it answers S_FALSE, "not
// ready", and goes on without an answer after that. The main thread does this for every query while
// it draws, so it spent most of a core waiting for the GPU. This version does the same and rests
// between two polls: it yields for the first 0.2 ms, then sleeps 50 us at a time.
REX_EXTERN(__imp__sub_82130950);
REX_HOOK_RAW(sub_82517FD0) {
  using Clock = std::chrono::steady_clock;
  const PPCContext saved = ctx;
  const u32 object = ctx.r3.u32;
  ctx.r1.u64 -= 112;
  REX_STORE_U32(ctx.r1.u32, saved.r1.u32);
  const auto started = Clock::now();
  bool ready = false;
  for (u32 polls = 0;; ++polls) {
    ctx.r3.u64 = REX_LOAD_U32(object);
    ctx.r4.u64 = object + 4;
    ctx.r5.u64 = 16;
    ctx.r6.u64 = 0;
    __imp__sub_82130950(ctx, base);
    if (ctx.r3.u32 == 0) {
      ready = true;
      break;
    }
    const auto waited = Clock::now() - started;
    if (waited > std::chrono::milliseconds(100)) {
      break;
    }
    if (waited < std::chrono::microseconds(200)) {
      sched_yield();
    } else {
      const timespec pause = {0, 50000};
      nanosleep(&pause, nullptr);
    }
  }
  if (ready) {
    REX_STORE_U32(object + 20, REX_LOAD_U32(object + 4) == 0 ? 4 : 3);
  }
  ctx = saved;
}

// On a console with a hard disk the game copies each level's files to the disk's cache partition in
// the background while it plays (sub_8273B698, called from a loading thread about once a
// millisecond). There is no such partition here, and no use for one: the disc image is on flash.
// Two things went wrong:
//
// - sub_8222AD38 is the XDK's XMountUtilityDrive. In the runtime it reports success although nothing
//   was mounted, as the calls below it are stubs. It now answers what a console without a hard disk
//   does, ERROR_DEVICE_NOT_CONNECTED, and the game notes that it has no cache (+520 of the object at
//   0x82C6CF00).
// - The copier does not look at that note. It opened the first file on the disc, failed to create its
//   copy, and did so again about 700 times a second in every level, each time with lines in the log.
//   Without a cache there is nothing to copy.
REX_HOOK_RAW(sub_8222AD38) {
  ctx.r3.u64 = 1167;
}

REX_EXTERN(__imp__sub_8273B698);
REX_HOOK_RAW(sub_8273B698) {
  const u32 cache = REX_LOAD_U32(0x82C6CF00);
  if (cache == 0 || REX_LOAD_U8(cache + 520) == 0) {
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_8273B698(ctx, base);
}
