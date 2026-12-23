// Unit tests: where updates come from (OtaSource.h) and which boards they may write to (GitHubOTA). A build without a controller
// asset must never touch the controller, whatever the release offers or the web UI asks for. Host-side, no ESP32/Arduino runtime
// — pio test -e native -f test_ota_components.

#include <unity.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// --- host stand-ins for the Arduino/ESP parts of GitHubOTA ---------------------------------------------------
class String : public std::string {
  public:
    String(const char *s = "") : std::string(s) {}
    String(const std::string &s) : std::string(s) {}
    explicit String(int v) : std::string(std::to_string(v)) {}
    String substring(size_t from, size_t to = npos) const { return from >= size() ? "" : substr(from, to - from); }
    int lastIndexOf(char c, size_t from) const { return static_cast<int>(rfind(c, from)); }
    bool startsWith(const char *s) const { return rfind(s, 0) == 0; }
    bool isEmpty() const { return empty(); }
    void replace(const String &from, const String &to) {
        for (size_t at = 0; (at = find(from, at)) != npos; at += to.size())
            std::string::replace(at, from.size(), to);
    }
};

#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define CONFIG_ESP_TASK_WDT_TIMEOUT_S 5

using esp_err_t = int;
using esp_ota_handle_t = uint32_t;
struct esp_partition_t {
    const char *label;
};
constexpr esp_err_t ESP_OK = 0;
constexpr size_t OTA_WITH_SEQUENTIAL_WRITES = 0;
static esp_partition_t nextPartition{"app1"};
static const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *) { return &nextPartition; }
static esp_err_t esp_ota_begin(const esp_partition_t *, size_t, esp_ota_handle_t *handle) { return *handle = 1, ESP_OK; }
static esp_err_t esp_ota_write(esp_ota_handle_t, const void *, size_t) { return ESP_OK; }
static esp_err_t esp_ota_end(esp_ota_handle_t) { return ESP_OK; }
static esp_err_t esp_ota_abort(esp_ota_handle_t) { return ESP_OK; }
static esp_err_t esp_ota_set_boot_partition(const esp_partition_t *) { return ESP_OK; }
static const char *esp_err_to_name(esp_err_t) { return ""; }
static void esp_task_wdt_init(uint32_t, bool) {}
static void delay(int) {}

static std::vector<std::string> displayDownloads;
static std::vector<std::string> controllerDownloads;
static int restarts;
static struct {
    void restart() { restarts++; }
} ESP;

struct WiFiClientSecure {
    void setCACertBundle(const uint8_t *) {}
};

#define CONTROLLEROTA_H
class OtaSender {};
class ControllerOTA {
  public:
    void init(const std::function<void(int)> &) {}
    bool update(OtaSender *, const String &url) { return controllerDownloads.push_back(url), true; }
};

#define ESP_HTTP_TRANSPORT_H
struct EspHttpTransport {};
struct EspDownloadEnv {};

#define RESUMABLE_DOWNLOADER_H
struct DownloadSink {
    std::function<bool(size_t)> prepare;
    std::function<bool(const uint8_t *, size_t)> write;
    std::function<bool()> restart;
};
class ResumableDownloader {
  public:
    ResumableDownloader(EspHttpTransport &, EspDownloadEnv &, const char *url, DownloadSink &sink,
                        const std::function<void(size_t, size_t)> &)
        : sink(sink) {
        displayDownloads.emplace_back(url);
    }
    bool run() {
        const uint8_t byte = 0;
        return sink.prepare(1) && sink.write(&byte, 1);
    }
    size_t received() const { return 1; }

  private:
    DownloadSink &sink;
};

#define GITHUBOTA_COMMON_H
#include "semver.h"
#include "semver_extensions.h"
static String releaseVersion;
static String releaseProtocol;
static std::vector<std::string> fileRequests;
static String redirectUrl; // set for a release behind a "latest" link
static String get_updated_base_url_via_redirect(WiFiClientSecure &, String &) { return redirectUrl; }
static String get_updated_version_via_txt_file(WiFiClientSecure &, String &) { return releaseVersion; }
static String get_release_file(WiFiClientSecure &, const String &url) { return fileRequests.push_back(url), releaseProtocol; }
static bool update_required(semver_t latest, semver_t current) { return latest > current; }

extern "C" const uint8_t gm_ca_bundle[] = {0};

#include <display/util/OtaSource.h>

#include "GitHubOTA.cpp"
#include "semver_extensions.cpp"

// --- tests ---------------------------------------------------------------------------------------------------
static const char *URL = "https://example.test/releases/tag/nightly";

static GitHubOTA makeOta(const char *controllerAsset) {
    return GitHubOTA(
        "v1.10.0-1-gaaaaaaaa", "v1.10.0", URL, [](uint8_t) {}, [](uint8_t, int) {}, "display-firmware.bin",
        "display-filesystem.bin", controllerAsset);
}

