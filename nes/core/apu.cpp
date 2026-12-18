// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "nes/core/apu.h"

#include <cmath>

namespace emu::nes {

namespace {

constexpr u8 kLengthTable[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                 12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};

// Pulse waveforms, indexed by the sequencer position (which counts down).
constexpr u8 kDutyTable[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0},   // 12.5 %
                                 {0, 1, 1, 0, 0, 0, 0, 0},   // 25 %
                                 {0, 1, 1, 1, 1, 0, 0, 0},   // 50 %
                                 {1, 0, 0, 1, 1, 1, 1, 1}};  // 25 % negated

// NTSC periods in CPU cycles.
constexpr u16 kNoisePeriods[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
constexpr u16 kDmcRates[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};

// Frame sequencer events, in CPU cycles since the sequencer was last reset.
// Mode 0 sets the IRQ flag on its last three cycles; mode 1 never does.
constexpr u32 kStepCycles[2][6] = {{7457, 14913, 22371, 29828, 29829, 29830},
                                   {7457, 14913, 22371, 29829, 37281, 37282}};
enum class Event : u8 { None, Quarter, Half };  // Half implies Quarter
constexpr Event kStepEvents[2][6] = {
    {Event::Quarter, Event::Half, Event::Quarter, Event::None, Event::Half, Event::None},
    {Event::Quarter, Event::Half, Event::Quarter, Event::None, Event::Half, Event::None}};

// The mixer's two resistor networks, as lookup tables (nesdev wiki "APU Mixer").
struct MixTables {
  double pulse[31];
  double tnd[203];
  MixTables() {
    pulse[0] = tnd[0] = 0;
    for (int n = 1; n < 31; ++n) pulse[n] = 95.52 / (8128.0 / n + 100.0);
    for (int n = 1; n < 203; ++n) tnd[n] = 163.67 / (24329.0 / n + 100.0);
  }
};
const MixTables& mix_tables() {
  static const MixTables t;
  return t;
}

double one_pole_hp(double cutoff_hz) {  // y[n] = a * (y[n-1] + x[n] - x[n-1])
  const double rc = 1.0 / (2 * 3.14159265358979323846 * cutoff_hz), dt = 1.0 / Apu::kCpuHz;
  return rc / (rc + dt);
}
double one_pole_lp(double cutoff_hz) {  // y[n] = y[n-1] + b * (x[n] - y[n-1])
  const double rc = 1.0 / (2 * 3.14159265358979323846 * cutoff_hz), dt = 1.0 / Apu::kCpuHz;
  return dt / (rc + dt);
}

}  // namespace

// ---------------------------------------------------------------------------
// Channel units
// ---------------------------------------------------------------------------

void Apu::Envelope::clock() {
  if (start) {
    start = false;
    decay = 15;
    divider = volume;
  } else if (divider == 0) {
    divider = volume;
    if (decay > 0) --decay;
    else if (loop) decay = 15;
  } else {
    --divider;
  }
}

u16 Apu::Pulse::sweep_target() const {
  const int change = period >> sweep_shift;
  // Pulse 1 negates with ones' complement (one less), pulse 2 with two's complement.
  const int target = sweep_negate ? period - change - (second ? 0 : 1) : period + change;
  return static_cast<u16>(target < 0 ? 0 : target);
}

void Apu::Pulse::clock_timer() {
  if (timer == 0) {
    timer = period;
    seq = static_cast<u8>((seq - 1) & 7);
  } else {
    --timer;
  }
}

void Apu::Pulse::clock_sweep() {
  // The target is computed continuously; it mutes the channel even while the
  // sweep is disabled (so periods >= $400 with shift 0 are silent).
  if (sweep_divider == 0 && sweep_enabled && sweep_shift > 0 && !muted()) period = sweep_target();
  if (sweep_divider == 0 || sweep_reload) {
    sweep_divider = sweep_period;
    sweep_reload = false;
  } else {
    --sweep_divider;
  }
}

u8 Apu::Pulse::output() const {
  if (length == 0 || muted() || !kDutyTable[duty][seq]) return 0;
  return env.output();
}

void Apu::TriangleCh::clock_timer() {
  if (timer == 0) {
    timer = period;
    if (length > 0 && linear > 0) seq = static_cast<u8>((seq + 1) & 31);  // otherwise it holds its level: no click
  } else {
    --timer;
  }
}

void Apu::TriangleCh::clock_linear() {
  if (linear_reload_flag) linear = linear_reload;
  else if (linear > 0) --linear;
  if (!control) linear_reload_flag = false;
}

u8 Apu::TriangleCh::output() const { return seq < 16 ? static_cast<u8>(15 - seq) : static_cast<u8>(seq - 16); }

void Apu::NoiseCh::clock_timer() {
  if (timer == 0) {
    timer = period;
    const u16 feedback = (shift ^ (shift >> (mode ? 6 : 1))) & 1;
    shift = static_cast<u16>((shift >> 1) | (feedback << 14));
  } else {
    --timer;
  }
}

void Apu::DmcCh::restart() {
  address = sample_address;
  bytes_left = sample_length;
}

// Clocked once per APU cycle (every other CPU cycle); `rate` is in CPU cycles.
// `now` is the index of the current CPU cycle.
void Apu::DmcCh::clock_timer(u64 now) {
  if (timer > 0) {
    --timer;
    return;
  }
  timer = static_cast<u16>(rate / 2 - 1);
  if (!silence) {
    if (shift & 1) {
      if (level <= 125) level = static_cast<u8>(level + 2);
    } else if (level >= 2) {
      level = static_cast<u8>(level - 2);
    }
  }
  shift = static_cast<u8>(shift >> 1);
  if (--bits_left == 0) {
    bits_left = 8;
    silence = buffer_empty;
    if (!buffer_empty) {
      shift = buffer;
      buffer_empty = true;  // the reader asks for the next byte: a reload DMA,
      dma_due = (now + 1) | 1;  // whose halt is attempted on the next put (odd) cycle
    }
  }
}

void Apu::dmc_dma_complete(u8 value) {
  dmc_.buffer = value;
  dmc_.buffer_empty = false;
  dmc_.address = dmc_.address == 0xFFFF ? 0x8000 : static_cast<u16>(dmc_.address + 1);
  if (--dmc_.bytes_left == 0) {
    if (dmc_.loop) dmc_.restart();
    else if (dmc_.irq_enabled) dmc_.irq = true;
  }
}

// ---------------------------------------------------------------------------
// APU
// ---------------------------------------------------------------------------

Apu::Apu() {
  pulse2_.second = true;
  hp90_a_ = one_pole_hp(90);
  hp440_a_ = one_pole_hp(440);
  lp_a_ = one_pole_lp(14000);
  resampler_.configure(kCpuHz, kOutputHz);
  power_on();
}

void Apu::power_on() {
  pulse1_ = Pulse{};
  pulse2_ = Pulse{};
  pulse2_.second = true;
  triangle_ = TriangleCh{};
  noise_ = NoiseCh{};
  noise_.period = kNoisePeriods[0] / 2 - 1;
  dmc_ = DmcCh{};
  dmc_.rate = kDmcRates[0];
  odd_cycle_ = false;
  cycle_ = 0;
  five_step_ = irq_inhibit_ = frame_irq_ = false;
  frame_cycle_ = 0;
  step_ = 0;
  write_pending_ = false;
  write_delay_ = 0;
  // The triangle rests at level 15, so the mixer idles at a DC offset. Start the
  // filters as if they had settled on it: no pop when a game is loaded.
  hp90_out_ = hp440_prev_in_ = hp440_out_ = lp_out_ = 0;
  hp90_prev_in_ = mixer_output();
}

void Apu::reset() {
  // Like writing $00 to $4015; the frame counter restarts in its last mode.
  write(0x4015, 0, 0);
  frame_irq_ = false;
  frame_cycle_ = 0;
  step_ = 0;
  write_pending_ = false;
}

void Apu::clock_quarter_frame() {
  pulse1_.env.clock();
  pulse2_.env.clock();
  noise_.env.clock();
  triangle_.clock_linear();
}

void Apu::clock_half_frame() {
  // Length counters stop while their halt flag (= envelope loop / linear control) is set.
  if (!pulse1_.env.loop && pulse1_.length > 0) --pulse1_.length;
  if (!pulse2_.env.loop && pulse2_.length > 0) --pulse2_.length;
  if (!triangle_.control && triangle_.length > 0) --triangle_.length;
  if (!noise_.env.loop && noise_.length > 0) --noise_.length;
  pulse1_.clock_sweep();
  pulse2_.clock_sweep();
}

void Apu::tick() {
  ++frame_cycle_;
  const int mode = five_step_ ? 1 : 0;
  if (frame_cycle_ == kStepCycles[mode][step_]) {
    if (mode == 0 && step_ >= 3 && !irq_inhibit_) frame_irq_ = true;
    const Event e = kStepEvents[mode][step_];
    if (e != Event::None) clock_quarter_frame();
    if (e == Event::Half) clock_half_frame();
    if (++step_ == 6) {
      step_ = 0;
      frame_cycle_ = 0;
    }
  }

  if (write_pending_ && --write_delay_ == 0) {
    write_pending_ = false;
    five_step_ = write_five_step_;
    frame_cycle_ = 0;
    step_ = 0;
    if (five_step_) {  // 5-step mode clocks everything immediately
      clock_quarter_frame();
      clock_half_frame();
    }
  }

  ++cycle_;
  triangle_.clock_timer();
  if (odd_cycle_) {
    pulse1_.clock_timer();
    pulse2_.clock_timer();
    noise_.clock_timer();
    dmc_.clock_timer(cycle_ - 1);
  }
  odd_cycle_ = !odd_cycle_;

  output_sample();
}

double Apu::mix(int pulse1, int pulse2, int triangle, int noise, int dmc) {
  const MixTables& t = mix_tables();
  return t.pulse[pulse1 + pulse2] + t.tnd[3 * triangle + 2 * noise + dmc];
}

double Apu::mixer_output() const {
  return mix(pulse1_.output(), pulse2_.output(), triangle_.output(), noise_.output(), dmc_.level);
}

u8 Apu::channel_output(Channel ch) const {
  switch (ch) {
    case Pulse1: return pulse1_.output();
    case Pulse2: return pulse2_.output();
    case Triangle: return triangle_.output();
    case Noise: return noise_.output();
    default: return dmc_.level;
  }
}

void Apu::output_sample() {
  const double x = mixer_output();
  hp90_out_ = hp90_a_ * (hp90_out_ + x - hp90_prev_in_);
  hp90_prev_in_ = x;
  hp440_out_ = hp440_a_ * (hp440_out_ + hp90_out_ - hp440_prev_in_);
  hp440_prev_in_ = hp90_out_;
  lp_out_ += lp_a_ * (hp440_out_ - lp_out_);
  resampler_.push(lp_out_);
}

void Apu::write(u16 addr, u8 value, u64 cpu_cycle) {
  auto pulse_write = [&](Pulse& p, unsigned reg) {
    switch (reg) {
      case 0:
        p.duty = static_cast<u8>(value >> 6);
        p.env.loop = (value & 0x20) != 0;  // also halts the length counter
        p.env.constant = (value & 0x10) != 0;
        p.env.volume = static_cast<u8>(value & 0x0F);
        break;
      case 1:
        p.sweep_enabled = (value & 0x80) != 0;
        p.sweep_period = static_cast<u8>((value >> 4) & 7);
        p.sweep_negate = (value & 0x08) != 0;
        p.sweep_shift = static_cast<u8>(value & 7);
        p.sweep_reload = true;
        break;
      case 2: p.period = static_cast<u16>((p.period & 0x700) | value); break;
      default:
        p.period = static_cast<u16>((p.period & 0xFF) | ((value & 7) << 8));
        if (p.enabled) p.length = kLengthTable[value >> 3];
        p.seq = 0;
        p.env.start = true;
        break;
    }
  };

  switch (addr) {
    case 0x4000: case 0x4001: case 0x4002: case 0x4003: pulse_write(pulse1_, addr & 3); break;
    case 0x4004: case 0x4005: case 0x4006: case 0x4007: pulse_write(pulse2_, addr & 3); break;
    case 0x4008:
      triangle_.control = (value & 0x80) != 0;  // also halts the length counter
      triangle_.linear_reload = static_cast<u8>(value & 0x7F);
      break;
    case 0x400A: triangle_.period = static_cast<u16>((triangle_.period & 0x700) | value); break;
    case 0x400B:
      triangle_.period = static_cast<u16>((triangle_.period & 0xFF) | ((value & 7) << 8));
      if (triangle_.enabled) triangle_.length = kLengthTable[value >> 3];
      triangle_.linear_reload_flag = true;
      break;
    case 0x400C:
      noise_.env.loop = (value & 0x20) != 0;
      noise_.env.constant = (value & 0x10) != 0;
      noise_.env.volume = static_cast<u8>(value & 0x0F);
      break;
    case 0x400E:
      noise_.mode = (value & 0x80) != 0;
      noise_.period = static_cast<u16>(kNoisePeriods[value & 0x0F] / 2 - 1);  // in APU (half-rate) cycles
      break;
    case 0x400F:
      if (noise_.enabled) noise_.length = kLengthTable[value >> 3];
      noise_.env.start = true;
      break;
    case 0x4010:
      dmc_.irq_enabled = (value & 0x80) != 0;
      dmc_.loop = (value & 0x40) != 0;
      dmc_.rate = kDmcRates[value & 0x0F];
      if (!dmc_.irq_enabled) dmc_.irq = false;
      break;
    case 0x4011: dmc_.level = static_cast<u8>(value & 0x7F); break;
    case 0x4012: dmc_.sample_address = static_cast<u16>(0xC000 + value * 64); break;
    case 0x4013: dmc_.sample_length = static_cast<u16>(value * 16 + 1); break;
    case 0x4015:
      pulse1_.enabled = (value & 0x01) != 0;
      pulse2_.enabled = (value & 0x02) != 0;
      triangle_.enabled = (value & 0x04) != 0;
      noise_.enabled = (value & 0x08) != 0;
      if (!pulse1_.enabled) pulse1_.length = 0;
      if (!pulse2_.enabled) pulse2_.length = 0;
      if (!triangle_.enabled) triangle_.length = 0;
      if (!noise_.enabled) noise_.length = 0;
      dmc_.irq = false;
      if (!(value & 0x10)) {
        dmc_.bytes_left = 0;
      } else if (dmc_.bytes_left == 0) {
        dmc_.restart();
        // Load DMA: halt attempted on the get (even) cycle among the 3rd and 4th
        // cycles after this write (whose index is cpu_cycle - 1).
        const u64 w = cpu_cycle - 1;
        dmc_.dma_due = ((w + 3) & 1) == 0 ? w + 3 : w + 4;
      }
      break;
    case 0x4017:
      irq_inhibit_ = (value & 0x40) != 0;
      if (irq_inhibit_) frame_irq_ = false;
      write_pending_ = true;
      write_five_step_ = (value & 0x80) != 0;
      write_delay_ = (cpu_cycle & 1) ? 4 : 3;  // odd cycle: 4 (the opposite fails blargg 4-irq_and_dma)
      break;
    default:
      break;
  }
}

u8 Apu::peek_status() const {
  u8 v = 0;
  if (pulse1_.length > 0) v |= 0x01;
  if (pulse2_.length > 0) v |= 0x02;
  if (triangle_.length > 0) v |= 0x04;
  if (noise_.length > 0) v |= 0x08;
  if (dmc_.bytes_left > 0) v |= 0x10;
  if (frame_irq_) v |= 0x40;
  if (dmc_.irq) v |= 0x80;
  return v;
}

u8 Apu::read_status() {
  const u8 v = peek_status();
  frame_irq_ = false;
  return v;
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------

void Apu::Envelope::serialize(Archive& ar) {
  ar.io(start);
  ar.io(loop);
  ar.io(constant);
  ar.io(volume);
  ar.io(divider);
  ar.io(decay);
}

void Apu::Pulse::serialize(Archive& ar) {
  ar.io(enabled);
  ar.io(length);
  env.serialize(ar);
  ar.io(duty);
  ar.io(seq);
  ar.io(period);
  ar.io(timer);
  ar.io(sweep_enabled);
  ar.io(sweep_negate);
  ar.io(sweep_reload);
  ar.io(sweep_period);
  ar.io(sweep_shift);
  ar.io(sweep_divider);
}

void Apu::TriangleCh::serialize(Archive& ar) {
  ar.io(enabled);
  ar.io(length);
  ar.io(control);
  ar.io(linear_reload_flag);
  ar.io(linear_reload);
  ar.io(linear);
  ar.io(seq);
  ar.io(period);
  ar.io(timer);
}

void Apu::NoiseCh::serialize(Archive& ar) {
  ar.io(enabled);
  ar.io(length);
  env.serialize(ar);
  ar.io(mode);
  ar.io(period);
  ar.io(timer);
  ar.io(shift);
}

void Apu::DmcCh::serialize(Archive& ar) {
  ar.io(irq_enabled);
  ar.io(loop);
  ar.io(irq);
  ar.io(rate);
  ar.io(timer);
  ar.io(level);
  ar.io(sample_address);
  ar.io(sample_length);
  ar.io(address);
  ar.io(bytes_left);
  ar.io(buffer);
  ar.io(buffer_empty);
  ar.io(shift);
  ar.io(bits_left);
  ar.io(silence);
  ar.io(dma_due);
}

void Apu::serialize(Archive& ar) {
  pulse1_.serialize(ar);
  pulse2_.serialize(ar);
  triangle_.serialize(ar);
  noise_.serialize(ar);
  dmc_.serialize(ar);
  ar.io(odd_cycle_);
  ar.io(cycle_);
  ar.io(five_step_);
  ar.io(irq_inhibit_);
  ar.io(frame_irq_);
  ar.io(frame_cycle_);
  ar.io(step_);
  ar.io(write_pending_);
  ar.io(write_delay_);
  ar.io(write_five_step_);
}

}  // namespace emu::nes
