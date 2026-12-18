// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "snes/core/dsp.h"

#include <algorithm>

namespace emu::snes {

namespace {

// Register numbers. Per voice (+ $10 x voice):
constexpr int kVolL = 0x0, kVolR = 0x1, kPitchL = 0x2, kPitchH = 0x3, kSrcn = 0x4, kAdsr0 = 0x5, kAdsr1 = 0x6,
              kGain = 0x7, kEnvx = 0x8, kOutx = 0x9;
// Global:
constexpr int kMvolL = 0x0C, kEvolL = 0x2C, kKon = 0x4C, kKoff = 0x5C, kFlg = 0x6C, kEndx = 0x7C,
              kEfb = 0x0D, kPmon = 0x2D, kNon = 0x3D, kEon = 0x4D, kDir = 0x5D, kEsa = 0x6D, kEdl = 0x7D,
              kFir = 0x0F;

constexpr int kBrrBlock = 9;

// The interpolation curve in the DSP's ROM (512 entries; the first half
// rising to the peak, read forwards and backwards for the four taps).
constexpr s16 kGauss[512] = {
    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
    1,    1,    1,    1,    1,    1,    1,    1,    1,    1,    1,    2,    2,    2,    2,    2,
    2,    2,    3,    3,    3,    3,    3,    4,    4,    4,    4,    4,    5,    5,    5,    5,
    6,    6,    6,    6,    7,    7,    7,    8,    8,    8,    9,    9,    9,    10,   10,   10,
    11,   11,   11,   12,   12,   13,   13,   14,   14,   15,   15,   15,   16,   16,   17,   17,
    18,   19,   19,   20,   20,   21,   21,   22,   23,   23,   24,   24,   25,   26,   27,   27,
    28,   29,   29,   30,   31,   32,   32,   33,   34,   35,   36,   36,   37,   38,   39,   40,
    41,   42,   43,   44,   45,   46,   47,   48,   49,   50,   51,   52,   53,   54,   55,   56,
    58,   59,   60,   61,   62,   64,   65,   66,   67,   69,   70,   71,   73,   74,   76,   77,
    78,   80,   81,   83,   84,   86,   87,   89,   90,   92,   94,   95,   97,   99,   100,  102,
    104,  106,  107,  109,  111,  113,  115,  117,  118,  120,  122,  124,  126,  128,  130,  132,
    134,  137,  139,  141,  143,  145,  147,  150,  152,  154,  156,  159,  161,  163,  166,  168,
    171,  173,  175,  178,  180,  183,  186,  188,  191,  193,  196,  199,  201,  204,  207,  210,
    212,  215,  218,  221,  224,  227,  230,  233,  236,  239,  242,  245,  248,  251,  254,  257,
    260,  263,  267,  270,  273,  276,  280,  283,  286,  290,  293,  297,  300,  304,  307,  311,
    314,  318,  321,  325,  328,  332,  336,  339,  343,  347,  351,  354,  358,  362,  366,  370,
    374,  378,  381,  385,  389,  393,  397,  401,  405,  410,  414,  418,  422,  426,  430,  434,
    439,  443,  447,  451,  456,  460,  464,  469,  473,  477,  482,  486,  491,  495,  499,  504,
    508,  513,  517,  522,  527,  531,  536,  540,  545,  550,  554,  559,  563,  568,  573,  577,
    582,  587,  592,  596,  601,  606,  611,  615,  620,  625,  630,  635,  640,  644,  649,  654,
    659,  664,  669,  674,  678,  683,  688,  693,  698,  703,  708,  713,  718,  723,  728,  732,
    737,  742,  747,  752,  757,  762,  767,  772,  777,  782,  787,  792,  797,  802,  806,  811,
    816,  821,  826,  831,  836,  841,  846,  851,  855,  860,  865,  870,  875,  880,  884,  889,
    894,  899,  904,  908,  913,  918,  923,  927,  932,  937,  941,  946,  951,  955,  960,  965,
    969,  974,  978,  983,  988,  992,  997,  1001, 1005, 1010, 1014, 1019, 1023, 1027, 1032, 1036,
    1040, 1045, 1049, 1053, 1057, 1061, 1066, 1070, 1074, 1078, 1082, 1086, 1090, 1094, 1098, 1102,
    1106, 1109, 1113, 1117, 1121, 1125, 1128, 1132, 1136, 1139, 1143, 1146, 1150, 1153, 1157, 1160,
    1164, 1167, 1170, 1174, 1177, 1180, 1183, 1186, 1190, 1193, 1196, 1199, 1202, 1205, 1207, 1210,
    1213, 1216, 1219, 1221, 1224, 1227, 1229, 1232, 1234, 1237, 1239, 1241, 1244, 1246, 1248, 1251,
    1253, 1255, 1257, 1259, 1261, 1263, 1265, 1267, 1269, 1270, 1272, 1274, 1275, 1277, 1279, 1280,
    1282, 1283, 1284, 1286, 1287, 1288, 1290, 1291, 1292, 1293, 1294, 1295, 1296, 1297, 1297, 1298,
    1299, 1300, 1300, 1301, 1302, 1302, 1303, 1303, 1303, 1304, 1304, 1304, 1304, 1304, 1305, 1305,
};

// The envelope and noise rate counter: rate r fires when (counter + offset[r])
// % period[r] == 0, the counter counting down through 2048 x 5 x 3.
constexpr int kCounterRange = 2048 * 5 * 3;
constexpr int kCounterRates[32] = {
    kCounterRange + 1,  // never fires
    2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80, 64,
    48,   40,   32,   24,   20,  16,  12,  10,  8,   6,   5,   4,   3,   2,  1,
};
constexpr int kCounterOffsets[32] = {
    1,   0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
    0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 0,   0,
};

int clamp16(int v) { return std::clamp(v, -32768, 32767); }

}  // namespace

void Dsp::power() {
  regs_.fill(0);
  reset();
}

void Dsp::reset() {
  regs_[kFlg] = 0xE0;
  for (int i = 0; i < 8; ++i) voices_[i] = Voice{};
  phase_ = 0;
  counter_ = 0;
  noise_ = 0x4000;
  every_other_sample_ = true;
  kon_ = new_kon_ = 0;
  endx_buf_ = envx_buf_ = outx_buf_ = 0;
  for (auto& h : echo_hist_) h[0] = h[1] = 0;
  echo_hist_pos_ = 0;
  echo_offset_ = echo_length_ = 0;
  t_pmon_ = t_non_ = t_eon_ = t_dir_ = t_koff_ = t_srcn_ = t_esa_ = t_echo_enabled_ = 0;
  t_adsr0_ = t_brr_header_ = t_brr_byte_ = t_looped_ = 0;
  t_dir_addr_ = t_brr_next_addr_ = t_pitch_ = t_output_ = t_echo_ptr_ = 0;
  t_main_out_[0] = t_main_out_[1] = t_echo_out_[0] = t_echo_out_[1] = t_echo_in_[0] = t_echo_in_[1] = 0;
  out_.clear();
}

void Dsp::load_regs(const u8* regs) {
  for (int i = 0; i < 128; ++i) regs_[i] = regs[i];
  new_kon_ = regs_[kKon];
  endx_buf_ = regs_[kEndx];
}

void Dsp::write(u8 addr, u8 value) {
  addr &= 0x7F;
  regs_[addr] = value;
  switch (addr & 0x0F) {
    case kEnvx: envx_buf_ = value; break;  // (a write wins over the voice's next update)
    case kOutx: outx_buf_ = value; break;
    case 0x0C:
      if (addr == kKon) new_kon_ = value;
      if (addr == kEndx) {  // any write clears it
        endx_buf_ = 0;
        regs_[kEndx] = 0;
      }
      break;
    default: break;
  }
}

// ---- the sample's 32 steps --------------------------------------------------------

void Dsp::step() {
  switch (phase_) {
    case 0: v5(0); v2(1); break;
    case 1: v6(0); v3(1); break;
    case 2: v7_v4_v1(0); break;
    case 3: v8_v5_v2(0); break;
    case 4: v9_v6_v3(0); break;
    case 5: v7_v4_v1(1); break;
    case 6: v8_v5_v2(1); break;
    case 7: v9_v6_v3(1); break;
    case 8: v7_v4_v1(2); break;
    case 9: v8_v5_v2(2); break;
    case 10: v9_v6_v3(2); break;
    case 11: v7_v4_v1(3); break;
    case 12: v8_v5_v2(3); break;
    case 13: v9_v6_v3(3); break;
    case 14: v7_v4_v1(4); break;
    case 15: v8_v5_v2(4); break;
    case 16: v9_v6_v3(4); break;
    case 17: v1(0); v7(5); v4(6); break;
    case 18: v8_v5_v2(5); break;
    case 19: v9_v6_v3(5); break;
    case 20: v1(1); v7(6); v4(7); break;
    case 21: v8(6); v5(7); v2(0); break;
    case 22: v3a(0); v9(6); v6(7); echo22(); break;
    case 23: v7(7); echo23(); break;
    case 24: v8(7); echo24(); break;
    case 25: v3b(0); v9(7); echo25(); break;
    case 26: echo26(); break;
    case 27: misc27(); echo27(); break;
    case 28: misc28(); echo28(); break;
    case 29: misc29(); echo29(); break;
    case 30: misc30(); v3c(0); echo30(); break;
    case 31: v4(0); v1(2); break;
    default: break;
  }
  phase_ = (phase_ + 1) & 31;
}

// ---- voices ------------------------------------------------------------------------

// V1: the directory entry's address; the next voice's sample number.
void Dsp::v1(int v) {
  t_dir_addr_ = t_dir_ * 0x100 + t_srcn_ * 4;
  t_srcn_ = vreg(v, kSrcn);
}

// V2: the sample's start (during key-on) or loop address; ADSR1; pitch low.
void Dsp::v2(int v) {
  const int entry = t_dir_addr_ + (voices_[v].kon_delay ? 0 : 2);
  t_brr_next_addr_ = ram_[entry & 0xFFFF] | ram_[(entry + 1) & 0xFFFF] << 8;
  t_adsr0_ = vreg(v, kAdsr0);
  t_pitch_ = vreg(v, kPitchL);
}

void Dsp::v3a(int v) { t_pitch_ += (vreg(v, kPitchH) & 0x3F) << 8; }

// V3b: the BRR block's header and the next byte of data.
void Dsp::v3b(int v) {
  const Voice& vo = voices_[v];
  t_brr_byte_ = ram_[(vo.brr_addr + vo.brr_offset) & 0xFFFF];
  t_brr_header_ = ram_[vo.brr_addr & 0xFFFF];
}

// V3c: pitch modulation, key-on start-up, interpolation, noise, the envelope.
void Dsp::v3c(int v) {
  Voice& vo = voices_[v];
  const int vbit = 1 << v;
  if (t_pmon_ & vbit) t_pitch_ += ((t_output_ >> 5) * t_pitch_) >> 10;  // (by the previous voice's output)

  if (vo.kon_delay) {
    if (vo.kon_delay == 5) {  // start decoding at the sample's start, next sample
      vo.brr_addr = t_brr_next_addr_;
      vo.brr_offset = 1;
      vo.buf_pos = 0;
      t_brr_header_ = 0;  // (this sample's header is ignored)
    }
    vo.env = 0;  // no envelope during key-on
    vo.hidden_env = 0;
    vo.interp_pos = 0;  // BRR decoding only in the last three samples of the five
    if (--vo.kon_delay & 3) vo.interp_pos = 0x4000;
    t_pitch_ = 0;  // nor pitch
  }

  int output = interpolate(vo);
  if (t_non_ & vbit) output = s16(noise_ * 2);
  t_output_ = ((output * vo.env) >> 11) & ~1;
  vo.t_envx_out = u8(vo.env >> 4);

  // Soft reset, or a block marked "end without loop": silence at once.
  if ((regs_[kFlg] & 0x80) || (t_brr_header_ & 3) == 1) {
    vo.env_mode = Release;
    vo.env = 0;
  }
  if (every_other_sample_) {
    if (t_koff_ & vbit) vo.env_mode = Release;
    if (kon_ & vbit) {
      vo.kon_delay = 5;
      vo.env_mode = Attack;
    }
  }
  if (!vo.kon_delay) run_envelope(vo);
}

// V4: decode the next four samples when due; advance by the pitch; output left.
void Dsp::v4(int v) {
  Voice& vo = voices_[v];
  t_looped_ = 0;
  if (vo.interp_pos >= 0x4000) {
    decode_brr(vo);
    if ((vo.brr_offset += 2) >= kBrrBlock) {
      vo.brr_addr = (vo.brr_addr + kBrrBlock) & 0xFFFF;
      if (t_brr_header_ & 1) {  // the block's "end": loop
        vo.brr_addr = t_brr_next_addr_;
        t_looped_ = u8(1 << v);
      }
      vo.brr_offset = 1;
    }
  }
  vo.interp_pos = (vo.interp_pos & 0x3FFF) + t_pitch_;
  if (vo.interp_pos > 0x7FFF) vo.interp_pos = 0x7FFF;  // (pitch modulation can run ahead)
  voice_output(v, 0);
}

// V5: output right; ENDX (set on loop, cleared when key-on starts).
void Dsp::v5(int v) {
  voice_output(v, 1);
  int endx = regs_[kEndx] | t_looped_;
  if (voices_[v].kon_delay == 5) endx &= ~(1 << v);
  endx_buf_ = u8(endx);
}

void Dsp::v6(int) { outx_buf_ = u8(t_output_ >> 8); }

void Dsp::v7(int v) {
  regs_[kEndx] = endx_buf_;
  envx_buf_ = voices_[v].t_envx_out;
}

void Dsp::v8(int v) { vreg(v, kOutx) = outx_buf_; }
void Dsp::v9(int v) { vreg(v, kEnvx) = envx_buf_; }

void Dsp::voice_output(int v, int ch) {
  const int amp = (t_output_ * s8(vreg(v, kVolL + ch))) >> 7;
  t_main_out_[ch] = clamp16(t_main_out_[ch] + amp);
  if (t_eon_ & (1 << v)) t_echo_out_[ch] = clamp16(t_echo_out_[ch] + amp);
}

void Dsp::decode_brr(Voice& v) {
  // Four 4-bit samples: this step's byte and the next.
  int nybbles = t_brr_byte_ << 8 | ram_[(v.brr_addr + v.brr_offset + 1) & 0xFFFF];
  const int header = t_brr_header_;
  const int shift = header >> 4, filter = header & 0x0C;
  int* pos = &v.buf[v.buf_pos];
  if ((v.buf_pos += 4) >= 12) v.buf_pos = 0;
  for (int i = 0; i < 4; ++i, ++pos, nybbles <<= 4) {
    int s = s16(nybbles) >> 12;  // sign-extended
    s = (s << shift) >> 1;
    if (shift >= 0xD) s = s < 0 ? -0x800 : 0;  // (invalid shifts)
    const int p1 = pos[12 - 1];
    const int p2 = pos[12 - 2] >> 1;
    if (filter >= 8) {
      s += p1;
      s -= p2;
      if (filter == 8) {  // s + p1 * 0.953125 - p2 * 0.46875
        s += p2 >> 4;
        s += (p1 * -3) >> 6;
      } else {  // s + p1 * 0.8984375 - p2 * 0.40625
        s += (p1 * -13) >> 7;
        s += (p2 * 3) >> 4;
      }
    } else if (filter) {  // s + p1 * 0.46875
      s += p1 >> 1;
      s += (-p1) >> 5;
    }
    s = s16(clamp16(s) * 2);  // (15 bits, wrapped into 16)
    pos[12] = pos[0] = s;
  }
}

int Dsp::interpolate(const Voice& v) const {
  const int offset = (v.interp_pos >> 4) & 0xFF;
  const s16* fwd = kGauss + 255 - offset;
  const s16* rev = kGauss + offset;
  const int* in = &v.buf[(v.interp_pos >> 12) + v.buf_pos];
  int out = (fwd[0] * in[0]) >> 11;
  out += (fwd[256] * in[1]) >> 11;
  out += (rev[256] * in[2]) >> 11;
  out = s16(out);  // (the first three wrap)
  out += (rev[0] * in[3]) >> 11;
  return clamp16(out) & ~1;
}

bool Dsp::counter_fires(int rate) const {
  return (unsigned(counter_) + unsigned(kCounterOffsets[rate])) % unsigned(kCounterRates[rate]) == 0;
}

void Dsp::run_envelope(Voice& v) {
  int env = v.env;
  if (v.env_mode == Release) {  // -8 every sample
    env -= 8;
    v.env = env < 0 ? 0 : env;
    return;
  }
  int rate;
  int data = vreg(int(&v - voices_), kAdsr1);
  if (t_adsr0_ & 0x80) {  // ADSR
    if (v.env_mode >= Decay) {
      --env;
      env -= env >> 8;
      rate = data & 0x1F;
      if (v.env_mode == Decay) rate = ((t_adsr0_ >> 3) & 0x0E) + 0x10;
    } else {  // attack
      rate = (t_adsr0_ & 0x0F) * 2 + 1;
      env += rate < 31 ? 0x20 : 0x400;
    }
  } else {  // GAIN
    data = vreg(int(&v - voices_), kGain);
    const int mode = data >> 5;
    if (mode < 4) {  // direct
      env = data * 0x10;
      rate = 31;
    } else {
      rate = data & 0x1F;
      if (mode == 4) {  // linear decrease
        env -= 0x20;
      } else if (mode < 6) {  // exponential decrease
        --env;
        env -= env >> 8;
      } else {  // linear increase; mode 7 bends at 3/4
        env += 0x20;
        if (mode > 6 && unsigned(v.hidden_env) >= 0x600) env += 0x8 - 0x20;
      }
    }
  }
  if ((env >> 8) == (data >> 5) && v.env_mode == Decay) v.env_mode = Sustain;  // the sustain level
  v.hidden_env = env;
  if (unsigned(env) > 0x7FF) {  // (unsigned: a linear decrease below 0 lands here too)
    env = env < 0 ? 0 : 0x7FF;
    if (v.env_mode == Attack) v.env_mode = Decay;
  }
  if (counter_fires(rate)) v.env = env;
}

// ---- echo ----------------------------------------------------------------------------

int Dsp::fir(int tap, int ch) const {
  return (echo_hist_[echo_hist_pos_ + tap + 1][ch] * s8(regs_[kFir + tap * 0x10])) >> 6;
}

void Dsp::echo_read(int ch) {
  const int a = t_echo_ptr_ + ch * 2;
  const int s = s16(ram_[a & 0xFFFF] | ram_[(a + 1) & 0xFFFF] << 8);
  echo_hist_[echo_hist_pos_][ch] = echo_hist_[echo_hist_pos_ + 8][ch] = s >> 1;
}

void Dsp::echo_write(int ch) {
  if (!(t_echo_enabled_ & 0x20)) {
    const int a = t_echo_ptr_ + ch * 2;
    ram_[a & 0xFFFF] = u8(t_echo_out_[ch]);
    ram_[(a + 1) & 0xFFFF] = u8(t_echo_out_[ch] >> 8);
  }
  t_echo_out_[ch] = 0;
}

int Dsp::echo_output(int ch) const {
  const int out = s16((t_main_out_[ch] * s8(regs_[kMvolL + ch * 0x10])) >> 7) +
                  s16((t_echo_in_[ch] * s8(regs_[kEvolL + ch * 0x10])) >> 7);
  return clamp16(out);
}

void Dsp::echo22() {
  if (++echo_hist_pos_ >= 8) echo_hist_pos_ = 0;
  t_echo_ptr_ = (t_esa_ * 0x100 + echo_offset_) & 0xFFFF;
  echo_read(0);
  t_echo_in_[0] = fir(0, 0);
  t_echo_in_[1] = fir(0, 1);
}

void Dsp::echo23() {
  t_echo_in_[0] += fir(1, 0) + fir(2, 0);
  t_echo_in_[1] += fir(1, 1) + fir(2, 1);
  echo_read(1);
}

void Dsp::echo24() {
  t_echo_in_[0] += fir(3, 0) + fir(4, 0) + fir(5, 0);
  t_echo_in_[1] += fir(3, 1) + fir(4, 1) + fir(5, 1);
}

void Dsp::echo25() {
  for (int ch = 0; ch < 2; ++ch) {
    int s = s16(t_echo_in_[ch] + fir(6, ch));  // (wraps before the last tap)
    s += s16(fir(7, ch));
    t_echo_in_[ch] = clamp16(s) & ~1;
  }
}

void Dsp::echo26() {
  t_main_out_[0] = echo_output(0);  // (left, kept for the next step)
  for (int ch = 0; ch < 2; ++ch) {
    const int s = t_echo_out_[ch] + s16((t_echo_in_[ch] * s8(regs_[kEfb])) >> 7);
    t_echo_out_[ch] = clamp16(s) & ~1;
  }
}

void Dsp::echo27() {
  int l = t_main_out_[0];
  int r = echo_output(1);
  t_main_out_[0] = t_main_out_[1] = 0;
  if (regs_[kFlg] & 0x40) l = r = 0;  // muted
  out_.push_back(s16(l));
  out_.push_back(s16(r));
}

void Dsp::echo28() { t_echo_enabled_ = regs_[kFlg]; }

void Dsp::echo29() {
  t_esa_ = regs_[kEsa];
  if (!echo_offset_) echo_length_ = (regs_[kEdl] & 0x0F) * 0x800;
  echo_offset_ += 4;
  if (echo_offset_ >= echo_length_) echo_offset_ = 0;
  echo_write(0);
  t_echo_enabled_ = regs_[kFlg];
}

void Dsp::echo30() { echo_write(1); }

// ---- per-sample globals ------------------------------------------------------------------

void Dsp::misc27() { t_pmon_ = regs_[kPmon] & 0xFE; }  // (voice 0 cannot be modulated)

void Dsp::misc28() {
  t_non_ = regs_[kNon];
  t_eon_ = regs_[kEon];
  t_dir_ = regs_[kDir];
}

void Dsp::misc29() {
  every_other_sample_ = !every_other_sample_;
  if (every_other_sample_) new_kon_ &= u8(~kon_);  // KON clears once taken
}

void Dsp::misc30() {
  if (every_other_sample_) {
    kon_ = new_kon_;
    t_koff_ = regs_[kKoff];
  }
  if (--counter_ < 0) counter_ = kCounterRange - 1;
  if (counter_fires(regs_[kFlg] & 0x1F)) {  // noise: a 15-bit LFSR at the FLG rate
    const int feedback = (noise_ << 13) ^ (noise_ << 14);
    noise_ = (feedback & 0x4000) ^ (noise_ >> 1);
  }
}

void Dsp::serialize(Archive& ar) {
  ar.io(regs_);
  ar.io(voices_);
  ar.io(phase_);
  ar.io(counter_);
  ar.io(noise_);
  ar.io(every_other_sample_);
  ar.io(kon_);
  ar.io(new_kon_);
  ar.io(endx_buf_);
  ar.io(envx_buf_);
  ar.io(outx_buf_);
  ar.io(echo_hist_);
  ar.io(echo_hist_pos_);
  ar.io(echo_offset_);
  ar.io(echo_length_);
  ar.io(t_pmon_);
  ar.io(t_non_);
  ar.io(t_eon_);
  ar.io(t_dir_);
  ar.io(t_koff_);
  ar.io(t_srcn_);
  ar.io(t_esa_);
  ar.io(t_echo_enabled_);
  ar.io(t_adsr0_);
  ar.io(t_brr_header_);
  ar.io(t_brr_byte_);
  ar.io(t_looped_);
  ar.io(t_dir_addr_);
  ar.io(t_brr_next_addr_);
  ar.io(t_pitch_);
  ar.io(t_output_);
  ar.io(t_echo_ptr_);
  ar.io(t_main_out_);
  ar.io(t_echo_out_);
  ar.io(t_echo_in_);
}

}  // namespace emu::snes
