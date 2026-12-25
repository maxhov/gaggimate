#include "FsUtil.h"
#include <Arduino.h>
#include <display/util/PsramAllocator.h>
#include <esp32-hal-psram.h>
#include <esp_log.h>
#include <vector>

namespace fs_util {

namespace {

constexpr const char *LOG_TAG = "FsUtil";
constexpr size_t COPY_CHUNK = 4096;

String baseName(const String &path) { return path.substring(path.lastIndexOf('/') + 1); }

String joinPath(const String &dir, const String &name) { return dir.endsWith("/") ? dir + name : dir + "/" + name; }

bool copyFile(fs::FS &src, fs::FS &dst, const String &path, uint8_t *buf) {
    File in = src.open(path, "r");
    if (!in)
        return false;
    File out = dst.open(path, "w");
    if (!out) {
        in.close();
        return false;
    }
    bool ok = true;
    size_t n;
    while ((n = in.read(buf, COPY_CHUNK)) > 0) {
        if (out.write(buf, n) != n) {
            ok = false;
            break;
        }
    }
    out.close();
    in.close();
    return ok;
}

bool copyDir(fs::FS &src, fs::FS &dst, const String &dir, uint8_t *buf) {
    File root = src.open(dir);
    if (!root || !root.isDirectory()) {
        if (root)
            root.close();
        return false;
    }
    if (dir != "/" && !dst.exists(dir) && !dst.mkdir(dir)) {
        root.close();
        return false;
    }
    // Names only: openNextFile() would fopen every entry against the 10-file SD_MMC limit.
    bool ok = true;
    bool isDir = false;
    for (String name = root.getNextFileName(&isDir); !name.isEmpty(); name = root.getNextFileName(&isDir)) {
        if (isHiddenPath(name))
            continue;
        const String path = joinPath(dir, baseName(name));
        if (!(isDir ? copyDir(src, dst, path, buf) : copyFile(src, dst, path, buf))) {
            ESP_LOGE(LOG_TAG, "Failed to copy %s", path.c_str());
            ok = false;
        }
        delay(1); // keep the idle task fed on large shot histories
    }
    root.close();
    return ok;
}

} // namespace

bool isHiddenPath(const String &path) { return baseName(path).startsWith("."); }

bool isEmptyVolume(fs::FS &fs) {
    File root = fs.open("/");
    if (!root || !root.isDirectory()) {
        if (root)
            root.close();
        return false;
    }
    bool empty = true;
    for (String name = root.getNextFileName(); !name.isEmpty(); name = root.getNextFileName()) {
        if (!isHiddenPath(name) && baseName(name) != "System Volume Information") {
            empty = false;
            break;
        }
    }
    root.close();
    return empty;
}

bool copyTree(fs::FS &src, fs::FS &dst, const String &dir) {
    auto *buf = static_cast<uint8_t *>(ps_malloc(COPY_CHUNK));
    if (buf == nullptr)
        return false;
    const bool ok = copyDir(src, dst, dir, buf);
    free(buf);
    return ok;
}

bool writeJson(fs::FS &fs, const String &path, const JsonDocument &doc) {
    const String tmpPath = path + ".tmp";
    File file = fs.open(tmpPath, "w");
    if (!file)
        return false;
    const bool written = serializeJson(doc, file) == measureJson(doc);
    file.close();
    // FAT (SD card) cannot rename onto an existing file, LittleFS can; remove first only if the plain rename fails.
    // LittleFS refuses both while the file is open, and the screen may just be reading it.
    bool ok = false;
    for (int attempt = 0; written && !ok && attempt < 10; attempt++) {
        if (attempt > 0)
            delay(20);
        ok = fs.rename(tmpPath, path) || (fs.remove(path) && fs.rename(tmpPath, path));
    }
    if (!ok && fs.exists(path)) // keep the temp file if the old one is already gone
        fs.remove(tmpPath);
    return ok;
}

bool readJson(fs::FS &fs, const String &path, JsonDocument &doc) {
    File file = fs.open(path, "r");
    if (!file)
        return false;
    // By size: reading a cut-off file as a stream waits a second for the rest.
    std::vector<uint8_t> text(file.size());
    const size_t length = text.empty() ? 0 : file.read(text.data(), text.size());
    file.close();
    return length > 0 && !deserializeJson(doc, text.data(), length);
}

void finishWrites(fs::FS &fs, const String &dir) {
    std::vector<String> names;
    File root = fs.open(dir);
    if (root && root.isDirectory()) {
        for (File file = root.openNextFile(); file; file = root.openNextFile()) {
            const String name = baseName(file.name());
            if (!file.isDirectory() && name.endsWith(".json.tmp") && !isHiddenPath(name))
                names.push_back(name);
            file.close();
        }
    }
    root.close();
    for (const String &name : names) {
        const String tmpPath = dir + "/" + name;
        const String path = tmpPath.substring(0, tmpPath.lastIndexOf('.'));
        JsonDocument doc(&psramAllocator);
        // The old file is only removed after the new one was written completely.
        if (fs.exists(path) || !readJson(fs, tmpPath, doc) || !fs.rename(tmpPath, path))
            fs.remove(tmpPath);
    }
}

} // namespace fs_util
