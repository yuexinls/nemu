// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/session.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include "common/patch.h"
#include "common/state_file.h"
#include "frontend/png.h"
#include "frontend/frame_pacer.h"
#include "frontend/paths.h"
#include "common/version.h"

namespace emu::frontend {

namespace fs = std::filesystem;

namespace {

bool read_file(const std::string& path, std::vector<u8>& out) {
  std::ifstream f(utf8_path(path), std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

bool write_file(const std::string& path, const std::vector<u8>& data) {
  std::error_code ec;
  fs::create_directories(utf8_path(path).parent_path(), ec);  // the data folder's subfolders appear as needed
  std::ofstream f(utf8_path(path), std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  return static_cast<bool>(f);
}

// Writes a temporary file and renames it over the old one, so a crash or a
// full disk mid-write cannot destroy the existing file.
bool write_file_safely(const std::string& path, const std::vector<u8>& data) {
  const std::string tmp = path + ".tmp";
  std::error_code ec;
  if (!write_file(tmp, data) || (fs::rename(utf8_path(tmp), utf8_path(path), ec), ec)) {
    fs::remove(utf8_path(tmp), ec);
    return false;
  }
  return true;
}

u64 period_ns(double frame_rate) {
  return frame_rate > 0 ? static_cast<u64>(1e9 / frame_rate + 0.5) : FramePacer::kNtscFramePeriodNs;
}

}  // namespace

// Battery saves go to disk on a thread of their own: a write can stall for a
// while on a player's machine (antivirus scanning the new file, a synced
// folder), which on the emulation thread freezes the game. The newest data
// for a file replaces an older one still waiting.
class Session::FileWriter {
 public:
  FileWriter() : thread_([this] { run(); }) {}
  ~FileWriter() {  // (writes what is still waiting first)
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stop_ = true;
    }
    cv_.notify_all();
    thread_.join();
  }
  void write(const std::string& path, std::vector<u8> data) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = std::find_if(queue_.begin(), queue_.end(), [&](const auto& j) { return j.first == path; });
      if (it != queue_.end()) it->second = std::move(data);
      else queue_.emplace_back(path, std::move(data));
    }
    cv_.notify_all();
  }
  void wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_.wait(lock, [&] { return queue_.empty() && !busy_; });
  }
  std::vector<std::string> take_failures() {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(failures_, {});
  }

 private:
  void run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
      cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
      if (queue_.empty()) return;  // (stopping, and nothing left)
      auto job = std::move(queue_.front());
      queue_.erase(queue_.begin());
      busy_ = true;
      lock.unlock();
      const bool ok = write_file_safely(job.first, job.second);
      lock.lock();
      busy_ = false;
      if (!ok) failures_.push_back(job.first);
      idle_.notify_all();
    }
  }

  std::mutex mutex_;
  std::condition_variable cv_, idle_;
  std::vector<std::pair<std::string, std::vector<u8>>> queue_;
  std::vector<std::string> failures_;
  bool busy_ = false, stop_ = false;
  std::thread thread_;  // (last: starts once the rest exists)
};

void Session::report_write_failures() {
  for (const std::string& path : writer_->take_failures()) message("Could not write " + file_name(path));
}

Session::Session(AudioOutput& audio, const CoreRegistry& registry, Options options)
    : writer_(std::make_unique<FileWriter>()), audio_(audio), registry_(&registry), options_(std::move(options)) {
  muted_ = options_.mute;
}

Session::Session(AudioOutput& audio, Console& console, Options options)
    : writer_(std::make_unique<FileWriter>()), audio_(audio), console_(&console), options_(std::move(options)) {
  muted_ = options_.mute;
  apply_core_options(console);
  open_audio_for(console);
}

Session::~Session() {
  {
    std::lock_guard<std::mutex> lock(thread_mutex_);
    thread_.reset();
  }  // stops the worker before the saves are written from here
  do_flush_saves();
  writer_->wait();
}

