#pragma once

#include <stddef.h>
#include <stdint.h>

namespace BadgeUpload {

struct CommitResult {
  bool saved = false;
  const char *error = nullptr;
};

// Deterministic post-verification upload commit boundary:
//   1. Rename /upload.tmp -> /slotN.jpg (before this fails, the target slot is untouched).
//   2. Publish the updated catalog (from here on, `saved == true`).
//   3. Prepare display & persist `current` slot; if either fails, roll back display/sleep
//      state and report a distinct `saved_*` error code so the host refreshes the catalog
//      instead of assuming an overwrite never happened.
template <typename RenameFn, typename PublishFn, typename WakeFn, typename PrepareFn,
          typename RememberFn, typename RejectFn, typename RestoreSleepFn, typename FinalizeFn>
inline CommitResult commitVerifiedUpload(bool wasSleeping,
                                         RenameFn &&renameTempToSlot,
                                         PublishFn &&publishCatalog,
                                         WakeFn &&wakeDisplayForPrepare,
                                         PrepareFn &&prepareDisplay,
                                         RememberFn &&rememberCurrent,
                                         RejectFn &&rejectDisplay,
                                         RestoreSleepFn &&restoreSleepDisplay,
                                         FinalizeFn &&finalizeDisplayed) {
  if (!renameTempToSlot()) {
    return {false, "storage_commit"};
  }
  publishCatalog();

  if (wasSleeping) {
    wakeDisplayForPrepare();
  }
  const char *prepareError = prepareDisplay();
  if (prepareError) {
    if (wasSleeping) restoreSleepDisplay();
    return {true, "saved_display_failed"};
  }
  if (!rememberCurrent()) {
    rejectDisplay();
    if (wasSleeping) restoreSleepDisplay();
    return {true, "saved_preferences_write"};
  }
  finalizeDisplayed();
  return {true, nullptr};
}

}  // namespace BadgeUpload
