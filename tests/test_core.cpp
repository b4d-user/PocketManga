#include "core/cbz.hpp"
#include "core/database.hpp"
#include "core/fs_util.hpp"
#include "core/http_client.hpp"
#include "core/i18n.hpp"
#include "core/image.hpp"
#include "extensions/extension_manager.hpp"
#include "extensions/html_selector.hpp"

#include <cassert>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

using namespace pm;

static int g_failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::cerr << "[FAIL] " << msg << " (line " << __LINE__ << ")\n"; \
        ++g_failures; \
    } \
} while (0)

static void test_database(const std::string& tmp_dir) {
    std::string db_path = fs::join(tmp_dir, "test.db");
    fs::remove_file(db_path);
    Database db;
    CHECK(db.open(db_path), "db.open");

    Manga m;
    m.source_id = "mangadex";
    m.remote_id = "abc-123";
    m.title = "Test Manga";
    m.author = "Author";
    m.in_library = false;
    int64_t mid = db.upsert_manga(m);
    CHECK(mid > 0, "upsert_manga id > 0");

    CHECK(db.get_library_manga().empty(), "not in library initially");
    CHECK(db.set_in_library(mid, true), "set_in_library true");
    auto lib = db.get_library_manga();
    CHECK(lib.size() == 1 && lib[0].title == "Test Manga", "library contains manga");

    std::vector<Chapter> chs;
    Chapter c1; c1.remote_id = "ch1"; c1.number = "1"; c1.title = "First"; c1.sort_order = 1;
    Chapter c2; c2.remote_id = "ch2"; c2.number = "2"; c2.title = "Second"; c2.sort_order = 2;
    chs.push_back(c1); chs.push_back(c2);
    CHECK(db.upsert_chapters(mid, "mangadex", chs), "upsert_chapters");
    auto got = db.get_chapters(mid, true);
    CHECK(got.size() == 2 && got[0].number == "1", "get_chapters asc");

    CHECK(db.save_progress(mid, got[0].db_id, 5, 20), "save_progress");
    ReadingProgress rp;
    CHECK(db.get_progress(mid, rp) && rp.page_index == 5 && rp.total_pages == 20, "get_progress");

    int64_t bid = db.add_bookmark(mid, got[0].db_id, 7, "Cool panel");
    CHECK(bid > 0, "add_bookmark");
    CHECK(db.has_bookmark(got[0].db_id, 7), "has_bookmark true");
    CHECK(!db.has_bookmark(got[0].db_id, 8), "has_bookmark false");
    auto bms = db.get_bookmarks(mid);
    CHECK(bms.size() == 1 && bms[0].page_index == 7, "get_bookmarks");
    CHECK(db.remove_bookmark_at(got[0].db_id, 7), "remove_bookmark_at");
    CHECK(!db.has_bookmark(got[0].db_id, 7), "bookmark removed");

    CHECK(db.set_chapter_downloaded(got[0].db_id, true, "/tmp/ch1.cbz"), "set_chapter_downloaded");
    auto dl_lib = db.get_library_manga(true);
    CHECK(dl_lib.size() == 1, "filtered downloaded library");

    std::cout << "[PASS] database\n";
}

static void test_i18n(const std::string& tmp_dir) {
    std::string ldir = fs::join(tmp_dir, "locales");
    fs::mkdir_p(ldir);
    fs::copy_dir_if_missing(fs::join(PM_ASSET_DIR, "locales"), ldir);

    // Custom user translation file
    std::string custom =
        "{\n"
        "  \"_meta\": {\"code\": \"uk\", \"name\": \"Українська\"},\n"
        "  \"nav.library\": \"Бібліотека\",\n"
        "  \"common.page_of\": \"Стор. {0} з {1}\"\n"
        "}\n";
    CHECK(fs::write_file(fs::join(ldir, "uk.json"), custom), "write custom locale");

    I18n i18n;
    i18n.scan(ldir);
    CHECK(i18n.available().size() >= 3, "scanned ru, en, uk");

    CHECK(i18n.load("ru"), "load ru");
    CHECK(i18n.tr("nav.library") == "Библиотека", "ru nav.library");
    CHECK(i18n.tr2("common.page_of", "3", "10") == "Стр. 3 / 10", "ru placeholders");

    CHECK(i18n.load("en"), "load en");
    CHECK(i18n.tr("nav.library") == "Library", "en nav.library");

    CHECK(i18n.load("uk"), "load custom uk");
    CHECK(i18n.tr("nav.library") == "Бібліотека", "uk nav.library");
    CHECK(i18n.tr2("common.page_of", "2", "5") == "Стор. 2 з 5", "uk placeholders");
    // Missing key falls back to Russian
    CHECK(i18n.tr("nav.settings") == "Настройки", "uk fallback to ru");

    std::cout << "[PASS] i18n\n";
}

