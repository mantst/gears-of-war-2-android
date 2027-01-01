// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include "gow2_collectibles.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <utility>

namespace rex::glue::collectibles {
namespace {

constexpr uint32_t kMaxProfileBytes = 64 * 1024;
constexpr uint32_t kProfileIdDiscoverFound1 = 61;
constexpr uint32_t kProfileIdDiscoverFound2 = 62;

// EGearDiscoverableType enum order (1..41).
constexpr std::array<std::string_view, 41> kDiscoverableIds = {
    "eDISC_Tut_Newspaper",       "eDISC_Tut_AmbulanceLog",   "eDISC_Hosp_MedicalFile",
    "eDISC_Hosp_DrNote",         "eDISC_Hosp_COGLetterhead", "eDISC_Hosp_COGTag",
    "eDISC_Hosp_MartialLaw",     "eDISC_Assault_GrindSpec",  "eDISC_Assault_AmmoForm",
    "eDISC_Landown_Newspaper",   "eDISC_Landown_COGTag",     "eDISC_Landown_PackSlip",
    "eDISC_Landown_Tombstone",   "eDISC_Interv_GrindJournal","eDISC_Interv_KantusScroll",
    "eDISC_Interv_LocustNeck",   "eDISC_Rescue_HelpAd",      "eDISC_Rescue_COGTag",
    "eDISC_Rescue_Journal",      "eDISC_Riftworm_MagCover",  "eDISC_Riftworm_COGTag",
    "eDISC_Outpost_MedFile",     "eDISC_Outpost_Memo",       "eDISC_Outpost_CompReadout",
    "eDISC_Outpost_Journal",     "eDISC_Outpost_CaptMarks",  "eDISC_Leviathan_Journal",
    "eDISC_Maria_Jornal",        "eDISC_Maria_PrisCatalog",  "eDISC_Highway_JailSched",
    "eDISC_Highway_FingerNeck",  "eDISC_Nexis_LocCalendar",  "eDISC_Nexis_DefPlans",
    "eDISC_Palace_LocInvMap",    "eDISC_Palace_LocWormStat", "eDISC_Palace_Tablets",
    "eDISC_Jacinto_ReconRep",    "eDISC_Jacinto_COGTag",     "eDISC_Sinkhole_Newspaper",
    "eDISC_Sinkhole_COGTag",     "eDISC_Sinkhole_Journal",
};

uint32_t ReadBE32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

int32_t ReadBEI32(const uint8_t* p) { return static_cast<int32_t>(ReadBE32(p)); }

void AppendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

bool ReadFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& out) {
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f) return false;
  const std::streamoff sz = f.tellg();
  if (sz <= 0 || sz > 32 * 1024 * 1024) return false;
  out.resize(static_cast<size_t>(sz));
  f.seekg(0);
  return static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), sz));
}

bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
  if (s.size() < suffix.size()) return false;
  const size_t off = s.size() - suffix.size();
  for (size_t i = 0; i < suffix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(s[off + i])) !=
        std::tolower(static_cast<unsigned char>(suffix[i]))) {
      return false;
    }
  }
  return true;
}

std::string CleanSingleLine(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text) {
    if (c == '\r') continue;
    if (c == '\n') {
      if (!out.empty() && out.back() != ' ') out.append(" — ");
    } else {
      out.push_back(c);
    }
  }
  return out;
}

std::string ActLabel(std::string_view act_type, bool spanish) {
  const char* prefix = spanish ? "Acto " : "Act ";
  if (act_type == "GEARACT_I") return std::string(prefix) + "1";
  if (act_type == "GEARACT_II") return std::string(prefix) + "2";
  if (act_type == "GEARACT_III") return std::string(prefix) + "3";
  if (act_type == "GEARACT_IV") return std::string(prefix) + "4";
  if (act_type == "GEARACT_V") return std::string(prefix) + "5";
  return {};
}

