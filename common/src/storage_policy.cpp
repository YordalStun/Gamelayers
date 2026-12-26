#include "gl/storage_policy.h"
#include <algorithm>

namespace gl {
CleanupPlan plan_cleanup(std::vector<StoredSession> sessions, uint64_t cap_bytes) {
  CleanupPlan p;
  for (auto& s : sessions) p.bytes_before += s.bytes;
  p.bytes_after = p.bytes_before;
  if (p.bytes_after <= cap_bytes) return p;
  std::sort(sessions.begin(), sessions.end(), [](auto& a, auto& b) { return a.age_days > b.age_days; });
  for (auto& s : sessions) {
    if (p.bytes_after <= cap_bytes) break;
    if (s.kept || s.recording) continue;
    p.remove.push_back(s.id);
    p.bytes_after -= s.bytes;
  }
  p.still_over_cap = p.bytes_after > cap_bytes;
  return p;
}

std::vector<SpaceStep> plan_space(const std::vector<StoredSession>& main, const std::vector<StoredSession>& archive, const SpaceRules& r) {
  using Do = SpaceStep::Do;
  std::vector<SpaceStep> steps;
  if (!r.archive_cap) {
    std::vector<StoredSession> all = main;
    for (auto s : archive) { s.id.insert(0, 1, '\0'); all.push_back(std::move(s)); }  // told apart by the mark in front
    for (auto& id : plan_cleanup(std::move(all), r.main_cap).remove)
      steps.push_back(id[0] ? SpaceStep{Do::RemoveMain, id} : SpaceStep{Do::RemoveArchived, id.substr(1)});
    return steps;
  }
  // The archive as it would be with everything in it that has to leave the recordings folder.
  struct Item { const StoredSession* s; bool here, out; };
  std::vector<Item> items;
  for (auto& s : archive) items.push_back({&s, true, false});
  for (auto& id : plan_cleanup(main, r.main_cap).remove)
    items.push_back({&*std::find_if(main.begin(), main.end(), [&](auto& m) { return m.id == id; }), false, false});
  std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.s->age_days > b.s->age_days; });
  auto fits = [&] {
    uint64_t held = 0, moved = 0, freed = 0;
    for (auto& i : items) {
      if (!i.out) held += i.s->bytes;
      if (i.here ? i.out : !i.out) (i.here ? freed : moved) += i.s->bytes;
    }
    return held <= r.archive_cap && (r.archive_free == UINT64_MAX || moved <= r.archive_free + freed);
  };
  // The oldest go until the rest fits; then whatever turns out to fit after all stays.
  for (auto& i : items) {
    if (fits()) break;
    i.out = !i.s->kept && !i.s->recording;
  }
  if (fits())
    for (auto i = items.rbegin(); i != items.rend(); ++i)
      if (i->out) { i->out = false; i->out = !fits(); }
  for (auto& i : items) if (i.here && i.out) steps.push_back({Do::RemoveArchived, i.s->id});
  for (auto& i : items) if (!i.here && i.out) steps.push_back({Do::RemoveMain, i.s->id});
  for (auto& i : items) if (!i.here && !i.out) steps.push_back({Do::Move, i.s->id});
  return steps;
}

bool original_may_be_deleted(const StoredSession& s, double retention_days) {
  return s.archived && !s.kept && !s.recording && s.age_days > retention_days;
}
}  // namespace gl
