#include "upload_commit.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

void testNormalOverwriteCommitsEverything() {
  std::vector<std::string> trace;
  const auto res = BadgeUpload::commitVerifiedUpload(
      false,
      [&]() { trace.push_back("rename"); return true; },
      [&]() { trace.push_back("publish"); },
      [&]() { trace.push_back("wake"); },
      [&]() -> const char * { trace.push_back("prepare"); return nullptr; },
      [&]() { trace.push_back("remember"); return true; },
      [&]() { trace.push_back("reject"); },
      [&]() { trace.push_back("restore_sleep"); },
      [&]() { trace.push_back("finalize"); });

  assert(res.saved);
  assert(res.error == nullptr);
  assert((trace == std::vector<std::string>{"rename", "publish", "prepare", "remember", "finalize"}));
}

void testRenameFailureLeavesSlotUntouched() {
  std::vector<std::string> trace;
  const auto res = BadgeUpload::commitVerifiedUpload(
      true,
      [&]() { trace.push_back("rename_fail"); return false; },
      [&]() { trace.push_back("publish"); },
      [&]() { trace.push_back("wake"); },
      [&]() -> const char * { trace.push_back("prepare"); return nullptr; },
      [&]() { trace.push_back("remember"); return true; },
      [&]() { trace.push_back("reject"); },
      [&]() { trace.push_back("restore_sleep"); },
      [&]() { trace.push_back("finalize"); });

  assert(!res.saved);
  assert(res.error && strcmp(res.error, "storage_commit") == 0);
  assert((trace == std::vector<std::string>{"rename_fail"}));
}

void testOverwritePreferencesFailureReportsSavedAndRejectsDisplay() {
  bool slotOverwritten = false;
  bool catalogPublished = false;
  bool displayRejected = false;
  bool finalized = false;

  const auto res = BadgeUpload::commitVerifiedUpload(
      false,
      [&]() { slotOverwritten = true; return true; },
      [&]() { catalogPublished = true; },
      [&]() {},
      [&]() -> const char * { return nullptr; },
      [&]() { return false; }, // NVS write fails after overwrite
      [&]() { displayRejected = true; },
      [&]() {},
      [&]() { finalized = true; });

  assert(slotOverwritten);
  assert(catalogPublished);
  assert(displayRejected);
  assert(!finalized);
  assert(res.saved);
  assert(res.error && strcmp(res.error, "saved_preferences_write") == 0);
}

void testOverwriteDisplayFailureWhileSleepingRestoresSleepAndReportsSaved() {
  std::vector<std::string> trace;
  const auto res = BadgeUpload::commitVerifiedUpload(
      true,
      [&]() { trace.push_back("rename"); return true; },
      [&]() { trace.push_back("publish"); },
      [&]() { trace.push_back("wake"); },
      [&]() -> const char * { trace.push_back("prepare_fail"); return "dma_busy"; },
      [&]() { trace.push_back("remember"); return true; },
      [&]() { trace.push_back("reject"); },
      [&]() { trace.push_back("restore_sleep"); },
      [&]() { trace.push_back("finalize"); });

  assert(res.saved);
  assert(res.error && strcmp(res.error, "saved_display_failed") == 0);
  assert((trace == std::vector<std::string>{"rename", "publish", "wake", "prepare_fail", "restore_sleep"}));
}

void testOverwritePreferencesFailureWhileSleepingRejectsAndRestoresSleep() {
  std::vector<std::string> trace;
  const auto res = BadgeUpload::commitVerifiedUpload(
      true,
      [&]() { trace.push_back("rename"); return true; },
      [&]() { trace.push_back("publish"); },
      [&]() { trace.push_back("wake"); },
      [&]() -> const char * { trace.push_back("prepare"); return nullptr; },
      [&]() { trace.push_back("remember_fail"); return false; },
      [&]() { trace.push_back("reject"); },
      [&]() { trace.push_back("restore_sleep"); },
      [&]() { trace.push_back("finalize"); });

  assert(res.saved);
  assert(res.error && strcmp(res.error, "saved_preferences_write") == 0);
  assert((trace == std::vector<std::string>{
      "rename", "publish", "wake", "prepare", "remember_fail", "reject", "restore_sleep"}));
}

}  // namespace

int main() {
  testNormalOverwriteCommitsEverything();
  testRenameFailureLeavesSlotUntouched();
  testOverwritePreferencesFailureReportsSavedAndRejectsDisplay();
  testOverwriteDisplayFailureWhileSleepingRestoresSleepAndReportsSaved();
  testOverwritePreferencesFailureWhileSleepingRejectsAndRestoresSleep();
  std::cout << "upload commit tests passed\n";
  return 0;
}
