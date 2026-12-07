// ThunderMan - Android helpers (Java side: ThunderManActivity)
#pragma once
#include <string>

namespace thunder::android {

std::string files_dir();        // app folder in shared storage: settings, saves, maps
std::string storage_root();     // the phone's shared storage, e.g. /storage/emulated/0
bool has_file_access();         // may read disc images anywhere in shared storage
void request_file_access();     // opens the system's "all files access" screen (or asks)
void haptic_tick();             // a short vibration (touch controls)
void haptic_event(int ms, int amplitude);  // a longer one for game events (amplitude 1..255)
// Copies a picture into the phone's gallery (Pictures/ThunderMan). False if it failed.
bool publish_picture(const std::string& path, const std::string& name);

// In-app updates (Updater.java). update_status() is
// "state\nversion\nprogress\nmessage\nnotes"; states as in Updater.java.
void update_check(bool manual); // looks for a newer release on GitHub, in the background
std::string update_status();
void update_install();          // downloads the new APK and opens the system installer

}  // namespace thunder::android