std::string Session::game_name() const { return utf8_string(utf8_path(game_path_).stem()); }

std::string Session::file_name(const std::string& path) { return utf8_string(utf8_path(path).filename()); }

double Session::frame_rate() const {
  return console_ ? console_->frame_rate() : 1e9 / static_cast<double>(FramePacer::kNtscFramePeriodNs);
}

void Session::on_core(const std::function<void(Console&)>& fn) {
  if (!console_) return;
  if (thread_) thread_->call(fn);
  else fn(*console_);
}

void Session::set_core_option(const std::string& id, int choice) {
  bool found = false;
  for (auto& [k, v] : options_.core_options)
    if (k == id) v = choice, found = true;
  if (!found) options_.core_options.emplace_back(id, choice);
  on_core([id, choice](Console& c) { c.set_option(id, choice); });
}

void Session::start_thread() {
  auto t = std::make_unique<EmulationThread>(*console_, [this](Console&, int) {
    apply_ram_cheats();
    pump_audio();
  });
  t->set_frame_input([this](Console& c, std::vector<InputState>& in) { frame_input(c, in); });
  t->set_each_frame([this](Console& c) {
    after_frame(c);
    if (each_frame) each_frame(c);
  });
  t->set_slow_step([this](const std::string& m) {
    if (on_log) on_log(m);
  });
  t->set_frame_ready([this] {
    if (on_frame) on_frame();
  });
  t->set_display_sync(display_sync_);
  {
    std::lock_guard<std::mutex> lock(thread_mutex_);
    thread_ = std::move(t);
  }
  thread_->set_paused(paused_);
  thread_->set_frames_per_step(fast_forward_ ? kFastForwardFactor : 1);
  steps_at_flush_ = 0;
  // Unpaced runs (tests, benchmarks) still give the interface a moment per step.
  thread_->start(options_.pace ? period_ns(console_->frame_rate()) : 1'000'000);
}

void Session::apply_core_options(Console& c) {
  for (const auto& [id, choice] : options_.core_options) c.set_option(id, choice);
}

void Session::open_audio_for(Console& c) {
  const int rate = c.audio_sample_rate();
  if (rate <= 0) {
    audio_open_ = false;
    return;
  }
  if (rate != audio_rate_) {  // (re)open only when the rate changes
    audio_rate_ = rate;
    audio_open_ = audio_.open_audio(rate);
  }
  audio_target_ = static_cast<size_t>(rate * kAudioTargetSeconds);
}

bool Session::load(const std::string& path) { return load_game(path, nullptr); }

