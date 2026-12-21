#pragma once

#include <huxerui/theme.h>

namespace huxerui::media::detail {

// SDK 0.8.0 stores these properties directly on the control style.
template <class Style>
void SetControlColors(Style& style, Color background, Color foreground,
                      Color disabled_background, Color disabled_foreground) {
  style.label_style.foreground = foreground;
  if constexpr (requires { style.normal; }) {
    style.normal.background = background;
    // A foreground inherited on the normal surface takes precedence over the label.
    style.normal.foreground = foreground;
    style.disabled.background = disabled_background;
    style.disabled.foreground = disabled_foreground;
  } else {
    style.background = background;
    style.disabled_background = disabled_background;
    style.disabled_label = disabled_foreground;
  }
}

template <class Style>
void SetControlRadius(Style& style, float radius) {
  if constexpr (requires { style.normal; }) {
    style.normal.corner_radii = CornerRadii(radius);
  } else if constexpr (requires { style.corner_radii; }) {
    style.corner_radii = CornerRadii(radius);
  } else {
    style.corner_radius = radius;
  }
}

template <class Style>
void SetBarBackground(Style& style, Color background) {
  if constexpr (requires { style.surface; }) {
    style.surface.background = background;
  } else {
    style.background = background;
  }
}

} // namespace huxerui::media::detail