// Reads an Unreal FString from a big-endian Coalesced_*.bin buffer and converts to UTF-8.
bool ReadCoalescedString(const uint8_t* data, size_t size, size_t& pos, std::string& out) {
  out.clear();
  if (pos + 4 > size) return false;
  const int32_t n = ReadBEI32(data + pos);
  pos += 4;
  if (n == 0) return true;
  if (n < 0) {
    const size_t chars = static_cast<size_t>(-n);
    if (chars > (size - pos) / 2) return false;
    out.reserve(chars);
    for (size_t i = 0; i + 1 < chars; ++i) {
      const uint16_t u = uint16_t(data[pos + i * 2]) | (uint16_t(data[pos + i * 2 + 1]) << 8);
      if (u == 0) break;
      AppendUtf8(out, u);
    }
    pos += chars * 2;
    return true;
  }
  const size_t len = static_cast<size_t>(n);
  if (len > size - pos) return false;
  out.reserve(len);
  for (size_t i = 0; i + 1 < len; ++i) {
    const uint8_t ch = data[pos + i];
    if (ch == 0) break;
    AppendUtf8(out, ch);
  }
  pos += len;
  return true;
}

std::filesystem::path FindCoalescedFile(const std::filesystem::path& game_data_root, bool spanish) {
  if (game_data_root.empty()) return {};
  const std::filesystem::path cooked = game_data_root / "GearGame" / "CookedXenon";
  const std::array<const char*, 4> names =
      spanish ? std::array<const char*, 4>{"Coalesced_esn.bin", "Coalesced_ESN.bin",
                                           "Coalesced_int.bin", "Coalesced_INT.bin"}
              : std::array<const char*, 4>{"Coalesced_int.bin", "Coalesced_INT.bin",
                                           "Coalesced_esn.bin", "Coalesced_ESN.bin"};
  std::error_code ec;
  for (const char* name : names) {
    const auto p = cooked / name;
    if (std::filesystem::is_regular_file(p, ec)) return p;
  }
  return {};
}

}  // namespace

int BitIndexForId(std::string_view collectable_id) {
  for (size_t i = 0; i < kDiscoverableIds.size(); ++i) {
    if (kDiscoverableIds[i] == collectable_id) return static_cast<int>(i) + 1;
  }
  return 0;
}