bool Session::load_game(const std::string& path, MovieStart* start) {
  // Loading replaces the machine's state wholesale: do it with the worker
  // stopped (it is restarted below, or again if the load fails).
  const bool was_threaded = thread_ != nullptr;
  {
    std::lock_guard<std::mutex> lock(thread_mutex_);
    thread_.reset();
  }
  if (movie_mode() == MovieMode::Recording) finish_recording();  // (a recording in progress is kept)
  movie_mode_ = 0;
  struct Restart {
    Session& s;
    bool on;
    ~Restart() {
      if (on && s.console_ && s.has_game() && !s.thread_) s.start_thread();
    }
  } restart{*this, was_threaded || options_.threaded};
  do_flush_saves();  // the current game's, before it is replaced
  writer_->wait();   // (on disk before anything reads them again)
  std::vector<u8> data;
  if (!read_file(path, data)) {
    error("Cannot open '" + path + "'.");
    return false;
  }
  const std::string file_name = Session::file_name(path);

  // Soft patch beside the game: <stem>.bps or <stem>.ips.
  std::string patched_with;
  for (const char* ext : {".bps", ".ips"}) {
    const std::string patch_path = utf8_string(utf8_path(path).replace_extension(ext));
    std::vector<u8> patch;
    if (!read_file(patch_path, patch)) continue;
    std::string err;
    if (!apply_patch(data, patch, err)) {
      error("Cannot apply '" + Session::file_name(patch_path) + "': " + err);
      return false;
    }
    patched_with = Session::file_name(patch_path);
    break;
  }
  for (const std::string& mod : load_patches_) {  // mods, in order
    std::vector<u8> patch;
    std::string err;
    if (!read_file(mod, patch)) {
      error("Cannot open the mod '" + Session::file_name(mod) + "'.");
      return false;
    }
    if (!apply_patch(data, patch, err)) {
      error("Cannot apply the mod '" + Session::file_name(mod) + "': " + err);
      return false;
    }
    patched_with += (patched_with.empty() ? "" : ", ") + Session::file_name(mod);
  }
  const u32 image_crc = crc32(data.data(), data.size());
  if (start && start->replay && (image_crc != start->movie.image_crc || data.size() != start->movie.image_size)) {
    error("This recording is of another game, another version of it, or other mods (it was made with " +
          start->movie.game_name + ").");
    return false;
  }

  // Pick the console: the fixed one, or the registry's choice (a new core
  // only when the system changes; on failure the old game keeps running).
  Console* target = console_;
  std::unique_ptr<Console> fresh;
  std::string err;
  if (registry_) {
    const CoreEntry* entry = registry_->detect(data.data(), data.size(), file_name, err);
    if (!entry) {
      error("Cannot load '" + file_name + "': " + err);
      return false;
    }
    if (!console_ || console_->system().id != entry->info.id) {
      fresh = entry->create();
      target = fresh.get();
    }
  }
  apply_core_options(*target);
  if (start) {
    target->set_clock_time(start->clock);
    if (start->replay)
      for (const auto& [id, v] : start->movie.core_options) target->set_option(id, v);
  } else {
    target->clear_clock_time();
  }
  target->set_firmware_dir(firmware_dir());
  if (!target->load(data.data(), data.size(), err)) {
    error("Cannot load '" + file_name + "': " + err);
    return false;
  }
  if (fresh) {
    owned_ = std::move(fresh);
    console_ = owned_.get();
  }
  console_->set_read_patches({});  // a new game starts without the old one's cheats
  ram_cheats_.clear();

  game_path_ = path;
  image_crc_ = image_crc;
  image_size_ = data.size();
  paused_ = false;
  if (start && start->replay)  // the recording's controllers
    for (size_t p = 0; p < start->movie.devices.size(); ++p) console_->plug(static_cast<int>(p), start->movie.devices[p]);
  devices_.clear();
  for (const PortDesc& p : console_->ports()) {
    const int d = console_->plugged(static_cast<int>(devices_.size()));
    devices_.push_back(d >= 0 && d < static_cast<int>(p.devices.size()) ? p.devices[static_cast<size_t>(d)]
                                                                         : DeviceDesc{});
  }
  frames_since_check_ = 0;
  open_audio_for(*console_);
  while (console_->drain_audio(audio_buf_.data(), 4096) > 0) {
  }
  audio_.clear_audio();
  frames_run_ = 0;
  saves_frozen_ = start != nullptr;
  if (!start) {
    message("Loaded " + file_name + (patched_with.empty() ? "" : " (patched with " + patched_with + ")"));
    import_beside_game();
    read_saves();
    return true;
  }
  // A clean power-on for a recording or a replay: no battery files read (or
  // written), and the recording armed before the worker starts (frame 0 on).
  saves_.clear();
  movie_frame_ = 0;
  next_checkpoint_ = 0;
  movie_drifted_ = false;
  pending_reset_ = false;
  if (start->replay) {
    movie_ = std::move(start->movie);
    movie_length_ = movie_.frame_count();
    movie_matched_ = false;
    movie_mode_ = static_cast<int>(MovieMode::Playing);
  } else {
    movie_ = Movie{};
    movie_.system_id = console_->system().id;
    movie_.game_name = file_name;
    movie_.image_crc = image_crc;
    movie_.image_size = data.size();
    movie_.clock_time = start->clock;
    for (const OptionDesc& o : console_->options()) movie_.core_options.emplace_back(o.id, o.value);
    for (size_t p = 0; p < devices_.size(); ++p) {
      movie_.devices.push_back(std::max(0, console_->plugged(static_cast<int>(p))));
      movie_.input_counts.push_back(static_cast<int>(devices_[p].inputs.size()));
    }
    movie_.program = std::string("Nukora ") + kNukoraVersion;
    movie_.created = static_cast<u64>(std::time(nullptr));
    movie_.frame_rate = console_->frame_rate();
    movie_length_ = 0;
    movie_mode_ = static_cast<int>(MovieMode::Recording);
  }
  return true;
}