void setUp() {
    displayDownloads.clear();
    controllerDownloads.clear();
    restarts = 0;
    releaseVersion = "v1.10.0-12-gbbbbbbbb";
    releaseProtocol = "16\n";
    redirectUrl = "";
    fileRequests.clear();
}
void tearDown() {}

void test_display_only_build_never_offers_a_controller_update() {
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    TEST_ASSERT_TRUE(ota.isUpdateAvailable(false));
    TEST_ASSERT_FALSE(ota.isUpdateAvailable(true));
    ota.setControllerVersion("v1.0.0"); // the controller reports its version after the check
    TEST_ASSERT_FALSE(ota.isUpdateAvailable(true));
}

void test_display_only_build_updates_just_the_display_when_asked_for_both() {
    GitHubOTA ota = makeOta("");
    OtaSender link;
    ota.checkForUpdates();
    ota.update(true, true, &link);
    TEST_ASSERT_EQUAL(0, controllerDownloads.size());
    TEST_ASSERT_EQUAL(1, displayDownloads.size());
    TEST_ASSERT_EQUAL_STRING("https://example.test/releases/download/nightly/display-firmware.bin", displayDownloads[0].c_str());
    TEST_ASSERT_EQUAL(1, restarts);
}

void test_display_only_build_ignores_a_request_for_the_controller() {
    GitHubOTA ota = makeOta("");
    OtaSender link;
    ota.checkForUpdates();
    ota.update(true, false, &link);
    TEST_ASSERT_EQUAL(0, controllerDownloads.size());
    TEST_ASSERT_EQUAL(0, displayDownloads.size());
    TEST_ASSERT_EQUAL(0, restarts);
}

void test_build_with_a_controller_asset_still_updates_both() {
    GitHubOTA ota = makeOta("board-firmware.bin");
    OtaSender link;
    ota.checkForUpdates();
    TEST_ASSERT_TRUE(ota.isUpdateAvailable(true));
    ota.update(true, true, &link);
    TEST_ASSERT_EQUAL(1, controllerDownloads.size());
    TEST_ASSERT_EQUAL(1, displayDownloads.size());
}

void test_same_version_is_not_an_update() {
    releaseVersion = "v1.10.0-1-gaaaaaaaa";
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    TEST_ASSERT_FALSE(ota.isUpdateAvailable(false));
}

void test_switching_repository_drops_the_old_offer() {
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    TEST_ASSERT_TRUE(ota.isUpdateAvailable(false));
    releaseVersion = ""; // nothing published there, or it cannot be reached
    ota.setReleaseUrl("https://other.test/releases/tag/nightly");
    ota.checkForUpdates();
    TEST_ASSERT_FALSE(ota.isUpdateAvailable(false));
    TEST_ASSERT_EQUAL_STRING("", ota.getCurrentVersion().c_str());
    ota.update(true, true, nullptr);
    TEST_ASSERT_EQUAL(0, displayDownloads.size());
}

void test_failed_check_of_the_same_repository_keeps_the_offer() {
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    releaseVersion = "";
    ota.setReleaseUrl(URL);
    ota.checkForUpdates();
    TEST_ASSERT_TRUE(ota.isUpdateAvailable(false));
}

void test_failed_check_keeps_the_address_of_the_offer() {
    redirectUrl = "https://example.test/releases/download/v1.11.0/";
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    redirectUrl = ""; // GitHub cannot be reached for a moment
    releaseVersion = "";
    ota.checkForUpdates();
    ota.update(true, true, nullptr);
    TEST_ASSERT_EQUAL(1, displayDownloads.size());
    TEST_ASSERT_EQUAL_STRING("https://example.test/releases/download/v1.11.0/display-firmware.bin", displayDownloads[0].c_str());
}

void test_check_tells_whether_it_worked() {
    GitHubOTA ota = makeOta("");
    TEST_ASSERT_TRUE(ota.checkForUpdates());
    releaseVersion = "";
    TEST_ASSERT_FALSE(ota.checkForUpdates());
    redirectUrl = "https://example.test/releases/download/v1.11.0/";
    TEST_ASSERT_TRUE(ota.checkForUpdates());
    redirectUrl = "https://example.test/login/"; // not a release
    TEST_ASSERT_FALSE(ota.checkForUpdates());
}

void test_update_waits_for_a_check_of_the_new_repository() {
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    ota.setReleaseUrl("https://other.test/releases/tag/nightly"); // changed after the offer, not checked yet
    ota.update(true, true, nullptr);
    TEST_ASSERT_EQUAL(0, displayDownloads.size());
    TEST_ASSERT_EQUAL(0, restarts);
    ota.checkForUpdates();
    ota.update(true, true, nullptr);
    TEST_ASSERT_EQUAL(1, displayDownloads.size());
    TEST_ASSERT_EQUAL_STRING("https://other.test/releases/download/nightly/display-firmware.bin", displayDownloads[0].c_str());
}