bool DecompressProfileBlob(std::span<const uint8_t> blob, std::vector<uint8_t>& out) {
  out.clear();
  if (blob.size() < 5) return false;
  const uint32_t expected = ReadBE32(blob.data());
  if (expected == 0 || expected > kMaxProfileBytes) return false;

  const uint8_t* src = blob.data() + 4;
  const size_t n = blob.size() - 4;
  size_t ip = 0;
  out.reserve(expected);

  auto copy_lit = [&](size_t count) -> bool {
    if (ip + count > n || out.size() + count > expected) return false;
    out.insert(out.end(), src + ip, src + ip + count);
    ip += count;
    return true;
  };
  auto copy_match = [&](size_t dist, size_t len) -> bool {
    if (dist == 0 || dist > out.size() || out.size() + len > expected) return false;
    for (size_t i = 0; i < len; ++i) out.push_back(out[out.size() - dist]);
    return true;
  };

  if (ip >= n) return false;
  uint32_t t = src[ip++];
  enum class State { kFirstLit, kMatch, kMatchDone };
  State state = State::kFirstLit;

  if (t > 17) {
    if (!copy_lit(t - 17)) return false;
    if (ip >= n) return out.size() == expected;
    t = src[ip++];
    state = State::kMatch;
  }

  while (true) {
    if (state == State::kFirstLit) {
      if (t == 0) {
        while (ip < n && src[ip] == 0) {
          t += 255;
          ++ip;
        }
        if (ip >= n) return false;
        t += 15 + src[ip++];
      }
      if (!copy_lit(t + 3)) return false;
      if (ip >= n) return false;
      t = src[ip++];
      if (t < 16) {
        if (ip >= n) return false;
        const size_t dist = 1 + 0x0800 + (t >> 2) + (size_t(src[ip++]) << 2);
        if (!copy_match(dist, 3)) return false;
        state = State::kMatchDone;
      } else {
        state = State::kMatch;
      }
    } else if (state == State::kMatch) {
      if (t >= 64) {
        if (ip >= n) return false;
        const size_t dist = 1 + ((t >> 2) & 7) + (size_t(src[ip++]) << 3);
        const size_t len = (t >> 5) + 1;
        if (!copy_match(dist, len)) return false;
        state = State::kMatchDone;
      } else if (t >= 32) {
        t &= 31;
        if (t == 0) {
          while (ip < n && src[ip] == 0) {
            t += 255;
            ++ip;
          }
          if (ip >= n) return false;
          t += 31 + src[ip++];
        }
        if (ip + 2 > n) return false;
        const size_t dist = 1 + (src[ip] >> 2) + (size_t(src[ip + 1]) << 6);
        const uint32_t next_lit = src[ip] & 3;
        ip += 2;
        if (!copy_match(dist, t + 2)) return false;
        if (next_lit == 0) {
          if (ip >= n) return false;
          t = src[ip++];
          state = (t < 16) ? State::kFirstLit : State::kMatch;
        } else {
          if (!copy_lit(next_lit)) return false;
          if (ip >= n) return false;
          t = src[ip++];
          state = State::kMatch;
        }
        continue;
      } else if (t >= 16) {
        size_t dist = size_t(t & 8) << 11;
        t &= 7;
        if (t == 0) {
          while (ip < n && src[ip] == 0) {
            t += 255;
            ++ip;
          }
          if (ip >= n) return false;
          t += 7 + src[ip++];
        }
        if (ip + 2 > n) return false;
        dist += (src[ip] >> 2) + (size_t(src[ip + 1]) << 6);
        const uint32_t next_lit = src[ip] & 3;
        ip += 2;
        if (dist == 0) break;  // End of LZO1X stream.
        dist += 0x4000;
        if (!copy_match(dist, t + 2)) return false;
        if (next_lit == 0) {
          if (ip >= n) return false;
          t = src[ip++];
          state = (t < 16) ? State::kFirstLit : State::kMatch;
        } else {
          if (!copy_lit(next_lit)) return false;
          if (ip >= n) return false;
          t = src[ip++];
          state = State::kMatch;
        }
        continue;
      } else {
        if (ip >= n) return false;
        const size_t dist = 1 + (t >> 2) + (size_t(src[ip++]) << 2);
        if (!copy_match(dist, 2)) return false;
        state = State::kMatchDone;
      }
    }

    if (state == State::kMatchDone) {
      if (ip < 2) return false;
      t = src[ip - 2] & 3;
      if (t == 0) {
        if (ip >= n) return false;
        t = src[ip++];
        state = (t < 16) ? State::kFirstLit : State::kMatch;
      } else {
        if (!copy_lit(t)) return false;
        if (ip >= n) return false;
        t = src[ip++];
        state = State::kMatch;
      }
    }
  }
  return out.size() == expected;
}

uint64_t ParseFoundMask(std::span<const uint8_t> decompressed) {
  if (decompressed.size() < 4) return 0;
  const uint8_t* d = decompressed.data();
  const size_t n = decompressed.size();
  const uint32_t count = ReadBE32(d);
  size_t off = 4;
  uint32_t mask1 = 0;
  uint32_t mask2 = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (off + 6 > n) break;
    ++off;  // owner
    const uint32_t pid = ReadBE32(d + off);
    off += 4;
    const uint8_t ptype = d[off++];
    uint32_t val32 = 0;
    if (ptype == 1 || ptype == 5) {
      if (off + 4 > n) break;
      val32 = ReadBE32(d + off);
      off += 4;
    } else if (ptype == 2 || ptype == 3 || ptype == 7) {
      if (off + 8 > n) break;
      off += 8;
    } else if (ptype == 4 || ptype == 6) {
      if (off + 4 > n) break;
      const uint32_t len = ReadBE32(d + off);
      off += 4;
      if (len > n - off) break;
      off += len;
    } else if (ptype != 0) {
      break;
    }
    if (off + 1 > n) break;
    ++off;  // advertisement type
    if (ptype == 1) {
      if (pid == kProfileIdDiscoverFound1) mask1 = val32;
      if (pid == kProfileIdDiscoverFound2) mask2 = val32;
    }
  }
  return uint64_t(mask1) | (uint64_t(mask2) << 32);
}

uint64_t ReadFoundMaskFromBlob(std::span<const uint8_t> blob) {
  std::vector<uint8_t> dec;
  if (!DecompressProfileBlob(blob, dec)) return 0;
  return ParseFoundMask(dec);
}

