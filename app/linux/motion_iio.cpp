// BananaOS on RG DS exposes separate IIO devices for the ICM-42607P gyro and
// accelerometer. There is no buffered interface on kernel 7.2.7-banana.
#include "motion.h"
#include "motion_iio.h"

#include <fcntl.h>
#include <glob.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>

#include "app_log.h"
#include "input.h"

namespace {
using Clock = std::chrono::steady_clock;
std::mutex mu;
std::condition_variable changed;
pthread_t worker;
bool running, paused, stopping, reanchor;
motion::Config config;

struct Sensor {
  int fd[3] = {-1, -1, -1};
  float scale = 0;
  ~Sensor() {
    for (int f : fd) if (f >= 0) close(f);
  }

  bool open_axes(const std::string& dir, const char* channel) {
    const std::string base = dir + "/in_" + channel;
    FILE* file = fopen((base + "_scale").c_str(), "r");
    if (!file) return false;
    const bool valid = fscanf(file, "%f", &scale) == 1 && scale > 0 && scale < 1;
    fclose(file);
    if (!valid) return false;
    for (int i = 0; i < 3; ++i) {
      fd[i] = open((base + "_" + "xyz"[i] + "_raw").c_str(), O_RDONLY | O_CLOEXEC);
      if (fd[i] < 0) return false;
    }
    return true;
  }

  bool read_axes(float out[3]) const {
    for (int i = 0; i < 3; ++i) {
      char buf[32];
      const ssize_t n = pread(fd[i], buf, sizeof buf - 1, 0);
      if (n <= 0) return false;
      buf[n] = 0;
      int raw;
      if (sscanf(buf, "%d", &raw) != 1) return false;
      out[i] = raw * scale;
    }
    motion_iio::to_screen(out);
    return true;
  }
};

void* poll_motion(void*) {
  Sensor gyro, accel;
  glob_t devices{};
  // Use the physical bus and address, since IIO numbers depend on probe order.
  const int result = glob("/sys/bus/i2c/devices/2-0068/iio:device*", 0, nullptr, &devices);
  std::string g, a;
  for (size_t i = 0; i < devices.gl_pathc; ++i) {
    const std::string dir = devices.gl_pathv[i];
    FILE* f = fopen((dir + "/name").c_str(), "r");
    if (!f) continue;
    char name[64] = {};
    if (fscanf(f, "%63s", name) == 1) {
      if (std::string(name) == "icm42607p-gyro") g = dir;
      if (std::string(name) == "icm42607p-accel") a = dir;
    }
    fclose(f);
  }
  globfree(&devices);
  if (result == GLOB_NOMATCH) {
    LOG("motion: no IIO sensor at 2-0068 (expected on RG DS Plus)");
    return nullptr;
  }
  if (g.empty() || a.empty() || !gyro.open_axes(g, "anglvel") || !accel.open_axes(a, "accel")) {
    LOG("motion: FAIL opening ICM-42607P gyro and accelerometer at 2-0068");
    return nullptr;
  }
  LOG("motion: ICM-42607P gyro and accelerometer active, invert mask %u", config.invert);
  motion::Core core(config);
  std::unique_lock<std::mutex> lock(mu);
  while (!stopping) {
    changed.wait(lock, [] { return stopping || !paused; });
    if (stopping) break;
    if (reanchor) core.reanchor();
    reanchor = false;
    lock.unlock();
    const auto start = Clock::now();
    float w[3], v[3];
    if (!gyro.read_axes(w) || !accel.read_axes(v)) {
      LOG("motion: FAIL reading ICM-42607P raw axes");
      return nullptr;
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch());
    lock.lock();
    if (paused || stopping || reanchor) continue;
    core.accel(ns.count(), v);
    core.gyro(ns.count(), w);
    int32_t gravity[3];
    core.gravity_words(gravity);
    input_gyro(core.angle(0), core.angle(1), core.angle(2), gravity);
    // Match the RG DS gyro's sampling_frequency (100 Hz on BananaOS, 2026-12-27).
    changed.wait_until(lock, start + std::chrono::milliseconds(10),
                       [] { return stopping || paused || reanchor; });
  }
  return nullptr;
}
}  // namespace

void motion_start(const motion::Config& cfg) {
  motion_stop();
  if (!cfg.enable) return;
  config = cfg;
  paused = stopping = reanchor = false;
  running = pthread_create(&worker, nullptr, poll_motion, nullptr) == 0;
  if (!running) LOG("motion: FAIL starting IIO thread");
}

void motion_pause() {
  std::lock_guard<std::mutex> lock(mu);
  paused = reanchor = true;
  changed.notify_one();
}

void motion_resume() {
  std::lock_guard<std::mutex> lock(mu);
  paused = false;
  changed.notify_one();
}

void motion_stop() {
  if (!running) return;
  {
    std::lock_guard<std::mutex> lock(mu);
    stopping = true;
    changed.notify_one();
  }
  pthread_join(worker, nullptr);
  running = false;
}
