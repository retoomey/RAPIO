#include "rColor.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <string>
#include <string_view>
#include <iostream>
#include "rError.h"

namespace rapio
{
Color::Color(
  unsigned char red,
  unsigned char green,
  unsigned char blue,
  unsigned char alpha
)
  :   r(red), g(green), b(blue), a(alpha){ }

std::string
Color::getRGBColorString() const
{
  return fmt::format("#{:02x}{:02x}{:02x}", r, g, b);
}

bool
Color::RGBStringToColor(std::string_view s,
  unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a)
{
  bool failed = false;

  if (!s.empty()) {
    const size_t l = s.length();
    // "#FF00FF" and "#FF00FF00" styles
    if (l > 0) {
      // Marked color format
      if (s[0] == '#') {
        auto parseHex = [](std::string_view sub, unsigned char& out) -> bool {
            unsigned int val = 0;

            auto [ptr, ec] = std::from_chars(sub.data(), sub.data() + sub.size(), val, 16);
            out = static_cast<unsigned char>(val);
            return (ec != std::errc()) || (ptr != sub.data() + sub.size());
          };
        if (l >= 7) { // "#FF00FF"
          failed |= parseHex(s.substr(1, 2), r);
          failed |= parseHex(s.substr(3, 2), g);
          failed |= parseHex(s.substr(5, 2), b);
          if (l >= 9) {
            failed |= parseHex(s.substr(7, 2), a);
          } else {
            a = 255;
          }
        } else {
          failed = true;
        }
      } else {
        failed = true;
      }
    }
  } else {
    failed = true;
  }
  return !failed;
} // Color::RGBStringToColor

bool
Color::fromString(std::string_view s, Color& out)
{
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
    s.remove_prefix(1);
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
    s.remove_suffix(1);
  }
  if (s.empty()) {
    return false;
  }

  unsigned char r = 0, g = 0, b = 0, a = 255;

  if (RGBStringToColor(s, r, g, b, a)) {
    out = Color(r, g, b, a);
    return true;
  }

  if ((s.size() >= 8) && (s[0] == '0') && ((s[1] == 'x') || (s[1] == 'X'))) {
    std::string hex = "#";
    hex.append(s.substr(2));
    if (RGBStringToColor(hex, r, g, b, a)) {
      out = Color(r, g, b, a);
      return true;
    }
  }

  std::string lower;

  lower.reserve(s.size());
  for (unsigned char ch : s) {
    lower.push_back(static_cast<char>(std::tolower(ch)));
  }