static void test_cbz_and_image(const std::string& tmp_dir) {
    // Create synthetic grayscale image with white margins
    GrayImage src;
    src.width = 400;
    src.height = 600;
    src.pixels.assign(400 * 600, 255);
    for (int y = 80; y < 520; ++y) {
        for (int x = 60; x < 340; ++x) {
            src.pixels[y * 400 + x] = static_cast<uint8_t>((x + y) % 256);
        }
    }

    std::vector<uint8_t> jpg;
    CHECK(img::encode_gray_jpeg(src, 85, jpg) && !jpg.empty(), "encode_gray_jpeg");

    GrayImage dec;
    CHECK(img::decode_to_gray(jpg.data(), jpg.size(), dec), "decode jpeg");
    CHECK(dec.width == 400 && dec.height == 600, "decoded dimensions");

    GrayImage cropped = img::auto_crop(dec);
    CHECK(cropped.width < 320 && cropped.height < 480, "auto_crop removed white borders");

    GrayImage screen = img::render_for_screen(dec, 758, 1024, FitMode::FitScreen, true, true);
    CHECK(screen.width == 758 && screen.height == 1024, "render_for_screen size");

    // Zoomed viewport tests (1.0x, 2.0x, 4.0x + pan clamping)
    float cx = 0.5f, cy = 0.5f;
    GrayImage z1 = img::render_zoomed_view(dec, 758, 1024, FitMode::FitScreen, false, true, 0, 1.0f, cx, cy);
    CHECK(z1.width == 758 && z1.height == 1024, "render_zoomed_view 1.0x size");
    CHECK(cx == 0.5f && cy == 0.5f, "render_zoomed_view 1.0x resets center");

    cx = 0.0f; cy = 0.0f;
    GrayImage z2 = img::render_zoomed_view(dec, 758, 1024, FitMode::FitScreen, false, true, 0, 2.0f, cx, cy);
    CHECK(z2.width == 758 && z2.height == 1024, "render_zoomed_view 2.0x size");
    CHECK(cx > 0.1f && cx < 0.4f, "render_zoomed_view 2.0x clamps pan_x");
    CHECK(cy > 0.1f && cy < 0.4f, "render_zoomed_view 2.0x clamps pan_y");

    cx = 1.0f; cy = 1.0f;
    GrayImage z4 = img::render_zoomed_view(dec, 758, 1024, FitMode::FitScreen, false, true, 0, 4.0f, cx, cy);
    CHECK(z4.width == 758 && z4.height == 1024, "render_zoomed_view 4.0x size");
    CHECK(cx > 0.7f && cx < 0.95f, "render_zoomed_view 4.0x clamps pan_x high");
    CHECK(cy > 0.7f && cy < 0.95f, "render_zoomed_view 4.0x clamps pan_y high");

    // CBZ STORE write & read
    std::string cbz_path = fs::join(tmp_dir, "ch_1.cbz");
    {
        CbzWriter w;
        CHECK(w.open(cbz_path), "cbz open write");
        CHECK(w.add_page("0002.jpg", jpg.data(), jpg.size()), "cbz add 0002");
        CHECK(w.add_page("0001.jpg", jpg.data(), jpg.size()), "cbz add 0001");
        CHECK(w.finalize(), "cbz finalize");
    }
    {
        CbzReader r;
        CHECK(r.open(cbz_path), "cbz open read");
        CHECK(r.page_count() == 2, "cbz page count == 2");
        CHECK(r.page_name(0) == "0001.jpg", "cbz natural sort");
        std::vector<uint8_t> out;
        CHECK(r.read_page(0, out) && out.size() == jpg.size(), "cbz read page 0");
    }

    // PMGR cover cache
    std::string pmgr = fs::join(tmp_dir, "cover.pmgr");
    GrayImage thumb = img::make_cover_thumb(dec, 120, 170);
    CHECK(img::save_pmgr(pmgr, thumb), "save_pmgr");
    GrayImage thumb2;
    CHECK(img::load_pmgr(pmgr, thumb2) && thumb2.width == 120 && thumb2.height == 170, "load_pmgr");

    std::cout << "[PASS] cbz & image\n";
}

