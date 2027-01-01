// The same panel renderer as BananaOS, targeting an Android software bitmap.
#include <android/bitmap.h>
#include <jni.h>

#include <string>

#include "../linux/launcher.h"
#include "../linux/text.h"
#include "romcore.h"
#include "menu.h"
#include "blit.h"
#include "resume.h"
#include "state_picture.h"
#include "progress_menu.h"

// Read the same display settings as the in-game menu.
extern "C" JNIEXPORT jintArray JNICALL Java_dev_okarina_app_Launcher_displaySettings(
    JNIEnv* env, jclass, jstring path, jboolean dds) {
  const char* name = env->GetStringUTFChars(path, nullptr);
  if (!name) return nullptr;
  menu::Settings settings;
  menu::load(name, &settings);
  env->ReleaseStringUTFChars(path, name);
  const auto& view = menu::kAndroidViews[menu::android_view(settings.view, dds)];
  const jint values[] = {view.resolution, view.full, settings.counter};
  jintArray result = env->NewIntArray(3);
  if (result) env->SetIntArrayRegion(result, 0, 3, values);
  return result;
}

extern "C" JNIEXPORT jstring JNICALL Java_dev_okarina_app_Launcher_identify(
    JNIEnv* env, jclass, jstring path) {
  const char* name = env->GetStringUTFChars(path, nullptr);
  if (!name) return nullptr;
  const auto check = romcore::identify(name);
  env->ReleaseStringUTFChars(path, name);
  return env->NewStringUTF(check.kind == romcore::Kind::ok ? check.region.c_str()
                                                           : romcore::kind_name(check.kind));
}

extern "C" JNIEXPORT jint JNICALL Java_dev_okarina_app_Launcher_flashDuration(JNIEnv*, jclass) {
  return launcher::kFlashMs;
}

template <size_t N>
static bool read_strings(JNIEnv* env, jobjectArray source, std::string (&fields)[N]) {
  if (env->GetArrayLength(source) != static_cast<jsize>(N)) return false;
  for (size_t i = 0; i < N; ++i) {
    auto value = static_cast<jstring>(env->GetObjectArrayElement(source, i));
    if (!value) return false;
    const char* bytes = env->GetStringUTFChars(value, nullptr);
    if (!bytes) return false;
    fields[i] = bytes;
    env->ReleaseStringUTFChars(value, bytes);
    env->DeleteLocalRef(value);
  }
  return true;
}

extern "C" JNIEXPORT jstring JNICALL Java_dev_okarina_app_Main_progressPage(
    JNIEnv* env, jclass, jobjectArray config, jint language, jboolean card, jint native,
    jint tw, jint th, jint bw, jint bh, jobject check) {
  std::string fields[8];
  if (!read_strings(env, config, fields)) return nullptr;
  const auto current = env->GetMethodID(env->GetObjectClass(check), "getAsBoolean", "()Z");
  if (!current) return nullptr;
  auto connected = [&] { return env->CallBooleanMethod(check, current) == JNI_TRUE; };
  const auto top = blit::place(tw, th, 400), bottom = blit::place(bw, bh, 320);
  const int w[] = {top.w, bottom.w}, h[] = {top.h, bottom.h};
  std::string guest;
  auto compatible = [&](const std::string& slot) {
    if (guest.empty()) {
      char path[1200];
      guest_pick::pick(fields[5].c_str(), path, sizeof path);
      guest = path;
    }
    return connected() && resume_state::compatible(guest.c_str(), fields[6].c_str(), fields[7].c_str(),
        (fields[1] + "/saves").c_str(), slot, native, w, h);
  };
  progress::Transfer job{{fields[1], "saves"}, fields[2], fields[3], compatible, connected};
  const progress::Menu menu{job, language, true, bool(card), fields[4]};
  const auto page = menu.page(fields[0]);
  return env->ExceptionCheck() ? nullptr : env->NewStringUTF(page.c_str());
}

extern "C" JNIEXPORT jstring JNICALL Java_dev_okarina_app_Main_findState(
    JNIEnv* env, jclass, jobjectArray paths, jobject worker, jint native,
    jint tw, jint th, jint bw, jint bh) {
  const auto interrupted = env->GetMethodID(env->GetObjectClass(worker), "isInterrupted", "()Z");
  if (!interrupted) return nullptr;
  std::string fields[6];
  if (!read_strings(env, paths, fields)) return nullptr;
  const auto top = blit::place(tw, th, 400), bottom = blit::place(bw, bh, 320);
  const int w[] = {top.w, bottom.w}, h[] = {top.h, bottom.h};
  const auto token = resume_state::select(fields[0], fields[1].c_str(), fields[2], fields[3],
                                          fields[4], native, w, h, fields[5], [&] {
    return env->CallBooleanMethod(worker, interrupted);
  });
  return env->NewStringUTF(token.c_str());
}