  struct NamedColor {
    const char *  name;
    unsigned char r, g, b;
  };
  static constexpr NamedColor kNamedColors[] = {
    { "aqua",           0, 255, 255 },
    { "beige",        245, 245, 220 },
    { "black",          0,   0,   0 },
    { "blue",           0,   0, 255 },
    { "brown",        165,  42,  42 },
    { "chartreuse",   127, 255,   0 },
    { "coral",        255, 127,  80 },
    { "crimson",      220,  20,  60 },
    { "cyan",           0, 255, 255 },
    { "darkblue",       0,   0, 139 },
    { "darkcyan",       0, 139, 139 },
    { "darkgray",     169, 169, 169 },
    { "darkgrey",     169, 169, 169 },
    { "darkgreen",      0, 100,   0 },
    { "darkkhaki",    189, 183, 107 },
    { "darkmagenta",  139,   0, 139 },
    { "darkorange",   255, 140,   0 },
    { "darkred",      139,   0,   0 },
    { "darkviolet",   148,   0, 211 },
    { "deeppink",     255,  20, 147 },
    { "deepskyblue",    0, 191, 255 },
    { "dimgray",      105, 105, 105 },
    { "dimgrey",      105, 105, 105 },
    { "dodgerblue",    30, 144, 255 },
    { "firebrick",    178,  34,  34 },
    { "forestgreen",   34, 139,  34 },
    { "fuchsia",      255,   0, 255 },
    { "gold",         255, 215,   0 },
    { "goldenrod",    218, 165,  32 },
    { "gray",         128, 128, 128 },
    { "grey",         128, 128, 128 },
    { "green",          0, 128,   0 },
    { "greenyellow",  173, 255,  47 },
    { "hotpink",      255, 105, 180 },
    { "indigo",        75,   0, 130 },
    { "ivory",        255, 255, 240 },
    { "khaki",        240, 230, 140 },
    { "lavender",     230, 230, 250 },
    { "lightblue",    173, 216, 230 },
    { "lightcoral",   240, 128, 128 },
    { "lightcyan",    224, 255, 255 },
    { "lightgray",    211, 211, 211 },
    { "lightgrey",    211, 211, 211 },
    { "lightgreen",   144, 238, 144 },
    { "lightpink",    255, 182, 193 },
    { "lightsalmon",  255, 160, 122 },
    { "lightskyblue", 135, 206, 250 },
    { "lightyellow",  255, 255, 224 },
    { "lime",           0, 255,   0 },
    { "limegreen",     50, 205,  50 },
    { "magenta",      255,   0, 255 },
    { "maroon",       128,   0,   0 },
    { "mediumblue",     0,   0, 205 },
    { "mediumpurple", 147, 112, 219 },
    { "midnightblue",  25,  25, 112 },
    { "moccasin",     255, 228, 181 },
    { "navy",           0,   0, 128 },
    { "olive",        128, 128,   0 },
    { "orange",       255, 165,   0 },
    { "orangered",    255,  69,   0 },
    { "orchid",       218, 112, 214 },
    { "peru",         205, 133,  63 },
    { "pink",         255, 192, 203 },
    { "plum",         221, 160, 221 },
    { "purple",       128,   0, 128 },
    { "red",          255,   0,   0 },
    { "royalblue",     65, 105, 225 },
    { "salmon",       250, 128, 114 },
    { "seagreen",      46, 139,  87 },
    { "seashell",     255, 245, 238 },
    { "sienna",       160,  82,  45 },
    { "silver",       192, 192, 192 },
    { "skyblue",      135, 206, 235 },
    { "slateblue",    106,  90, 205 },
    { "slategray",    112, 128, 144 },
    { "slategrey",    112, 128, 144 },
    { "snow",         255, 250, 250 },
    { "springgreen",    0, 255, 127 },
    { "steelblue",     70, 130, 180 },
    { "tan",          210, 180, 140 },
    { "teal",           0, 128, 128 },
    { "thistle",      216, 191, 216 },
    { "tomato",       255,  99,  71 },
    { "turquoise",     64, 224, 208 },
    { "violet",       238, 130, 238 },
    { "wheat",        245, 222, 179 },
    { "white",        255, 255, 255 },
    { "yellow",       255, 255,   0 },
    { "yellowgreen",  154, 205,  50 },
  };

  for (const auto& entry : kNamedColors) {
    if (lower == entry.name) {
      out = Color(entry.r, entry.g, entry.b, 255);
      return true;
    }
  }

  // Support optional "r g b" or "r g b a" integer triples
  int ir = 0, ig = 0, ib = 0, ia = 255;
  int n = std::sscanf(lower.c_str(), "%d %d %d %d", &ir, &ig, &ib, &ia);

  if (n >= 3) {
    out = Color(
      static_cast<unsigned char>(std::clamp(ir, 0, 255)),
      static_cast<unsigned char>(std::clamp(ig, 0, 255)),
      static_cast<unsigned char>(std::clamp(ib, 0, 255)),
      static_cast<unsigned char>(std::clamp(ia, 0, 255)));
    return true;
  }

  return false;
} // Color::fromString

Color
Color::fromString(std::string_view s, const Color& fallback)
{
  Color c;

  return fromString(s, c) ? c : fallback;
}

double
Color::brightness() const
{
  // Charles Kerr's contrast with white/black formula for our text border
  // CIE luminance from linear red, green, blue
  return ( (r * 0.2125) + (g * 0.7154) + (b * 0.0721));
}

Color
Color::getContrastingColor() const
{
  // Given a color, return a good contrasting color - either white or black.
  if (brightness() < 128.0) {
    // The color is dark, return white
    return Color(0xFF, 0xFF, 0xFF);
  } else {
    // The color is light, return black
    return Color(0x00, 0x00, 0x00);
  }
}

std::ostream&
operator << (std::ostream& os, const Color& c)
{
  return (os
         << "<color> "
         << +c.r << " " << +c.g << " "
         << +c.b << " " << +c.a << " </color>");
}

bool
operator == (const Color& a, const Color& o)
{
  return ( a.r == o.r &&
         a.g == o.g &&
         a.b == o.b &&
         a.a == o.a );
}
}
