#pragma once
#include <cstdint>
#include <memory>
#include <vector>

// The change from one theme to another, worked out live from whatever two pictures it's given: it finds the light in
// each, lets those beams swell, and brings the new place in through them, bright parts first, then into focus.
// Nothing in here knows which themes exist, so a pack that comes later works without anything made for it.
namespace gl::look {

struct Picture {      // blue, green, red, unused; from the top down
  int w = 0, h = 0;
  std::vector<uint8_t> px;
  bool empty() const { return w <= 0 || h <= 0; }
};

struct Light {        // what the change needs to know about a picture, read from the picture itself
  float x = 0.5f, y = -0.1f;            // where the light comes from: 0..1, above the top is below 0
  float from = 0.7f, range = 0.2f;      // how bright a spot is before it sends out beams
  float gain = 0;                       // a dark picture has none
  float tint[3] = {1, 1, 1};            // red, green, blue
};
Light study(const Picture& p);

class Change {
 public:
  // Both pictures are w x h. p: 0 (all of a) to 1 (all of b). Not from two threads at once.
  void frame(const Picture& a, const Light& la, const Picture& b, const Light& lb, float p, Picture* out);
  void set_beams(float k) { beams_ = k; }  // 0: only a soft fade, for people who want less movement
 private:
  struct Soft { int w = 0, h = 0; std::vector<float> c; };  // three numbers a point
  std::vector<Soft> of_a_, of_b_;
  Soft rays_, tmp_, mask_;
  float beams_ = 1;
};

// 0..1 through the change for the time since it began.
float eased(double seconds, double takes = 1.9);

}  // namespace gl::look
