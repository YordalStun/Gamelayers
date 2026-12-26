#pragma once
#include <windows.h>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "gl/util.h"

namespace gl {

// The app's own sounds: button taps, the forest behind the first setup.
// Only heard while the app's window is in front, and never during a game.
class AppSound {
 public:
  ~AppSound() { stop(); }
  void start();                      // opens the speakers on a thread of its own
  void stop();
  // A sound file under a short name. Read on the sound thread, so this returns at once.
  // `seamless`: its end is melted into its beginning, for sounds that go round and round.
  void add(const std::string& name, const fs::path& file, bool seamless = false);
  void play(const std::string& name, float gain = 1.f, double from_s = 0);   // once
  // Round and round; again = new loudness. `anywhere`: it doesn't begin at its beginning, so it isn't the same each time.
  void loop(const std::string& name, float gain, double fade_s = 1.0, bool anywhere = false);
  void fade_out(const std::string& name, double fade_s = 0.4);
  void set_audible(bool on);         // everything softly down or up
  void set_volume(float v);          // of everything, 1: as it was made
  void remove(const std::string& name);  // frees it; what's playing now plays on
  void mix(float* out, size_t frames);   // what goes to the speakers (stereo, 48 kHz); public for the tests
  bool has(const std::string& name) const;

 private:
  using Pcm = std::shared_ptr<const std::vector<float>>;
  struct Voice {
    std::string name;
    Pcm pcm;
    size_t at = 0;                   // in frames
    bool loop = false;
    float gain = 0, target = 1, step = 0;  // step: change of loudness for each frame
    bool end_when_silent = false;
  };
  void run();
  bool stream();                     // until the device goes away or we stop; false: try again later
  void load_waiting();
  bool wanted() const;               // there's something to hear, so the speakers have to be open

  mutable std::mutex mu_;
  std::map<std::string, Pcm> sounds_;
  std::map<std::string, fs::path> files_;
  struct Waiting { std::string name; fs::path file; bool seamless; };
  std::vector<Waiting> waiting_;
  struct Later { std::string name; float gain; bool loop; double fade_s, from_s; bool anywhere; int64_t asked; };
  std::vector<Later> later_;         // asked for before it was read
  std::vector<Voice> voices_;
  float master_ = 0, master_to_ = 0, volume_ = 1;
  bool audible_ = false;
  bool stop_ = false;
  HANDLE wake_ = nullptr;
  std::thread th_;
};

}  // namespace gl
