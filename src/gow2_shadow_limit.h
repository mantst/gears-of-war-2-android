#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rex::glue::shadow_limit {

// Limits how many casters keep a shadow at the same time and fades switches smoothly.
class Limiter {
 public:
  // Before the casters of a frame. limit < 0: no limit. seconds: time since the last Begin (clamped to 0 .. 0.1).
  void Begin(int32_t limit, float seconds) {
    limit_ = limit;
    if (!(seconds > 0.0f)) {
      seconds = 0.0f;
    } else if (seconds > kMaxFrameSeconds) {
      seconds = kMaxFrameSeconds;
    }
    step_ = seconds / kFadeSeconds;
    for (Entry& entry : entries_) {
      entry.asked = false;
    }
  }

  // For every caster that could get a shadow this frame. key: identity.
  // score: size on screen times original fade, >= 0. Returns the factor 0 .. 1 for the shadow's strength this frame.
  float Ask(uint64_t key, float score) {
    if (!(score > 0.0f)) {
      score = 0.0f;
    }

    Entry* found = FindEntry(key);
    if (limit_ < 0) {
      if (found != nullptr) {
        if (!found->asked) {
          found->score = score;
          found->asked = true;
        } else if (score > found->score) {
          found->score = score;
        }
        found->chosen = true;
        found->fade = 1.0f;
      } else {
        entries_.push_back(Entry{key, score, 1.0f, true, true});
      }
      return 1.0f;
    }

    if (found != nullptr) {
      if (found->asked) {
        if (score > found->score) {
          found->score = score;
        }
        return found->fade;
      }
      found->asked = true;
      found->score = score;
      if (found->chosen) {
        found->fade += step_;
      } else {
        found->fade -= step_;
      }
      // Rounding must not leave a tiny rest at the ends.
      if (found->fade < kFadeRest) {
        found->fade = 0.0f;
      } else if (found->fade > 1.0f - kFadeRest) {
        found->fade = 1.0f;
      }
      return found->fade;
    }

    // New casters start right away at 1 if a slot is free, otherwise at 0.
    const bool choose = (score > 0.0f) && (CountChosen() < static_cast<uint32_t>(limit_));
    const float fade = choose ? 1.0f : 0.0f;
    entries_.push_back(Entry{key, score, fade, choose, true});
    return fade;
  }

  // After the casters of a frame: forgets casters not asked about in this frame, chooses for the next frame.
  void End() {
    std::erase_if(entries_, [](const Entry& entry) { return !entry.asked; });

    uint32_t shown_count = 0;
    for (const Entry& entry : entries_) {
      if (entry.fade > kShownThreshold) {
        ++shown_count;
      }
    }
    last_asked_ = static_cast<uint32_t>(entries_.size());
    last_shown_ = shown_count;

    if (limit_ < 0) {
      last_chosen_ = static_cast<uint32_t>(entries_.size());
      return;
    }

    // Give already chosen casters a 25 % bonus so close scores do not flip-flop.
    auto effective_score = [](const Entry& entry) {
      return entry.chosen ? entry.score * kChosenBonus : entry.score;
    };
    std::sort(entries_.begin(), entries_.end(), [&](const Entry& a, const Entry& b) {
      const float score_a = effective_score(a);
      const float score_b = effective_score(b);
      if (score_a != score_b) {
        return score_a > score_b;
      }
      return a.key < b.key;
    });

    uint32_t chosen_count = 0;
    const uint32_t max_chosen = static_cast<uint32_t>(limit_);
    for (size_t i = 0; i < entries_.size(); ++i) {
      const bool choose = (i < max_chosen) && (entries_[i].score > 0.0f);
      entries_[i].chosen = choose;
      if (choose) {
        ++chosen_count;
      }
    }
    last_chosen_ = chosen_count;
  }

  // Of the last finished frame, for the log.
  uint32_t asked() const { return last_asked_; }
  uint32_t shown() const { return last_shown_; }  // shown = Ask returned more than 0.004
  uint32_t chosen() const { return last_chosen_; }

 private:
  struct Entry {
    uint64_t key = 0;
    float score = 0.0f;
    float fade = 0.0f;
    bool chosen = false;
    bool asked = false;
  };

  static constexpr float kMaxFrameSeconds = 0.1f;
  static constexpr float kFadeSeconds = 0.15f;
  static constexpr float kFadeRest = 0.001f;
  static constexpr float kChosenBonus = 1.25f;
  static constexpr float kShownThreshold = 0.004f;

  Entry* FindEntry(uint64_t key) {
    for (Entry& entry : entries_) {
      if (entry.key == key) {
        return &entry;
      }
    }
    return nullptr;
  }

  uint32_t CountChosen() const {
    uint32_t count = 0;
    for (const Entry& entry : entries_) {
      if (entry.chosen) {
        ++count;
      }
    }
    return count;
  }

  int32_t limit_ = -1;
  float step_ = 0.0f;
  uint32_t last_asked_ = 0;
  uint32_t last_shown_ = 0;
  uint32_t last_chosen_ = 0;
  std::vector<Entry> entries_;
};

}  // namespace rex::glue::shadow_limit
