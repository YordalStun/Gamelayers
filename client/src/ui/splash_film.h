#pragma once
#include <filesystem>
#include "ui/splash.h"

namespace gl::ui {
// Plays the splash's film (splash.mp4, next to the program). Empty when it isn't there or isn't ready at once:
// then the splash draws its tape itself.
SplashFilm splash_film(const std::filesystem::path& file);
}  // namespace gl::ui