std::vector<Item> Load(const std::filesystem::path& game_data_root,
                       const std::filesystem::path& user_data_root, bool spanish,
                       std::span<const uint8_t> in_memory_blob) {
  uint64_t found_mask = 0;
  if (!in_memory_blob.empty()) {
    found_mask = ReadFoundMaskFromBlob(in_memory_blob);
  } else if (!user_data_root.empty()) {
    std::vector<uint8_t> blob;
    const auto profile_path = user_data_root / "4D53082D" / "profile" / "User" / "63E83FFF";
    if (ReadFileBytes(profile_path, blob)) {
      found_mask = ReadFoundMaskFromBlob(blob);
    }
  }

  struct RawCollectable {
    std::string key;
    std::string id;
    std::string chapter_id;
  };
  struct ChapterInfo {
    std::string act;
    std::string list_name;
    std::string display_name;
  };

  std::vector<RawCollectable> ordered;
  std::map<std::string, std::pair<std::string, std::string>, std::less<>> col_loc;
  std::map<std::string, std::string, std::less<>> chap_key_to_type;
  std::map<std::string, ChapterInfo, std::less<>> chap_by_key;

  const auto coal_path = FindCoalescedFile(game_data_root, spanish);
  std::vector<uint8_t> coal;
  if (!coal_path.empty() && ReadFileBytes(coal_path, coal) && coal.size() >= 4) {
    size_t pos = 0;
    const int32_t nfiles = ReadBEI32(coal.data());
    pos = 4;
    std::string fname, sec, k, v;
    for (int32_t fi = 0; fi < nfiles && pos < coal.size(); ++fi) {
      if (!ReadCoalescedString(coal.data(), coal.size(), pos, fname)) break;
      if (pos + 4 > coal.size()) break;
      const int32_t nsecs = ReadBEI32(coal.data() + pos);
      pos += 4;
      const bool is_ini = EndsWithNoCase(fname, ".ini");
      for (int32_t si = 0; si < nsecs && pos < coal.size(); ++si) {
        if (!ReadCoalescedString(coal.data(), coal.size(), pos, sec)) break;
        if (pos + 4 > coal.size()) break;
        const int32_t nkv = ReadBEI32(coal.data() + pos);
        pos += 4;
        const std::string_view kColSuffix = " GearCollectableDataProvider";
        const std::string_view kChapSuffix = " GearCampaignChapterData";
        const bool is_col = sec.size() > kColSuffix.size() &&
                            std::string_view(sec).ends_with(kColSuffix);
        const bool is_chap = sec.size() > kChapSuffix.size() &&
                             std::string_view(sec).ends_with(kChapSuffix);
        std::string key;
        if (is_col) key = sec.substr(0, sec.size() - kColSuffix.size());
        else if (is_chap) key = sec.substr(0, sec.size() - kChapSuffix.size());

        RawCollectable raw;
        raw.key = key;
        for (int32_t ki = 0; ki < nkv && pos < coal.size(); ++ki) {
          if (!ReadCoalescedString(coal.data(), coal.size(), pos, k)) break;
          if (!ReadCoalescedString(coal.data(), coal.size(), pos, v)) break;
          if (is_col) {
            if (is_ini) {
              if (k == "CollectableId") raw.id = v;
              else if (k == "ContainingChapterId") raw.chapter_id = v;
            } else {
              if (k == "CollectableName") col_loc[key].first = v;
              else if (k == "CollectableDetails") col_loc[key].second = v;
            }
          } else if (is_chap) {
            if (is_ini) {
              if (k == "ChapterType") chap_key_to_type[key] = v;
              else if (k == "ActType") chap_by_key[key].act = v;
            } else {
              if (k == "ListName") chap_by_key[key].list_name = v;
              else if (k == "DisplayName") chap_by_key[key].display_name = v;
            }
          }
        }
        if (is_col && is_ini && !raw.id.empty()) {
          ordered.push_back(std::move(raw));
        }
      }
    }
  }

  std::map<std::string, std::string, std::less<>> chapter_labels;
  for (const auto& [key, chap_type] : chap_key_to_type) {
    const auto it = chap_by_key.find(key);
    if (it == chap_by_key.end()) continue;
    const std::string act = ActLabel(it->second.act, spanish);
    const std::string& title =
        !it->second.list_name.empty() ? it->second.list_name : it->second.display_name;
    if (!act.empty() && !title.empty()) {
      chapter_labels[chap_type] = act + " — " + title;
    } else if (!title.empty()) {
      chapter_labels[chap_type] = title;
    }
  }

  std::vector<Item> out;
  if (!ordered.empty()) {
    out.reserve(ordered.size());
    for (const auto& raw : ordered) {
      const int bit = BitIndexForId(raw.id);
      if (bit <= 0 || bit > 63) continue;
      Item item;
      item.bit_index = bit;
      item.id = raw.id;
      const auto loc_it = col_loc.find(raw.key);
      if (loc_it != col_loc.end()) {
        item.name = CleanSingleLine(loc_it->second.first);
        item.details = loc_it->second.second;
      }
      if (item.name.empty()) item.name = raw.key;
      const auto chap_it = chapter_labels.find(raw.chapter_id);
      if (chap_it != chapter_labels.end()) item.chapter = chap_it->second;
      item.found = ((found_mask >> bit) & 1ULL) != 0;
      out.push_back(std::move(item));
    }
  } else {
    // Fallback if Coalesced_*.bin could not be read: still show all 41 slots with found state.
    out.reserve(kDiscoverableIds.size());
    for (size_t i = 0; i < kDiscoverableIds.size(); ++i) {
      const int bit = static_cast<int>(i) + 1;
      Item item;
      item.bit_index = bit;
      item.id = std::string(kDiscoverableIds[i]);
      item.name = (spanish ? "Coleccionable #" : "Collectible #") + std::to_string(bit);
      item.found = ((found_mask >> bit) & 1ULL) != 0;
      out.push_back(std::move(item));
    }
  }
  return out;
}

