// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "common/tests/test_util.h"
#include "frontend/bmp.h"

using namespace emu;

int main(int, char**) {
  const auto path = (std::filesystem::temp_directory_path() / "nukora_bmp_test.bmp").string();
  // 3x2 image: width 3 forces 3 bytes of row padding (9 -> 12).
  const u32 px[6] = {0xFF0000, 0x00FF00, 0x0000FF,   // top row: red green blue
                     0x112233, 0x445566, 0x778899};  // bottom row
  CHECK(frontend::write_bmp(path, px, 3, 2));
  std::ifstream f(path, std::ios::binary);
  std::vector<u8> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  f.close();
  std::remove(path.c_str());

  CHECK_EQ(d.size(), 54 + 12 * 2);
  CHECK(d[0] == 'B' && d[1] == 'M');
  auto u32at = [&](size_t o) { return d[o] | d[o + 1] << 8 | d[o + 2] << 16 | d[o + 3] << 24; };
  CHECK_EQ(u32at(2), 54 + 24);   // file size
  CHECK_EQ(u32at(10), 54);       // pixel data offset
  CHECK_EQ(u32at(18), 3);        // width
  CHECK_EQ(u32at(22), 2);        // height (positive: bottom-up)
  CHECK_EQ(d[28], 24);           // bits per pixel
  // The bottom row is stored first, left to right, each pixel as B,G,R.
  CHECK_EQ(d[54], 0x33);
  CHECK_EQ(d[55], 0x22);
  CHECK_EQ(d[56], 0x11);
  CHECK_EQ(d[57], 0x66);  // second pixel 0x445566
  CHECK_EQ(d[59], 0x44);
  CHECK_EQ(d[60], 0x99);  // third pixel 0x778899
  CHECK_EQ(d[62], 0x77);
  CHECK_EQ(d[54 + 9], 0);        // padding
  // Top row follows: red pixel = B 00, G 00, R FF.
  CHECK_EQ(d[54 + 12 + 0], 0x00);
  CHECK_EQ(d[54 + 12 + 2], 0xFF);
  CHECK_EQ(d[54 + 12 + 4], 0xFF);  // green pixel: G = FF

  CHECK(!frontend::write_bmp(path, nullptr, 3, 2));
  CHECK(!frontend::write_bmp(path, px, 0, 2));
  CHECK(!frontend::write_bmp("/nonexistent_dir_for_nukora/x.bmp", px, 3, 2));
  return test_exit_code("bmp_test");
}