extern "C" JNIEXPORT void JNICALL Java_dev_okarina_app_Launcher_paint(
    JNIEnv* env, jclass, jobject bitmap, jboolean top, jstring label, jobjectArray guide,
    jobjectArray home, jint language, jboolean card, jboolean autostart,
    jint paused, jint percent, jint selected, jboolean game_check, jboolean installing,
    jint phase, jint done, jint total, jlong elapsed, jint finish, jintArray rows, jstring picture,
    jboolean options) {
  AndroidBitmapInfo info{};
  void* pixels = nullptr;
  if (AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 ||
      AndroidBitmap_lockPixels(env, bitmap, &pixels) != ANDROID_BITMAP_RESULT_SUCCESS)
    return;
  text::Canvas canvas{static_cast<uint32_t*>(pixels), int(info.width), int(info.height),
                      int(info.stride / 4)};
  text::Rect area{0, 0, canvas.width, canvas.height};
  const char* s = env->GetStringUTFChars(label, nullptr);
  if (s) {
    // Keep the rest of the lower bitmap in Android byte order when only
    // the pointer moves. The first frame after the hint fades clears it.
    const bool startup = game_check || installing || phase >= 0;
    const bool settled = !startup && !top && selected >= 0 &&
                         (!home || !autostart || paused >= launcher::kPauseMs);
    jint previous[7] = {};
    launcher::Selection transition;
    if (!startup && !top) {
      env->GetIntArrayRegion(rows, 0, 7, previous);
      if (previous[1] > 0)
        transition = {previous[4], previous[5], uint32_t(previous[6])};
    }
    // The lower panel redraws throughout the countdown fade. Read its
    // preview once on focus, including when a fresh layout restores focus.
    static thread_local state_picture::Picture thumbnail;
    if (!top) {
      if (!home || !picture || startup) thumbnail.clear();
      else if (transition.row != selected) {
        const char* path = env->GetStringUTFChars(picture, nullptr);
        if (path) {
          launcher::load_picture(path, &thumbnail);
          env->ReleaseStringUTFChars(picture, path);
        }
      }
    }
    if (startup) {
      using launcher::Step;
      const auto step = game_check ? Step::Game : installing ? Step::Install
                      : finish >= 0 ? Step::Start : Step::Graphics;
      if (top) {
        std::string fields[4];
        if (home && read_strings(env, home, fields))
          launcher::startup_title(canvas, fields[0].c_str(), fields[1].c_str(), elapsed,
                                  {language}, step);
      } else if (game_check || installing) {
        const auto layout = launcher::import_progress(canvas, step, percent, elapsed, {language}, s);
        const jint values[] = {layout.y, layout.height, layout.left, -1, -1, -1, 0};
        env->SetIntArrayRegion(rows, 0, 7, values);
      } else {
        const auto stage = phase == 1 ? text::Stage::Shaders : phase == 2 ? text::Stage::Pipelines
                         : phase == 3 ? text::Stage::Links : text::Stage::Materials;
        launcher::graphics_progress(canvas, {stage, unsigned(done), unsigned(total)}, elapsed,
                                    {language}, finish);
      }
    } else if (top && picture) {
      const char* path = env->GetStringUTFChars(picture, nullptr);
      if (path) {
        launcher::preview(canvas, s, path);
        env->ReleaseStringUTFChars(picture, path);
      }
    } else if (top && guide) {
      std::string fields[4];
      if (read_strings(env, guide, fields))
        launcher::guide(canvas, s, fields[0].c_str(), fields[1].c_str(), fields[2].c_str(),
                        fields[3].c_str());
    } else if (settled && previous[1] > 0 && previous[3] == selected && !transition.moving()) {
      area = launcher::animate_pointer(canvas, {previous[0], previous[1], previous[2]}, selected, elapsed);
    } else {
      std::string fields[5];
      if (!home || read_strings(env, home, fields)) {
        const launcher::Home details{fields[0].c_str(), fields[1].c_str(), fields[2].c_str(),
                                     language, bool(card), fields[3].c_str(), bool(autostart), fields[4].c_str()};
        const auto layout = launcher::draw(canvas, s, top, home ? &details : nullptr, elapsed, paused,
                                           percent, selected, options ? language : -1, &transition,
                                           !top && !thumbnail.empty() ? &thumbnail : nullptr);
        if (!top) {
          const jint values[] = {layout.y, layout.height, layout.left, settled ? selected : -1,
                                 transition.row, transition.previous, jint(transition.start_ms)};
          env->SetIntArrayRegion(rows, 0, 7, values);
        }
      }
    }
    env->ReleaseStringUTFChars(label, s);
    // text::Canvas is XRGB. The bitmap's bytes are R, G, B, A.
    for (int y = area.y; y < area.y + area.height; ++y) {
      auto* row = canvas.px + y * canvas.stride;
      for (int x = area.x; x < area.x + area.width; ++x) {
        const auto v = row[x];
        row[x] = 0xff000000u | ((v & 255) << 16) | (v & 0xff00) | ((v >> 16) & 255);
      }
    }
  }
  AndroidBitmap_unlockPixels(env, bitmap);
}