// ---- input recordings ---------------------------------------------------------

u32 Session::state_crc(Console& c) {
  std::vector<u8> s;
  c.save_state(s);
  return crc32(s.data(), s.size());
}

bool Session::record_movie(const std::string& path, const std::string& author) {
  if (!has_game()) {
    message("No game loaded");
    return false;
  }
  MovieStart start;
  const std::string game = game_path_;
  if (!load_game(game, &start)) return false;
  on_core([this, path, author](Console&) {
    movie_path_ = path;
    movie_.author = author;
  });
  message("Recording from power-on (your own saves are left alone)");
  return true;
}

bool Session::play_movie(const std::string& path) {
  if (!has_game()) {
    message("Load the recording's game first");
    return false;
  }
  std::vector<u8> file;
  if (!read_file(path, file)) {
    error("Cannot open '" + Session::file_name(path) + "'.");
    return false;
  }
  MovieStart start;
  start.replay = true;
  std::string err;
  if (!start.movie.parse(file, err)) {
    error("Cannot play '" + Session::file_name(path) + "': " + err);
    return false;
  }
  if (console_ && start.movie.system_id != console_->system().id) {
    error("This recording is of a " + start.movie.system_id + " game (" + start.movie.game_name + ").");
    return false;
  }
  start.clock = start.movie.clock_time;
  const u64 frames = start.movie.frame_count();
  const double rate = start.movie.frame_rate;
  const std::string game = game_path_;
  if (!load_game(game, &start)) return false;
  message("Playing the recording: " + Movie::format_time(frames, rate) + " (" + std::to_string(frames) + " frames)");
  return true;
}

void Session::stop_movie() {
  if (movie_mode() == MovieMode::None) return;
  on_core([this](Console&) {
    if (movie_mode() == MovieMode::Recording) finish_recording();
    else message("Replay stopped at " + Movie::format_time(movie_frame_, movie_.frame_rate));
    movie_mode_ = 0;
  });
}

std::string Session::movie_result() const {
  std::lock_guard<std::mutex> lock(result_mutex_);
  return movie_result_;
}

void Session::finish_recording() {
  if (movie_mode() != MovieMode::Recording) return;
  movie_mode_ = 0;
  if (!console_) return;
  const u64 n = movie_.frame_count();
  if (movie_.checkpoints.empty() || movie_.checkpoints.back().first != n) movie_.checkpoints.emplace_back(n, state_crc(*console_));
  if (movie_path_.empty()) return;
  if (!write_file_safely(movie_path_, movie_.serialize())) {
    error("Cannot write the recording '" + Session::file_name(movie_path_) + "'.");
    return;
  }
  message("Recording saved: " + Movie::format_time(n, movie_.frame_rate) + " (" + std::to_string(n) + " frames)");
}