void test_release_protocol_comes_with_the_offer() {
    GitHubOTA ota = makeOta("");
    TEST_ASSERT_EQUAL(0, ota.getReleaseProtocol());
    ota.checkForUpdates();
    TEST_ASSERT_EQUAL(16, ota.getReleaseProtocol());
    TEST_ASSERT_EQUAL_STRING("https://example.test/releases/download/nightly/protocol.txt", fileRequests[0].c_str());
    ota.checkForUpdates();
    TEST_ASSERT_EQUAL(1, fileRequests.size()); // known for this version
}

void test_release_protocol_is_not_kept_for_another_version() {
    GitHubOTA ota = makeOta("");
    ota.checkForUpdates();
    releaseVersion = "v1.10.0-13-gcccccccc";
    releaseProtocol = ""; // missing or unreachable
    ota.checkForUpdates();
    TEST_ASSERT_EQUAL(0, ota.getReleaseProtocol());
    releaseProtocol = "17";
    ota.checkForUpdates();
    TEST_ASSERT_EQUAL(17, ota.getReleaseProtocol());
}

void test_fork_update_must_fit_the_controller() {
    TEST_ASSERT_TRUE(otaFitsController("fork", 16, 16, 16));
    TEST_ASSERT_TRUE(otaFitsController("fork", 16, 16, 0));   // no controller connected, but nothing changes
    TEST_ASSERT_FALSE(otaFitsController("fork", 17, 16, 16)); // would lock the machine
    TEST_ASSERT_FALSE(otaFitsController("fork", 17, 16, 0));
    TEST_ASSERT_TRUE(otaFitsController("fork", 17, 16, 17)); // the controller was updated first
    TEST_ASSERT_FALSE(otaFitsController("fork", 0, 16, 16)); // not published with the release
    TEST_ASSERT_FALSE(otaFitsController("fork", 0, 16, 0));
}

// An official display updates the controller itself.
void test_official_update_needs_no_matching_controller() { TEST_ASSERT_TRUE(otaFitsController("official", 0, 16, 16)); }

void test_fork_has_one_release_whatever_the_channel() {
    const char *url = "https://github.com/maxhov/gaggimate/releases/tag/nightly";
    TEST_ASSERT_EQUAL_STRING(url, otaReleaseUrl("fork", "latest"));
    TEST_ASSERT_EQUAL_STRING(url, otaReleaseUrl("fork", "nightly"));
}

void test_official_source_follows_the_channel() {
    TEST_ASSERT_EQUAL_STRING("https://github.com/jniebuhr/gaggimate/releases/latest", otaReleaseUrl("official", "latest"));
    TEST_ASSERT_EQUAL_STRING("https://github.com/jniebuhr/gaggimate/releases/tag/nightly", otaReleaseUrl("official", "nightly"));
}

void test_any_other_source_means_the_fork() {
    TEST_ASSERT_EQUAL_STRING("official", otaSource("official"));
    TEST_ASSERT_EQUAL_STRING("fork", otaSource("someone/else"));
    TEST_ASSERT_EQUAL_STRING("fork", otaSource("https://example.test/official"));
    TEST_ASSERT_EQUAL_STRING("fork", otaSource(""));
    TEST_ASSERT_EQUAL_STRING("fork", otaSource(nullptr));
    TEST_ASSERT_EQUAL_STRING(otaReleaseUrl("fork", "latest"), otaReleaseUrl("someone/else", "latest"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_display_only_build_never_offers_a_controller_update);
    RUN_TEST(test_display_only_build_updates_just_the_display_when_asked_for_both);
    RUN_TEST(test_display_only_build_ignores_a_request_for_the_controller);
    RUN_TEST(test_build_with_a_controller_asset_still_updates_both);
    RUN_TEST(test_same_version_is_not_an_update);
    RUN_TEST(test_switching_repository_drops_the_old_offer);
    RUN_TEST(test_failed_check_of_the_same_repository_keeps_the_offer);
    RUN_TEST(test_failed_check_keeps_the_address_of_the_offer);
    RUN_TEST(test_check_tells_whether_it_worked);
    RUN_TEST(test_update_waits_for_a_check_of_the_new_repository);
    RUN_TEST(test_release_protocol_comes_with_the_offer);
    RUN_TEST(test_release_protocol_is_not_kept_for_another_version);
    RUN_TEST(test_fork_update_must_fit_the_controller);
    RUN_TEST(test_official_update_needs_no_matching_controller);
    RUN_TEST(test_fork_has_one_release_whatever_the_channel);
    RUN_TEST(test_official_source_follows_the_channel);
    RUN_TEST(test_any_other_source_means_the_fork);
    return UNITY_END();
}
