// Engine commands for the macOS build only; the iOS app does not contain them.
//
// "cmd <text>" in the input script (input_script.cpp) queues a command here, which the game's main
// thread runs at the start of its next frame:
//
//   peek <hex> [words]     print guest memory; a leading * follows a pointer first
//   poke <hex> <hex>       store a word
//   hold <hex> <hex>       store a word every frame ("hold off" ends it)
//   unlock                 open both campaigns with all their missions, as the game's own cheat
//                          (sub_82570A00) does; enter the Singleplayer menu after it
//
// Addresses belong to default.xex 0.0.0.2 (title 45410852, media 46B1AEB5).

#include "lotrconquest_pch.h"

#include <cstdio>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {
std::mutex g_lock;
std::vector<std::string> g_commands;
std::vector<std::pair<std::string, uint32_t>> g_held;

bool Readable(uint32_t address) {
  return address % 4 == 0 && ((address >= 0x40000000 && address < 0x80000000) ||
                              (address >= 0x82000000 && address < 0x82D00000) ||
                              (address >= 0xA0000000 && address < 0xFFFF0000));
}

// "82770000", "*82770000+e0" or "**82770000+18+40": each * follows one pointer, after which the
// next offset is added. Returns 0 when a pointer on the way is not one.
uint32_t Resolve(uint8_t* base, const std::string& text) {
  size_t stars = text.find_first_not_of('*');
  if (stars == std::string::npos) return 0;
  std::istringstream parts(text.substr(stars));
  std::string part;
  uint32_t at = 0;
  for (size_t i = 0; std::getline(parts, part, '+'); ++i) {
    if (i > 0 && i <= stars) {
      if (!Readable(at)) return 0;
      at = REX_LOAD_U32(at);
    }
    at += static_cast<uint32_t>(std::strtoul(part.c_str(), nullptr, 16));
  }
  return Readable(at) ? at : 0;
}

void Run(PPCContext& ctx, uint8_t* base, const std::string& text) {
  std::istringstream words(text);
  std::string name;
  words >> name;
  if (name == "peek") {
    std::string where;
    uint32_t count = 16;
    words >> where >> count;
    const uint32_t at = Resolve(base, where);
    if (!at) {
      std::fprintf(stderr, "peek %s: not readable\n", where.c_str());
      return;
    }
    for (uint32_t i = 0; i < count; ++i) {
      if (i % 8 == 0) std::fprintf(stderr, "%speek %08X:", i ? "\n" : "", at + 4 * i);
      std::fprintf(stderr, " %08X", REX_LOAD_U32(at + 4 * i));
    }
    std::fprintf(stderr, "\n");
  } else if (name == "unlock") {
    // The signed-in player's progress record: +124 missions, +126 and +127 campaigns finished,
    // +129 cheat used, +130 unlocked by it.
    if (const uint32_t record = Resolve(base, "**82B0E218+4EC+0")) {
      REX_STORE_U16(record + 124, 6);
      REX_STORE_U8(record + 126, 1);
      REX_STORE_U8(record + 127, 1);
      REX_STORE_U8(record + 129, 1);
      REX_STORE_U8(record + 130, 1);
      std::fprintf(stderr, "unlock: done\n");
    } else {
      std::fprintf(stderr, "unlock: no player yet\n");
    }
  } else if (name == "poke" || name == "hold") {
    std::string where, value;
    words >> where >> value;
    if (where == "off") {
      g_held.clear();
      return;
    }
    const uint32_t word = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 16));
    if (name == "hold") {
      g_held.emplace_back(where, word);
    } else if (const uint32_t at = Resolve(base, where)) {
      REX_STORE_U32(at, word);
    }
  }
}
}  // namespace

void RunEngineCommand(const std::string& text) {
  std::lock_guard lock(g_lock);
  g_commands.push_back(text);
}

// The game's frame: everything its main thread does between two pictures.
REX_EXTERN(__imp__sub_82739020);
REX_HOOK_RAW(sub_82739020) {
  std::vector<std::string> commands;
  {
    std::lock_guard lock(g_lock);
    commands.swap(g_commands);
  }
  for (const std::string& text : commands) Run(ctx, base, text);
  for (const auto& [where, word] : g_held) {
    if (const uint32_t at = Resolve(base, where)) REX_STORE_U32(at, word);
  }
  __imp__sub_82739020(ctx, base);
}
