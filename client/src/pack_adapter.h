#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "game_adapter.h"
#include "gl/pack_engine.h"
#include "gl/pack_io.h"

namespace gl {

// The live side of a downloaded game pack: listens wherever the pack says its game talks (a port on this
// PC, shared memory, a log), and gives it to the pack's engine. The pack itself never does anything.
class PackAdapter : public GameAdapter {
 public:
  PackAdapter(packs::Pack2 pack, std::map<std::string, std::string> answers, packs::Places places, std::string token);
  ~PackAdapter() override { stop(); }
  void start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats) override;
  void stop() override;
  bool connected() const override { return heard_; }
  std::string match_key() const override;
  std::string presence_key() const override;
  std::wstring short_name() const override { return widen(pack_.name); }
  bool records_per_match() const override { return pack_.split; }
  bool in_match() const override;
  bool match_over() const override;

 private:
  using Feed = std::function<void(packs::Engine&, int64_t rec_ms, int64_t unix_ms)>;
  void feed(const Feed& f, int64_t late_ms = 0);  // late_ms: it came in that long ago
  void listen(const std::string& source, const nlohmann::json& how);
  void http(const std::string& source, const nlohmann::json& how);
  void tcp(const std::string& source, const nlohmann::json& how);
  void udp(const std::string& source, const nlohmann::json& how);
  void memory(const std::string& source, const nlohmann::json& how, bool irsdk);
  void log(const std::string& source, const nlohmann::json& how);
  void posts(const std::string& source, const nlohmann::json& how);
  void replay(const std::string& source, const nlohmann::json& how);
  nlohmann::json stats_now() const;  // with mu_ held
  bool nap(int ms) const;  // false: stop

  packs::Pack2 pack_;
  std::map<std::string, std::string> answers_;
  packs::Places places_;
  std::string token_;
  ElapsedFn elapsed_;
  MarkerFn on_marker_;
  StatsFn on_stats_;
  std::vector<std::thread> threads_;
  std::atomic<bool> stop_{true}, heard_{false};
  mutable std::mutex mu_;
  std::unique_ptr<packs::Engine> engine_;
  nlohmann::json told_;  // the stats we passed on last
  bool was_playing_ = false;
  int64_t left_ms_ = 0;
};

packs::Places user_places();  // documents, local, locallow, roaming

}  // namespace gl