void Session::frame_input(Console& c, std::vector<InputState>& in) {
  const MovieMode mode = movie_mode();
  if (mode == MovieMode::Recording) {
    u16 flags = 0;
    if (pending_reset_.exchange(false)) {
      c.reset();
      flags |= Movie::kReset;
    }
    movie_.frames.push_back(static_cast<s16>(flags));
    for (size_t p = 0; p < movie_.input_counts.size(); ++p)
      for (int i = 0; i < movie_.input_counts[p]; ++i) movie_.frames.push_back(p < in.size() ? in[p].values[static_cast<size_t>(i)] : 0);
  } else if (mode == MovieMode::Playing) {
    const u64 f = movie_frame_;
    if (f >= movie_length_) return;
    const s16* row = &movie_.frames[static_cast<size_t>(f) * movie_.stride()];
    if (static_cast<u16>(row[0]) & Movie::kReset) c.reset();
    size_t k = 1;
    for (size_t p = 0; p < movie_.input_counts.size(); ++p) {
      InputState st{};
      for (int i = 0; i < movie_.input_counts[p]; ++i) st.values[static_cast<size_t>(i)] = row[k++];
      if (p < in.size()) in[p] = st;
    }
  }
}

void Session::after_frame(Console& c) {
  ++frames_run_;
  const MovieMode mode = movie_mode();
  if (mode == MovieMode::None) return;
  const u64 done = ++movie_frame_;  // (frames recorded or replayed so far)
  if (mode == MovieMode::Recording) {
    if (done % Movie::kCheckpointFrames == 0) movie_.checkpoints.emplace_back(done, state_crc(c));
    return;
  }
  const auto& cps = movie_.checkpoints;
  while (next_checkpoint_ < cps.size() && cps[next_checkpoint_].first < done) ++next_checkpoint_;
  if (next_checkpoint_ < cps.size() && cps[next_checkpoint_].first == done) {
    if (!movie_drifted_ && state_crc(c) != cps[next_checkpoint_].second) {
      movie_drifted_ = true;
      const u64 from = next_checkpoint_ ? cps[next_checkpoint_ - 1].first : 0;
      message("The replay drifted from the recording between " + Movie::format_time(from, movie_.frame_rate) +
              " and " + Movie::format_time(done, movie_.frame_rate) + " (frames " + std::to_string(from) + "-" +
              std::to_string(done) + ")");
    }
    ++next_checkpoint_;
  }
  if (done >= movie_length_) {
    movie_mode_ = 0;
    movie_matched_ = !movie_drifted_;
    const std::string verdict =
        movie_drifted_ ? "Replay finished, but it did not match the recording"
                       : "Replay finished: identical to the recording (" + Movie::format_time(done, movie_.frame_rate) + ")";
    {
      std::lock_guard<std::mutex> lock(result_mutex_);
      movie_result_ = verdict;
    }
    message(verdict);
  }
}

bool Session::set_cheats(const std::vector<Cheat>& cheats) {
  if (!console_) return cheats.empty();
  if (movie_mode() != MovieMode::None) {
    if (!cheats.empty()) message("Cheats are off during a recording or replay");
    return cheats.empty();
  }
  std::vector<Console::ReadPatch> reads;
  std::vector<Cheat> ram;
  for (const Cheat& c : cheats) {
    if (c.kind == Cheat::Kind::RamWrite) ram.push_back(c);
    else reads.push_back({c.address, c.value, c.compare});
  }
  bool ok = true;
  on_core([&](Console& con) {
    ok = con.set_read_patches(reads);
    if (!ok) con.set_read_patches({});
    ram_cheats_ = ram;
  });
  if (!ok) message("This console cannot apply cartridge cheats; only RAM cheats are on");
  return ok;
}

void Session::apply_ram_cheats() {
  if (ram_cheats_.empty()) return;
  const auto regions = console_->memory_regions();
  for (const Cheat& c : ram_cheats_)
    for (const MemoryRegion& r : regions)
      if (r.mapped && c.address >= r.address && c.address < r.address + r.size) r.data[c.address - r.address] = c.value;
}