std::vector<StatEntry> LoadStats(const std::filesystem::path& user_data_root,
                                 std::span<const uint8_t> in_memory_blob) {
  std::vector<uint8_t> blob;
  std::span<const uint8_t> raw = in_memory_blob;
  if (raw.empty() && !user_data_root.empty()) {
    const auto profile_path = user_data_root / "4D53082D" / "profile" / "User" / "63E83FFF";
    if (ReadFileBytes(profile_path, blob)) raw = blob;
  }

  std::map<uint32_t, uint32_t> ints;
  std::vector<uint8_t> dec;
  if (!raw.empty() && DecompressProfileBlob(raw, dec) && dec.size() >= 4) {
    const uint8_t* d = dec.data();
    const size_t n = dec.size();
    const uint32_t count = ReadBE32(d);
    size_t off = 4;
    for (uint32_t i = 0; i < count; ++i) {
      if (off + 6 > n) break;
      ++off;
      const uint32_t pid = ReadBE32(d + off);
      off += 4;
      const uint8_t ptype = d[off++];
      uint32_t val32 = 0;
      if (ptype == 1 || ptype == 5) {
        if (off + 4 > n) break;
        val32 = ReadBE32(d + off);
        off += 4;
      } else if (ptype == 2 || ptype == 3 || ptype == 7) {
        if (off + 8 > n) break;
        off += 8;
      } else if (ptype == 4 || ptype == 6) {
        if (off + 4 > n) break;
        const uint32_t len = ReadBE32(d + off);
        off += 4;
        if (len > n - off) break;
        off += len;
      } else if (ptype != 0) {
        break;
      }
      if (off + 1 > n) break;
      ++off;
      if (ptype == 1) ints[pid] = val32;
    }
  }

  auto get = [&](uint32_t pid) -> uint32_t {
    const auto it = ints.find(pid);
    return it == ints.end() ? 0 : it->second;
  };
  auto popcount32 = [](uint32_t v) -> int {
    int c = 0;
    while (v) {
      c += int(v & 1u);
      v >>= 1;
    }
    return c;
  };
  auto popcount64 = [&](uint32_t lo, uint32_t hi) -> int { return popcount32(lo) + popcount32(hi); };

  const int chapters_casual = popcount64(get(66), get(67));
  const int chapters_normal = popcount64(get(68), get(69));
  const int chapters_hard = popcount64(get(70), get(71));
  const int chapters_insane = popcount64(get(72), get(73));
  const int chapters_coop = popcount64(get(79), get(80));
  const int horde_waves = popcount64(get(321), get(322));
  const int weapons = popcount32(get(83));
  const int executions = popcount32(get(84));
  const int collectibles_found = popcount64(get(61), get(62));

  std::vector<StatEntry> out;
  auto add = [&](const char* en, const char* es, std::string val, const char* note_en = "",
                 const char* note_es = "") {
    out.push_back(StatEntry{en, es, std::move(val), note_en, note_es});
  };

  add("Enemies killed", "Enemigos eliminados", std::to_string(get(85)) + " / 100000",
      "Total enemies killed across all modes (Seriously 2.0).",
      "Total de enemigos eliminados en todos los modos (En serio 2.0).");
  add("Collectibles found", "Coleccionables encontrados", std::to_string(collectibles_found) + " / 41",
      "Campaign collectibles recovered.", "Coleccionables de campaña recuperados.");
  add("Active reloads", "Recargas activas", std::to_string(get(323)),
      "Perfect active reloads performed.", "Recargas activas perfectas realizadas.");
  add("Chainsaw duels won", "Duelos de motosierra ganados", std::to_string(get(81)),
      "Chainsaw duels won.", "Duelos de motosierra ganados.");
  add("Unique weapons used", "Armas distintas usadas", std::to_string(weapons),
      "Different weapon types with at least one kill.", "Tipos de arma distintos con al menos una baja.");
  add("Unique executions", "Ejecuciones distintas", std::to_string(executions),
      "Different execution types completed.", "Tipos de ejecución distintos completados.");
  add("Meatshields used", "Escudos humanos usados", std::to_string(get(310)),
      "Enemies taken as meatshields.", "Enemigos usados como escudo humano.");
  add("Mulcher kills", "Bajas con Mulcher", std::to_string(get(311)),
      "Kills with the Mulcher.", "Bajas con la Mulcher.");
  add("Mortar kills", "Bajas con Mortero", std::to_string(get(312)),
      "Kills with the Mortar.", "Bajas con el Mortero.");
  add("Flame kills", "Bajas con lanzallamas", std::to_string(get(315)),
      "Kills with the Scorcher flamethrower.", "Bajas con el lanzallamas Scorcher.");
  add("Boomshield kills", "Bajas con escudo", std::to_string(get(314)),
      "Kills while carrying the Boomshield.", "Bajas llevando el escudo.");
  add("Grenade tag kills", "Bajas con granada pegada", std::to_string(get(313)),
      "Kills with planted or tagged grenades.", "Bajas con granadas colocadas o pegadas.");
  add("Ticker melees", "Golpes a Tickers", std::to_string(get(324)),
      "Tickers killed with melee.", "Tickers eliminados cuerpo a cuerpo.");
  add("Martyr kills", "Bajas de mártir", std::to_string(get(86)),
      "Martyr grenade kills while downed.", "Bajas con granada al estar derribado.");
  add("Horde waves completed", "Oleadas de Horda", std::to_string(horde_waves) + " / 50",
      "Distinct Horde waves completed.", "Oleadas de Horda completadas.");
  add("Chapters (Casual)", "Capítulos (Informal)", std::to_string(chapters_casual),
      "Campaign chapters completed on Casual.", "Capítulos completados en Informal.");
  add("Chapters (Normal)", "Capítulos (Normal)", std::to_string(chapters_normal),
      "Campaign chapters completed on Normal.", "Capítulos completados en Normal.");
  add("Chapters (Hardcore)", "Capítulos (Elevado)", std::to_string(chapters_hard),
      "Campaign chapters completed on Hardcore.", "Capítulos completados en Elevado.");
  add("Chapters (Insane)", "Capítulos (Locura)", std::to_string(chapters_insane),
      "Campaign chapters completed on Insane.", "Capítulos completados en Locura.");
  add("Chapters (Co-op)", "Capítulos (Cooperativo)", std::to_string(chapters_coop),
      "Campaign chapters completed in co-op.", "Capítulos completados en cooperativo.");
  return out;
}

}  // namespace rex::glue::collectibles
