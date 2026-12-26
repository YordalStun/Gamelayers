#include "gl/background.h"
#include <pthread.h>
#include <memory>
#include <system_error>

namespace gl {
namespace {
using Job = std::function<void()>;

void* run(void* p) noexcept {
  std::unique_ptr<Job> job(static_cast<Job*>(p));
  (*job)();
  return nullptr;
}
}  // namespace

void background(Job f) {
  auto job = std::make_unique<Job>(std::move(f));
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  pthread_t t;
  const int r = pthread_create(&t, &a, run, job.get());
  pthread_attr_destroy(&a);
  if (r) throw std::system_error(r, std::generic_category(), "a thread couldn't be started");
  job.release();  // it's the thread's now
}

}  // namespace gl