void Session::close() {
  if (!has_game()) return;
  {
    std::lock_guard<std::mutex> lock(thread_mutex_);
    thread_.reset();
  }
  if (movie_mode() == MovieMode::Recording) finish_recording();
  movie_mode_ = 0;
  do_flush_saves();
  writer_->wait();
  report_write_failures();
  game_path_.clear();
  saves_.clear();
  ram_cheats_.clear();
  if (console_) console_->set_read_patches({});
  devices_.clear();
  paused_ = false;
  fast_forward_ = false;
  audio_.clear_audio();
}

void Session::read_saves() {
  saves_.clear();
  for (const MemoryRegion& r : persistent_regions(*console_)) {
    SaveFile f{r.id, r.file_ext, {}};
    std::vector<u8> file;
    const std::string path = save_path(r.file_ext);
    if (read_file(path, file)) {
      if (file.size() > r.size) {
        message("Ignored " + file_name(path) + ": wrong size");
      } else {
        std::copy(file.begin(), file.end(), r.data);  // a shorter file fills the start
      }
    }
    f.on_disk.assign(r.data, r.data + r.size);
    saves_.push_back(std::move(f));
  }
}

void Session::flush_saves() {  // (written when this returns)
  on_core([this](Console&) {
    do_flush_saves();
    writer_->wait();
    report_write_failures();
  });
}

void Session::do_flush_saves() {
  if (!has_game() || !console_ || saves_frozen_) return;
  for (const MemoryRegion& r : persistent_regions(*console_)) {
    auto it = std::find_if(saves_.begin(), saves_.end(), [&](const SaveFile& f) { return f.region_id == r.id; });
    if (it == saves_.end()) continue;
    if (it->on_disk.size() == r.size && std::equal(it->on_disk.begin(), it->on_disk.end(), r.data)) continue;
    std::vector<u8> now(r.data, r.data + r.size);
    writer_->write(save_path(r.file_ext), now);  // (on the writer's thread)
    it->on_disk = std::move(now);  // also after a failure: retry at the next change, do not nag every second
  }
  report_write_failures();  // (those found since the last time)
}

std::string Session::data_path(const char* kind, const std::string& name) const {
  const fs::path game = utf8_path(game_path_);
  fs::path dir = options_.data_dir.empty() ? game.parent_path() : utf8_path(options_.data_dir);
  if (options_.organized && !options_.data_dir.empty()) {
    dir /= kind;
    if (console_) dir /= utf8_path(console_->system().id);
  }
  return utf8_string(dir / utf8_path(name));
}
// <data>/firmware (beside the game without a data folder).
std::string Session::firmware_dir() const {
  if (options_.data_dir.empty()) return utf8_string(utf8_path(game_path_).parent_path());
  return utf8_string(utf8_path(options_.data_dir) / "firmware");
}

std::string Session::recordings_dir() const {
  return utf8_string(utf8_path(data_path("recordings", "x")).parent_path());
}

std::string Session::next_recording_path() const {
  std::string path;
  for (int n = 1; n < 10000; ++n) {
    char name[32];
    std::snprintf(name, sizeof name, "_%03d.nkr", n);
    path = data_path("recordings", game_name() + name);
    std::error_code ec;
    if (!fs::exists(utf8_path(path), ec)) break;
  }
  return path;
}

std::string Session::save_path(const std::string& ext) const { return data_path("saves", game_name() + "." + ext); }

std::string Session::state_path(int slot) const {
  return data_path("states", game_name() + ".state" + std::to_string(slot));
}

// The first time a game is played with the data folder, copy its files from
// beside the game (where Nukora kept them before M12). Copied, not moved: the
// game's folder may be read-only, and nothing is lost if anything goes wrong.
void Session::import_beside_game() {
  if (!options_.organized || !options_.import_beside_game || options_.data_dir.empty()) return;
  const fs::path beside = utf8_path(game_path_).parent_path();
  auto import = [&](const std::string& name, const std::string& central) {
    const fs::path from = beside / utf8_path(name);
    std::error_code ec;
    if (!fs::exists(from, ec) || fs::exists(utf8_path(central), ec)) return;
    fs::create_directories(utf8_path(central).parent_path(), ec);
    if (!ec && fs::copy_file(from, utf8_path(central), ec) && !ec)
      message("Imported " + name + " from the game's folder");
  };
  for (const MemoryRegion& r : persistent_regions(*console_)) import(game_name() + "." + r.file_ext, save_path(r.file_ext));
  for (int slot = 1; slot <= kImportSlots; ++slot)
    import(game_name() + ".state" + std::to_string(slot), state_path(slot));
}