static void test_html_selector() {
    std::string html =
        "<html><body><div id='main' class='wrap'>"
        "<ul class='list'>"
        "<li class='item'><a href='/m/1' class='link'>One &amp; Two</a></li>"
        "<li class='item'><a href='/m/2' class='link'>Three</a></li>"
        "</ul></div></body></html>";
    auto doc = parse_html(html);
    auto links = doc->select("#main ul.list > li.item a.link");
    CHECK(links.size() == 2, "css selector count == 2");
    if (links.size() == 2) {
        CHECK(links[0]->inner_text() == "One & Two", "html entity decode + text");
        CHECK(links[0]->attr("href") == "/m/1", "attr href");
        CHECK(links[1]->inner_text() == "Three", "second link text");
    }
    std::cout << "[PASS] html_selector\n";
}

static void test_lua_extensions_live() {
    CHECK(HttpClient::is_network_error("Could not resolve host: api.mangadex.org"), "is_network_error dns");
    CHECK(HttpClient::is_network_error("HTTP 0 Could not resolve hostname"), "is_network_error http 0");
    CHECK(HttpClient::is_network_error("Failed to connect to host"), "is_network_error connect");
    CHECK(HttpClient::is_network_error("Connection timed out"), "is_network_error timeout");
    CHECK(!HttpClient::is_network_error("HTTP 404"), "is_network_error ignores 404");
    CHECK(!HttpClient::is_network_error(""), "is_network_error ignores empty");

    HttpClient::global_init();
    HttpClient http;
    http.set_ca_bundle(fs::join(PM_ASSET_DIR, "cacert.pem"));

    ExtensionManager ext(http);
    size_t loaded = ext.load_all(fs::join(PM_ASSET_DIR, "extensions"));
    CHECK(loaded >= 2, "loaded mangadex and mangalib extensions");

    // Test MangaDex live
    {
        SearchResult sr;
        std::string err;
        bool ok = ext.search("mangadex", "Chainsaw Man", 1, "en", sr, err);
        CHECK(ok && !sr.items.empty(), "mangadex search: " + err);
        if (ok && !sr.items.empty()) {
            std::cout << "  MangaDex hit: " << sr.items[0].title << " (" << sr.items[0].remote_id << ")\n";
            std::vector<Chapter> chs;
            ok = ext.get_chapters("mangadex", sr.items[0].remote_id, "en", chs, err);
            CHECK(ok, "mangadex get_chapters: " + err);
            std::cout << "  MangaDex chapters: " << chs.size() << "\n";
            if (ok && !chs.empty()) {
                std::vector<PageInfo> pgs;
                ok = ext.get_pages("mangadex", chs[0].remote_id, true, pgs, err);
                CHECK(ok && !pgs.empty(), "mangadex get_pages: " + err);
                if (ok && !pgs.empty()) {
                    std::cout << "  MangaDex pages: " << pgs.size() << " first=" << pgs[0].url << "\n";
                }
            }
        }
    }

    // Test MangaLib live
    {
        SearchResult sr;
        std::string err;
        bool ok = ext.search("mangalib", "Berserk", 1, "ru", sr, err);
        CHECK(ok && !sr.items.empty(), "mangalib search: " + err);
        if (ok && !sr.items.empty()) {
            std::cout << "  MangaLib hit: " << sr.items[0].title << " (" << sr.items[0].remote_id << ")\n";
            std::vector<Chapter> chs;
            ok = ext.get_chapters("mangalib", sr.items[0].remote_id, "ru", chs, err);
            CHECK(ok && !chs.empty(), "mangalib get_chapters: " + err);
            std::cout << "  MangaLib chapters: " << chs.size() << "\n";
            if (ok && !chs.empty()) {
                std::vector<PageInfo> pgs;
                ok = ext.get_pages("mangalib", chs[0].remote_id, true, pgs, err);
                CHECK(ok && !pgs.empty(), "mangalib get_pages: " + err);
                if (ok && !pgs.empty()) {
                    std::cout << "  MangaLib pages: " << pgs.size() << " first=" << pgs[0].url << "\n";
                }
            }
        }
    }

    HttpClient::global_cleanup();
    std::cout << "[PASS] lua_extensions_live\n";
}

int main() {
    std::string tmp_dir = "/tmp/pocketmanga_test";
    fs::mkdir_p(tmp_dir);

    test_database(tmp_dir);
    test_i18n(tmp_dir);
    test_cbz_and_image(tmp_dir);
    test_html_selector();
    test_lua_extensions_live();

    if (g_failures > 0) {
        std::cerr << "TOTAL FAILURES: " << g_failures << "\n";
        return 1;
    }
    std::cout << "ALL TESTS PASSED!\n";
    return 0;
}
