#pragma once
#include <functional>

namespace gl {

// Runs f on a thread of its own that nobody waits for.
//
// Always this, never std::thread(...).detach(). In MinGW's threads library a thread that's already over
// when it's let go puts its record back for the next one while it's still cleaning up with it. Two new
// threads can then get the same record, both run the same job, and the app closes by itself: seen in about
// 1 of 100 first starts, where there's nothing to look for and such jobs are over at once. A thread that's
// on its own from the start doesn't do that.
void background(std::function<void()> f);

}  // namespace gl