void Session::set_input(const InputMapper& input) {
  if (direct_input_.size() < devices_.size()) direct_input_.resize(devices_.size());
  for (size_t port = 0; port < devices_.size(); ++port) {
    const InputState s = input.state(static_cast<int>(port), devices_[port]);
    if (thread_) thread_->set_input(static_cast<int>(port), s);
    else direct_input_[port] = s;  // (given to the console frame by frame in run_step)
  }
}

void Session::set_port_input(int port, const InputState& state) {
  if (port < 0) return;
  if (thread_) return thread_->set_input(port, state);
  if (direct_input_.size() <= static_cast<size_t>(port)) direct_input_.resize(static_cast<size_t>(port) + 1);
  direct_input_[static_cast<size_t>(port)] = state;
}

void Session::set_paused(bool paused) {
  paused_ = paused;
  if (thread_) thread_->set_paused(paused);
}

void Session::set_fast_forward(bool on) {
  fast_forward_ = on;
  if (thread_) thread_->set_frames_per_step(on ? kFastForwardFactor : 1);
}

void Session::set_muted(bool muted) {
  muted_ = muted;
  if (muted) audio_.clear_audio();
}

void Session::pump_audio() {
  const bool play = audio_open_ && !muted_ && !fast_forward_;
  if (play && audio_.audio_queued() == 0) {  // starved (start, after a pause): prime it
    std::vector<s16> silence(2 * (audio_target_ / 2), 0);
    audio_.queue_audio(silence.data(), audio_target_ / 2);
  }
  const int volume = volume_;
  for (size_t n; (n = console_->drain_audio(audio_buf_.data(), 4096)) > 0;) {
    if (!play) continue;
    if (volume < 100)  // (the output is never louder than the console: no clipping to handle)
      for (size_t i = 0; i < 2 * n; ++i) audio_buf_[i] = static_cast<s16>(audio_buf_[i] * volume / 100);
    audio_.queue_audio(audio_buf_.data(), n);
  }
  if (!play) return;

  size_t queued = audio_.audio_queued();
  if (queued > 4 * audio_target_) {  // far behind (the window was dragged, a breakpoint...): skip ahead
    audio_.clear_audio();
    queued = 0;
  }
  const double err = (static_cast<double>(audio_target_) - static_cast<double>(queued)) /
                     static_cast<double>(audio_target_);
  rate_scale_ = 1.0 + kMaxRateAdjust * std::clamp(err, -1.0, 1.0);
  console_->set_audio_rate_scale(rate_scale_);
}

void Session::run_step() {
  if (thread_ || !has_game() || paused_) return;
  const int frames = fast_forward_ ? kFastForwardFactor : 1;
  for (int i = 0; i < frames; ++i) {
    std::vector<InputState> in = direct_input_;
    in.resize(devices_.size());
    frame_input(*console_, in);
    for (size_t p = 0; p < in.size(); ++p) console_->set_input(static_cast<int>(p), in[p]);
    console_->run_frame();
    after_frame(*console_);
    if (each_frame) each_frame(*console_);
  }
  apply_ram_cheats();
  pump_audio();
  frames_since_check_ += frames;
  if (frames_since_check_ >= kSaveRamCheckFrames) {
    frames_since_check_ = 0;
    do_flush_saves();
    writer_->wait();  // (unthreaded runs are tests and tools: on disk when the step returns)
  }
}

