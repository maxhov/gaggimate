#ifndef FSUTIL_H
#define FSUTIL_H

#include <ArduinoJson.h>
#include <FS.h>

namespace fs_util {

// True for dot-files like macOS "._x.json" / ".DS_Store"; GaggiMate never writes those.
bool isHiddenPath(const String &path);

// True when the root holds nothing but hidden entries and OS bookkeeping folders.
bool isEmptyVolume(fs::FS &fs);

// Recursively copies non-hidden files under dir from src to dst, overwriting existing files.
bool copyTree(fs::FS &src, fs::FS &dst, const String &dir = "/");

// Writes to a temp file and renames it over path, so a failed or interrupted write never truncates the old one.
bool writeJson(fs::FS &fs, const String &path, const JsonDocument &doc);

bool readJson(fs::FS &fs, const String &path, JsonDocument &doc);

// For the start: finishes what writeJson could not when the power went off, or clears it away.
void finishWrites(fs::FS &fs, const String &dir);

} // namespace fs_util

#endif
