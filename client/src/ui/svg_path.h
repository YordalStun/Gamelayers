#pragma once
#include <d2d1.h>
#include <wrl/client.h>

namespace gl::ui {
// A shape written the way web pages write them ("M4 11h14M12 5l6 6-6 6"): M L H V C Q A Z, large or small.
// Null if it can't be read.
Microsoft::WRL::ComPtr<ID2D1PathGeometry> svg_path(const char* d);
}  // namespace gl::ui
