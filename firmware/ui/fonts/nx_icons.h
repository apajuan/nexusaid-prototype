// Made by src/make_fonts.py. Icon names and their characters in the nx_i* fonts.
#pragma once

// clang-format off
#define NX_ICONS(X) \
  X(back, "\xEE\x80\x80") \
  X(bat, "\xEE\x80\x81") \
  X(batlow, "\xEE\x80\x82") \
  X(bksp, "\xEE\x80\x83") \
  X(bt, "\xEE\x80\x84") \
  X(btoff, "\xEE\x80\x85") \
  X(cal, "\xEE\x80\x86") \
  X(chev, "\xEE\x80\x87") \
  X(chg, "\xEE\x80\x88") \
  X(clock, "\xEE\x80\x89") \
  X(cold, "\xEE\x80\x8A") \
  X(drop, "\xEE\x80\x8B") \
  X(dusk, "\xEE\x80\x8C") \
  X(err, "\xEE\x80\x8D") \
  X(heat, "\xEE\x80\x8E") \
  X(home, "\xEE\x80\x8F") \
  X(info, "\xEE\x80\x90") \
  X(minus, "\xEE\x80\x91") \
  X(moon, "\xEE\x80\x92") \
  X(mute, "\xEE\x80\x93") \
  X(okc, "\xEE\x80\x94") \
  X(pen, "\xEE\x80\x95") \
  X(plus, "\xEE\x80\x96") \
  X(ring, "\xEE\x80\x97") \
  X(sci, "\xEE\x80\x98") \
  X(scr, "\xEE\x80\x99") \
  X(sd, "\xEE\x80\x9A") \
  X(set, "\xEE\x80\x9B") \
  X(sun, "\xEE\x80\x9C") \
  X(temp, "\xEE\x80\x9D") \
  X(vol, "\xEE\x80\x9E") \
  X(warn, "\xEE\x80\x9F")

namespace ui::icon {
#define X(n, s) constexpr const char* n = s;
NX_ICONS(X)
#undef X
}  // namespace ui::icon