VideoFrame Session::frame() const { return console_ && has_game() ? console_->video() : VideoFrame{}; }

void Session::upkeep() {
  if (!thread_) return;
  const u64 s = thread_->steps();
  if (s - steps_at_flush_ >= static_cast<u64>(kSaveRamCheckFrames)) {
    steps_at_flush_ = s;
    on_core([this](Console&) { do_flush_saves(); });  // (queued for the writer: no waiting)
  }
}

void Session::set_display_sync(bool on) {
  display_sync_ = on;
  std::lock_guard<std::mutex> lock(thread_mutex_);
  if (thread_) thread_->set_display_sync(on);
}

void Session::tick(int steps) {
  std::lock_guard<std::mutex> lock(thread_mutex_);
  if (thread_) thread_->tick(steps);
}

void Session::reset() {
  if (!has_game()) return message("No game loaded");
  if (movie_mode() == MovieMode::Playing) return message("The replay presses reset itself");
  if (movie_mode() == MovieMode::Recording) {  // (recorded: done before the next frame)
    pending_reset_ = true;
    return message("Reset");
  }
  on_core([](Console& c) { c.reset(); });
  message("Reset");
}

void Session::save_state(int slot) {
  if (!has_game()) return message("No game loaded");
  if (movie_mode() != MovieMode::None) return message("Save states are off during a recording or replay");
  on_core([this, slot](Console&) { do_save_state(slot); });
}

void Session::load_state(int slot) {
  if (!has_game()) return message("No game loaded");
  if (movie_mode() != MovieMode::None) return message("Save states are off during a recording or replay");
  on_core([this, slot](Console&) { do_load_state(slot); });
}

void Session::screenshot() {
  if (!has_game()) return message("No game loaded");
  on_core([this](Console&) { do_screenshot(); });
}

void Session::do_save_state(int slot) {
  std::vector<u8> payload;
  console_->save_state(payload);
  const std::string n = std::to_string(slot);
  if (payload.empty()) return message("Could not save state to slot " + n);
  const auto file = write_state_file(console_->system().id, static_cast<u64>(std::time(nullptr)), console_->video(), payload);
  if (!write_file_safely(state_path(slot), file)) return message("Could not save state to slot " + n);
  message("State saved (slot " + n + ")");
}

void Session::do_load_state(int slot) {
  const std::string n = std::to_string(slot);
  std::vector<u8> file;
  if (!read_file(state_path(slot), file)) return message("Slot " + n + " is empty");
  StateHeader header;
  std::vector<u8> payload;
  std::string err;
  if (!read_state_file(file, header, payload, err)) return message("Could not load slot " + n + ": " + err);
  if (header.system_id != console_->system().id)
    return message("Slot " + n + " is a " + header.system_id + " state, not " + console_->system().id);
  if (!console_->load_state(payload)) return message("Could not load slot " + n + " (wrong game?)");
  message("State loaded (slot " + n + ")");
}

void Session::do_screenshot() {
  const VideoFrame v = console_->video();
  if (!v.pixels) return message("Could not save screenshot");
  std::vector<u32> packed;  // write_png wants rows back to back
  for (int y = 0; y < v.height; ++y) {
    const u32* row = v.pixels + static_cast<size_t>(y) * static_cast<size_t>(v.pitch > 0 ? v.pitch : v.width);
    packed.insert(packed.end(), row, row + v.width);
  }
  for (int n = 1; n < 10000; ++n) {
    char name[32];
    std::snprintf(name, sizeof name, "_%03d.png", n);
    const std::string path = data_path("screenshots", game_name() + name);
    std::error_code ec;
    if (fs::exists(utf8_path(path), ec)) continue;
    fs::create_directories(utf8_path(path).parent_path(), ec);
    message(write_png(path, packed.data(), v.width, v.height) ? "Saved " + file_name(path)
                                                               : "Could not save screenshot");
    return;
  }
}

}  // namespace emu::frontend
