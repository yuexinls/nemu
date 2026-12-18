// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// The interface every console core exposes to frontends and test harnesses
// (version 2, Milestone 10). Keeping it identical across consoles means one
// frontend, one regression runner and one save-state mechanism serve the whole
// series. Nothing in here knows about windows, files or threads: a core is a
// pure machine that the host feeds and drains.
#include <array>
#include <string>
#include <vector>

#include "common/types.h"

namespace emu {

// ---- what the core is ------------------------------------------------------
struct SystemInfo {
  std::string id;                       // stable, lowercase: "nes"; used in file names and save states
  std::string name;                     // for people: "Nintendo Entertainment System"
  std::vector<std::string> extensions;  // lowercase, without the dot: {"nes"}
  // The shape of one pixel of the display size on the TVs of the time
  // (width / height): NES 8:7. Frontends may offer it as "TV shape"; 1 = square.
  double pixel_aspect = 1.0;
};

// ---- video -----------------------------------------------------------------
struct VideoFrame {
  const u32* pixels = nullptr;  // 0x00RRGGBB
  int width = 0;                // pixels per row of the picture
  int height = 0;
  int pitch = 0;                // pixels from one row's start to the next (>= width)
  // The size the picture is meant to be shown at, in square display units.
  // Usually width x height. A console that switches to a doubled resolution
  // within the same screen area (the SNES's 512-wide and interlaced modes)
  // keeps the display size, so the picture does not jump in size.
  int display_width = 0;
  int display_height = 0;
};

// ---- input -----------------------------------------------------------------
// The frontend's virtual controller. Physical keys, buttons and sticks are
// bound to roles; each console input names the roles that drive it. That is
// all a frontend needs to know to map any controller to any console.
enum class Role : u8 {
  None,
  // buttons
  Up, Down, Left, Right, A, B, X, Y, L, R, L2, R2, L3, R3, Start, Select,
  // axes: -32768 (left / up) .. 32767 (right / down)
  StickX, StickY, Stick2X, Stick2Y,
  Count_
};
constexpr bool is_axis(Role r) { return r >= Role::StickX && r < Role::Count_; }

struct InputDesc {
  std::string name;          // "A", "Up", "Stick X"
  bool axis = false;         // false: a button (0 or 1)
  std::vector<Role> roles;   // any of them drives it; the first is the natural one
};

struct DeviceDesc {
  std::string id;            // stable: "nes_pad"
  std::string name;          // "Standard controller"
  std::vector<InputDesc> inputs;  // at most InputState::kMax
};

struct PortDesc {
  std::string name;                 // "Port 1"
  std::vector<DeviceDesc> devices;  // what can be plugged in; [0] is plugged by default
};

// One port's state: values[i] belongs to the plugged device's inputs[i].
struct InputState {
  static constexpr int kMax = 32;
  std::array<s16, kMax> values{};
  bool button(int i) const { return values[static_cast<size_t>(i)] != 0; }
};

// ---- memory ----------------------------------------------------------------
// Live views of the machine's memories, valid until the next load(). Frontends
// keep `persistent` ones (battery-backed saves) in files named
// "<game>.<file_ext>"; achievement and debugger tools read the rest.
struct MemoryRegion {
  std::string id;            // stable: "prg_ram"
  std::string name;          // "Cartridge RAM"
  u8* data = nullptr;
  size_t size = 0;
  bool persistent = false;   // battery-backed: survives power-off
  std::string file_ext;      // for persistent regions: "sav", "eep"...
  bool mapped = false;       // visible to the console's CPU at `address`
  u32 address = 0;
};

// ---- options ---------------------------------------------------------------
// Settings a frontend can show without knowing the console.
struct OptionDesc {
  std::string id;                    // stable: "mmc3_irq"
  std::string name;                  // "MMC3 IRQ behaviour"
  std::vector<std::string> choices;  // shown in order
  int value = 0;                     // index into choices
  bool needs_reload = false;         // takes effect at the next load()
};

class Console {
 public:
  virtual ~Console() = default;

  virtual const SystemInfo& system() const = 0;

  // Parses the image and power-cycles the machine. On failure returns false,
  // fills `error` and leaves the previous game (if any) running.
  virtual bool load(const u8* data, size_t size, std::string& error) = 0;
  virtual bool loaded() const = 0;
  virtual void reset() = 0;  // soft reset (the console's reset button)

  virtual void run_frame() = 0;
  virtual double frame_rate() const = 0;  // frames per emulated second
  virtual VideoFrame video() const = 0;

  // Interleaved stereo s16 at audio_sample_rate(). `max_frames` counts stereo
  // pairs. The console keeps producing while it runs; samples not drained are
  // eventually dropped.
  virtual int audio_sample_rate() const = 0;
  virtual size_t drain_audio(s16* dst, size_t max_frames) = 0;
  // Audio/video sync: >1 makes the console produce slightly more samples per
  // emulated second (frontends keep this within about +-0.5%).
  virtual void set_audio_rate_scale(double scale) { (void)scale; }

  virtual std::vector<PortDesc> ports() const = 0;
  // Plugs device `device` (an index into ports()[port].devices). False if
  // there is no such port or device.
  virtual bool plug(int port, int device) {
    return port >= 0 && port < static_cast<int>(ports().size()) && device == 0;
  }
  virtual int plugged(int port) const {
    (void)port;
    return 0;
  }
  virtual void set_input(int port, const InputState& state) = 0;

  // Save states hold the core's own payload; frontends wrap it in a file
  // header (common/state_file.h).
  virtual void save_state(std::vector<u8>& out) = 0;
  virtual bool load_state(const std::vector<u8>& in) = 0;

  virtual std::vector<MemoryRegion> memory_regions() { return {}; }

  // Cheats that change what the CPU reads (the Game Genie's kind): each read of
  // `address` returns `value` instead (with compare >= 0, only while the byte
  // really there equals compare). Replaces the previous set. Returns false if
  // the console has no such hook (an empty set always succeeds). Not saved in
  // states. Cheats that write RAM need nothing from the core: the frontend
  // writes them through memory_regions().
  struct ReadPatch {
    u32 address = 0;
    u8 value = 0;
    int compare = -1;
    bool operator==(const ReadPatch&) const = default;
  };
  virtual bool set_read_patches(const std::vector<ReadPatch>& patches) { return patches.empty(); }

  // Where the player keeps firmware the console's games may need (the SNES's
  // DSP chips: dsp1b.rom...). Before load(); cores that need none ignore it.
  virtual void set_firmware_dir(const std::string& dir) { (void)dir; }
  // The time a cartridge clock starts from at the next load(), as seconds
  // since 1970 (local time), instead of the host's: for runs that must replay
  // exactly (input recordings). A console without such a clock ignores it.
  virtual void set_clock_time(s64 local_seconds) { (void)local_seconds; }
  virtual void clear_clock_time() {}

  virtual std::vector<OptionDesc> options() const { return {}; }
  virtual bool set_option(const std::string& id, int choice) {
    (void)id, (void)choice;
    return false;
  }
};

// Convenience for frontends: the persistent regions, in order.
inline std::vector<MemoryRegion> persistent_regions(Console& c) {
  std::vector<MemoryRegion> out;
  for (auto& r : c.memory_regions())
    if (r.persistent) out.push_back(r);
  return out;
}

}  // namespace emu
